/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * stdio.c - fopen/fgets/fputs/fclose on RT-11 files, for the score table.
 *
 * RT-11 files are contiguous runs of 512-byte blocks with no record
 * structure and no byte length -- a text file simply ends at the first NUL
 * or ^Z in its last block.  And the size of a new file has to be declared
 * when it is created.  So rather than stream, each FILE holds the whole file
 * in memory: read mode slurps it on open, write mode collects it and writes
 * it all on close.  The score table is eight short lines; FILE_MAX is ample.
 *
 * Mode by mode:
 *
 *   "r"  .LOOKUP, .READW the lot, .CLOSE.  fgets() then reads from memory.
 *   "w"  nothing until fclose(), then .ENTER, .WRITW, .CLOSE.  RT-11 deletes
 *        the old file of the same name only when the new one is closed, so a
 *        failure part way leaves the previous table intact.
 *   "a"  used by score.c only to ask "can I write a table here?".  An
 *        existing file answers yes.  Otherwise an empty one-block file is
 *        created, the same as a UNIX "a" would leave behind.  Nothing written
 *        to an "a" stream is kept; score.c never writes to one.
 *
 * Lines are written with CR LF, which is what RT-11 text utilities (TYPE,
 * EDIT, KED) expect, and fgets() drops the CR again.
 *
 * Names are RT-11 names: six characters, three of type.  score.c builds
 * "<dir>TETRIS.SCORES"; the type is cut to its first three letters here, so
 * the file on disk is TETRIS.SCO.  Doing it here rather than in score.c keeps
 * that file identical to every other game's copy of it.
 *
 * One channel, so one file open at a time -- which is all score.c ever does.
 */
#include <stdio.h>
#include <string.h>

#include "rt11.h"

#define FILE_MAX    1024          /* bytes; two blocks */
#define BLOCK       512
#define CHAN        0

#define M_READ      1
#define M_WRITE     2
#define M_APPEND    3

struct rt_file {
    int mode;
    unsigned dblk[4];
    unsigned pos;
    unsigned len;
    char buf[FILE_MAX];
};

static struct rt_file the_file;
static int in_use = 0;

