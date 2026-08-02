/*
 * Copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 */

/**
 * \file
 * The high score table. See high_score.h for the file format.
 *
 * stdio is used rather than open()/read()/write() because the UNIX emulation
 * in the VMS C run-time does not link there, while stdio does. See
 * two_player_vms.c, which had to learn the same lesson.
 *
 * Nothing here locks the file. Two players finishing at the same instant can
 * lose one of the two scores. Locking portably across System V and VMS is a
 * great deal of machinery for a game, and the failure is that a score is not
 * recorded rather than that anything is corrupted.
 */

#include <stdio.h>
#include <string.h>

#include "high_score.h"
#include "term_io.h"
#include "notify.h"

static struct high_score table[HIGH_SCORE_COUNT];
static uint16_t count = 0;

/* Chosen on the first load and used for the rest of the session, so the
 * scores are not read from one file and written to another.
 */
static const char *score_file = NULL;
static bool have_looked = false;

/* Read a decimal number. Returns where it stopped, or NULL if there was no
 * number to read. Leading blanks are skipped.
 */
static const char *
scan_u32(const char *s, uint32_t *out)
{
    uint32_t v = 0;

    while (*s == ' ' || *s == '\t')
	s++;

    if (*s < '0' || *s > '9')
	return NULL;

    while (*s >= '0' && *s <= '9') {
	v = (v * 10) + (uint32_t) (*s - '0');
	s++;
    }

    *out = v;
    return s;
}

/* Write a decimal number. Returns how many characters it took. */
static uint16_t
put_u32(char *s, uint32_t n)
{
    char tmp[10];
    uint16_t i = 0;
    uint16_t k = 0;

    do {
	tmp[i++] = (char) ('0' + (n % 10));
	n /= 10;
    } while (n > 0);

    while (i > 0)
	s[k++] = tmp[--i];

    return k;
}

/* Settle on a file. The first candidate that can be opened for appending
 * wins: append creates the file when it is missing and leaves it alone when
 * it is not, so this answers "can this player write here" without destroying
 * anything. A machine-wide file the player cannot write falls through to the
 * next candidate, which is the point of the exercise.
 */
static const char *
choose_file(void)
{
    const char *paths[4];
    uint16_t n;
    uint16_t i;

    if (have_looked)
	return score_file;

    have_looked = true;

    n = term_score_files(paths, (uint16_t) (sizeof(paths) / sizeof(paths[0])));

    for (i = 0; i < n; i++) {
	FILE *f = fopen(paths[i], "a");

	if (f != NULL) {
	    fclose(f);
	    score_file = paths[i];
	    return score_file;
	}
    }

    return NULL;
}

void
high_score_load(void)
{
    char line[128];
    const char *path = choose_file();
    FILE *f;

    count = 0;

    if (path == NULL)
	return;

    f = fopen(path, "r");
    if (f == NULL)
	return;

    while (count < HIGH_SCORE_COUNT && fgets(line, sizeof(line), f) != NULL) {
	struct high_score *h = &table[count];
	uint32_t score;
	uint32_t level;
	uint32_t lines;
	const char *p;
	uint16_t k;

	p = scan_u32(line, &score);
	if (p == NULL)
	    continue;

	p = scan_u32(p, &level);
	if (p == NULL)
	    continue;

	p = scan_u32(p, &lines);
	if (p == NULL)
	    continue;

	while (*p == ' ' || *p == '\t')
	    p++;

	for (k = 0; k < HIGH_SCORE_NAME_LEN - 1; k++) {
	    if (*p == '\0' || *p == '\n' || *p == '\r')
		break;

	    h->name[k] = *p++;
	}

	h->name[k] = '\0';

	if (k == 0)
	    continue;

	h->score = score;
	h->level = (uint16_t) level;
	h->lines = (uint16_t) lines;
	count++;
    }

    fclose(f);
}

static void
high_score_save(void)
{
    char line[128];
    const char *path = choose_file();
    FILE *f;
    uint16_t i;

    if (path == NULL)
	return;

    f = fopen(path, "w");
    if (f == NULL)
	return;

    for (i = 0; i < count; i++) {
	uint16_t k = 0;

	k += put_u32(&line[k], table[i].score);
	line[k++] = ' ';
	k += put_u32(&line[k], table[i].level);
	line[k++] = ' ';
	k += put_u32(&line[k], table[i].lines);
	line[k++] = ' ';
	line[k] = '\0';

	fputs(line, f);
	fputs(table[i].name, f);
	fputc('\n', f);
    }

    fclose(f);
}

uint16_t
high_score_count(void)
{
    return count;
}

const struct high_score *
high_score_entry(uint16_t i)
{
    return i < count ? &table[i] : NULL;
}

uint32_t
high_score_best(void)
{
    return count > 0 ? table[0].score : 0;
}

const char *
high_score_file(void)
{
    return choose_file();
}

bool
high_score_would_place(uint32_t score)
{
    uint16_t at;

    if (score == 0)
	return false;

    /* Re-read, for the same reason high_score_add() does: on a shared file
     * somebody else may have played since this game started.
     */
    high_score_load();

    for (at = 0; at < count; at++) {
	if (score > table[at].score)
	    return true;
    }

    return count < HIGH_SCORE_COUNT;
}

int16_t
high_score_add(uint32_t score, uint16_t lines, uint16_t level,
	       const char *name)
{
    const char *who;
    uint16_t at;
    uint16_t i;
    uint16_t k;

    /* A game nobody scored in does not belong on the board. */
    if (score == 0)
	return -1;

    /* Read again rather than trusting what was loaded at startup. On a shared
     * file somebody else may well have played since.
     */
    high_score_load();

    for (at = 0; at < count; at++) {
	if (score > table[at].score)
	    break;
    }

    if (at >= HIGH_SCORE_COUNT)
	return -1;

    if (count < HIGH_SCORE_COUNT)
	count++;

    for (i = count - 1; i > at; i--)
	table[i] = table[i - 1];

    table[at].score = score;
    table[at].lines = lines;
    table[at].level = level;

    /* What the player typed, not who they are logged in as. */
    who = (name != NULL && name[0] != '\0') ? name : term_user_name();

    for (k = 0; k < HIGH_SCORE_NAME_LEN - 1 && who[k] != '\0'; k++) {
	/* Blanks would run the fields together when the file is read back. */
	table[at].name[k] = (who[k] == ' ') ? '_' : who[k];
    }

    table[at].name[k] = '\0';

    if (k == 0)
	strcpy(table[at].name, "PLAYER");

    high_score_save();

    /* Tell the scoreboard hub, if one is listening. Cannot block and cannot
     * fail in any way this function needs to report: the table above is
     * already written, and a game with no hub in sight behaves exactly as it
     * always did. See notify.h.
     *
     * The detail string is what the board shows beside the score. Built by
     * hand because there is no printf anywhere in this program.
     */
    {
	char detail[SCORE_DETAIL_LEN];
	uint16_t d = 0;
	uint16_t lv = level;

	detail[d++] = 'L';
	detail[d++] = 'E';
	detail[d++] = 'V';
	detail[d++] = 'E';
	detail[d++] = 'L';
	detail[d++] = ' ';
	if (lv >= 10)
	    detail[d++] = (char) ('0' + (lv / 10) % 10);
	detail[d++] = (char) ('0' + lv % 10);
	detail[d] = '\0';

	notify_placed("TETRIS", (long) score, table[at].name, detail, (int) at);
    }

    return (int16_t) at;
}
