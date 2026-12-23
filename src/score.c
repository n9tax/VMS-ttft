/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * score.c - one game's high score table.
 *
 * The file format lives in scorefile.c; this is the part a game actually
 * talks to -- which file to use, what is in the table, and telling the hub
 * when it changes.  The scoreboard hub links scorefile.c alone, because it
 * reads five tables and owns none.
 */
#include "score.h"
#include "notify.h"

#include <stdio.h>
#include <string.h>

static ScoreEntry table[SCORE_COUNT];
static int count = 0;

static char game_tag[SCORE_GAME_LEN];
static char path_buf[256];

/* Chosen on the first load and kept for the session, so the table is not read
 * from one file and written to another. */
static const char *chosen = NULL;
static int have_looked = 0;

void score_init(const char *game)
{
    scorefile_clean(game_tag, (int)sizeof(game_tag), game, 0);
    chosen = NULL;
    have_looked = 0;
    count = 0;
}

/* Build <dir><GAME>.SCORES into path_buf.  Returns 0 if it will not fit, which
 * means a misconfigured directory rather than anything the player did. */
static int build_path(const char *dir)
{
    size_t dl = strlen(dir);
    size_t gl = strlen(game_tag);

    if (dl + gl + 8 >= sizeof(path_buf))
        return 0;
    memcpy(path_buf, dir, dl);
    memcpy(path_buf + dl, game_tag, gl);
    strcpy(path_buf + dl + gl, ".SCORES");
    return 1;
}

/* Try each directory in turn and keep the first whose file can be opened for
 * append.  Append is the right test: it creates the file when missing and
 * leaves it alone when present, so it answers "can this player write here"
 * without destroying anything.  A shared show directory the player cannot
 * write falls through to a private one, which keeps the game playable
 * off-site. */
static const char *choose_file(void)
{
    const char *dirs[4];
    int n, i;

    if (have_looked)
        return chosen;
    have_looked = 1;

    n = score_dirs(dirs, (int)(sizeof(dirs) / sizeof(dirs[0])));
    for (i = 0; i < n; i++) {
        FILE *f;
        if (!build_path(dirs[i]))
            continue;
        f = fopen(path_buf, "a");
        if (f != NULL) {
            fclose(f);
            chosen = path_buf;
            return chosen;
        }
    }
    return NULL;
}

const char *score_file(void)
{
    return choose_file();
}

void score_load(void)
{
    count = scorefile_read(choose_file(), table, SCORE_COUNT);
}

int score_count(void)
{
    return count;
}

const ScoreEntry *score_entry(int i)
{
    if (i < 0 || i >= count)
        return NULL;
    return &table[i];
}

long score_best(void)
{
    return (count > 0) ? table[0].score : 0L;
}

/* Where a score would land, or -1.  Strictly greater, so an equal score does
 * not displace the player who got there first. */
static int place_of(long score)
{
    int pos;

    if (score <= 0)
        return -1;
    for (pos = 0; pos < count; pos++)
        if (score > table[pos].score)
            return pos;
    return (count < SCORE_COUNT) ? count : -1;
}

int score_would_place(long score)
{
    return place_of(score) >= 0;
}

int score_add(long score, const char *name, const char *detail)
{
    int pos, i;

    pos = place_of(score);
    if (pos < 0)
        return -1;

    if (count < SCORE_COUNT)
        count++;

    for (i = count - 1; i > pos; i--)
        table[i] = table[i - 1];

    table[pos].score = score;
    scorefile_clean(table[pos].name, SCORE_NAME_LEN, name, 0);
    scorefile_clean(table[pos].detail, SCORE_DETAIL_LEN, detail, 1);
    if (table[pos].name[0] == '\0')
        strcpy(table[pos].name, "PLAYER");

    scorefile_write(choose_file(), table, count);

    /* Tell the hub the table moved.  Cannot block and cannot fail in any way
     * the caller needs to know about: the write above is the whole truth, and
     * the hub re-reads files at startup regardless.  See notify.h. */
    notify_placed(game_tag, score, table[pos].name, table[pos].detail, pos);

    return pos;
}