static const char rad50_set[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ$.%0123456789";

static int
rad50_char(char c)
{
    int i;

    if (c >= 'a' && c <= 'z')
        c = (char) (c - 'a' + 'A');
    for (i = 0; i < 40; i++)
        if (rad50_set[i] == c)
            return i;
    return -1;
}

/* Pack up to three characters from s (stopping at the NUL or at `stop`) into
 * a RAD50 word, space padded, advancing *sp past what was used. */
static int
rad50_word(const char **sp, char stop, unsigned *out)
{
    const char *s = *sp;
    unsigned w = 0;
    int i;

    for (i = 0; i < 3; i++) {
        int v = 0;

        if (*s != '\0' && *s != stop) {
            v = rad50_char(*s);
            if (v < 0)
                return -1;
            s++;
        }
        w = w * 050 + (unsigned) v;
    }
    *sp = s;
    *out = w;
    return 0;
}

int
rt_parse_name(const char *path, unsigned dblk[4])
{
    const char *colon = 0;
    const char *p;

    for (p = path; *p != '\0'; p++)
        if (*p == ':')
            colon = p;

    p = path;
    if (colon != 0) {
        if (rad50_word(&p, ':', &dblk[0]) < 0 || p != colon)
            return -1;
        p = colon + 1;
    } else {
        dblk[0] = (unsigned) (4 * 050 * 050 + 11 * 050);   /* "DK " */
    }

    if (rad50_word(&p, '.', &dblk[1]) < 0 ||
        rad50_word(&p, '.', &dblk[2]) < 0)
        return -1;
    while (*p != '\0' && *p != '.')
        p++;                            /* a name over six letters: cut */
    if (*p == '.')
        p++;
    if (rad50_word(&p, '\0', &dblk[3]) < 0)
        return -1;                      /* type over three letters: cut */

    return dblk[1] != 0 ? 0 : -1;
}

/* .LOOKUP on CHAN; returns the file's length in blocks, or negative. */
static int
lookup(const unsigned dblk[4])
{
    unsigned area[3];

    area[0] = (RT_LOOKUP << 8) | CHAN;
    area[1] = (unsigned) dblk;
    area[2] = 0;
    return rt_emt375(area);
}

static int
enter(const unsigned dblk[4], unsigned blocks)
{
    unsigned area[4];

    area[0] = (RT_ENTER << 8) | CHAN;
    area[1] = (unsigned) dblk;
    area[2] = blocks;
    area[3] = 0;
    return rt_emt375(area);
}

/* .READW / .WRITW: wait-mode transfer of `words` words at block 0. */
static int
transfer(int code, char *buf, unsigned words)
{
    unsigned area[5];

    area[0] = ((unsigned) code << 8) | CHAN;
    area[1] = 0;                        /* block number */
    area[2] = (unsigned) buf;
    area[3] = words;
    area[4] = 0;                        /* no completion routine: wait */
    return rt_emt375(area);
}

FILE *
fopen(const char *path, const char *mode)
{
    struct rt_file *f = &the_file;
    int n;

    if (in_use || path == 0 || mode == 0)
        return 0;
    if (rt_parse_name(path, f->dblk) < 0)
        return 0;

    f->pos = 0;
    f->len = 0;

    switch (mode[0]) {
    case 'r':
        n = lookup(f->dblk);
        if (n < 0)
            return 0;
        if (n > FILE_MAX / BLOCK)
            n = FILE_MAX / BLOCK;
        if (n > 0) {
            n = transfer(RT_READ, f->buf, (unsigned) n * (BLOCK / 2));
            if (n > 0)
                f->len = (unsigned) n * 2;
        }
        rt_emt374((RT_CLOSE << 8) | CHAN);
        f->mode = M_READ;
        break;

    case 'w':
        f->mode = M_WRITE;
        break;

    case 'a':
        if (lookup(f->dblk) >= 0) {
            rt_emt374((RT_PURGE << 8) | CHAN);
        } else {
            if (enter(f->dblk, 1) < 0)
                return 0;
            memset(f->buf, 0, BLOCK);
            if (transfer(RT_WRITE, f->buf, BLOCK / 2) < 0) {
                rt_emt374((RT_PURGE << 8) | CHAN);
                return 0;
            }
            rt_emt374((RT_CLOSE << 8) | CHAN);
        }
        f->mode = M_APPEND;
        break;

    default:
        return 0;
    }

    in_use = 1;
    return f;
}

char *
fgets(char *s, int n, FILE *f)
{
    int i = 0;

    if (f == 0 || f->mode != M_READ || n <= 0)
        return 0;

    while (i < n - 1 && f->pos < f->len) {
        char c = f->buf[f->pos];

        if (c == '\0' || c == 032)       /* RT-11 end of text */
            break;
        f->pos++;
        if (c == '\r')
            continue;
        s[i++] = c;
        if (c == '\n')
            break;
    }
    if (i == 0)
        return 0;
    s[i] = '\0';
    return s;
}

int
fputs(const char *s, FILE *f)
{
    if (f == 0 || f->mode != M_WRITE)
        return EOF;

    for (; *s != '\0'; s++) {
        if (*s == '\n') {
            if (f->len < FILE_MAX)
                f->buf[f->len++] = '\r';
        }
        if (f->len < FILE_MAX)
            f->buf[f->len++] = *s;
    }
    return 0;
}

int
fclose(FILE *f)
{
    int rc = 0;

    if (f == 0 || !in_use)
        return EOF;

    if (f->mode == M_WRITE) {
        unsigned blocks = (f->len + BLOCK - 1) / BLOCK;

        if (blocks == 0)
            blocks = 1;
        memset(f->buf + f->len, 0, blocks * BLOCK - f->len);

        if (enter(f->dblk, blocks) < 0) {
            rc = EOF;
        } else if (transfer(RT_WRITE, f->buf, blocks * (BLOCK / 2)) < 0) {
            /* Purge, not close: the old table survives a failed write. */
            rt_emt374((RT_PURGE << 8) | CHAN);
            rc = EOF;
        } else {
            rt_emt374((RT_CLOSE << 8) | CHAN);
        }
    }

    in_use = 0;
    return rc;
}
