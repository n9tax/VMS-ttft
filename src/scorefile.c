/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * scorefile.c - reading and writing the score file.  See scorefile.h.
 *
 * Numbers are formatted by hand rather than with fprintf.  That is the house
 * style on this target: printf costs image size on a machine that has little,
 * and nothing here needs anything cleverer.
 */
#include "scorefile.h"

#include <stdio.h>
#include <string.h>

static const char *scan_long(const char *s, long *out)
{
    long v = 0;

    while (*s == ' ' || *s == '\t')
        s++;
    if (*s < '0' || *s > '9')
        return NULL;
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (long)(*s - '0');
        s++;
    }
    *out = v;
    return s;
}

static int put_long(char *s, long v)
{
    char tmp[16];
    int n = 0;
    int i;

    if (v <= 0) {
        s[0] = '0';
        return 1;
    }
    while (v > 0 && n < 15) {
        tmp[n++] = (char)('0' + (int)(v % 10));
        v /= 10;
    }
    for (i = 0; i < n; i++)
        s[i] = tmp[n - 1 - i];
    return n;
}

void scorefile_clean(char *dst, int size, const char *src, int allow_space)
{
    int i = 0;

    if (src != NULL) {
        for (; i < size - 1 && src[i] != '\0'; i++) {
            char c = src[i];
            if (c == ' ' && allow_space) {
                dst[i] = c;
                continue;
            }
            if (c <= ' ' || c > '~') c = '_';
            dst[i] = c;
        }
    }
    dst[i] = '\0';
}

/* Trailing blanks serve no purpose in the file and make the board ragged. */
static void trim_end(char *s)
{
    int n = (int)strlen(s);

    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = '\0';
}

int scorefile_read(const char *path, ScoreEntry *out, int max)
{
    char line[160];
    FILE *f;
    int n = 0;

    if (path == NULL || out == NULL || max <= 0)
        return 0;

    f = fopen(path, "r");
    if (f == NULL)
        return 0;

    while (n < max && fgets(line, (int)sizeof(line), f) != NULL) {
        const char *p;
        long v;
        int i;

        p = scan_long(line, &v);
        if (p == NULL) continue;                 /* blank, comment, or junk */

        while (*p == ' ' || *p == '\t')
            p++;

        out[n].score = v;

        for (i = 0; i < SCORE_NAME_LEN - 1 && p[i] > ' '; i++)
            out[n].name[i] = p[i];
        out[n].name[i] = '\0';
        if (i == 0)
            continue;                            /* a score with no name */
        p += i;

        while (*p == ' ' || *p == '\t')
            p++;

        for (i = 0; i < SCORE_DETAIL_LEN - 1 && p[i] >= ' '; i++)
            out[n].detail[i] = p[i];
        out[n].detail[i] = '\0';
        trim_end(out[n].detail);

        n++;
    }

    fclose(f);
    return n;
}

int scorefile_write(const char *path, const ScoreEntry *in, int n)
{
    FILE *f;
    int i;

    if (path == NULL || in == NULL)
        return -1;

    /* Plain create -- see the note in scorefile.h about why this must not
     * remove the file first. */
    f = fopen(path, "w");
    if (f == NULL)
        return -1;

    for (i = 0; i < n; i++) {
        char line[64];
        int k = 0;

        k += put_long(line + k, in[i].score);
        line[k++] = ' ';
        line[k] = '\0';

        fputs(line, f);
        fputs(in[i].name, f);
        if (in[i].detail[0] != '\0') {
            fputs(" ", f);
            fputs(in[i].detail, f);
        }
        fputs("\n", f);
    }

    fclose(f);
    return 0;
}
