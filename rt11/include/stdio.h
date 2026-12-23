/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * stdio.h - just enough stdio for scorefile.c and score.c, on RT-11 files.
 *
 * Those two are copied unchanged between every game and the scoreboard hub,
 * so rather than give RT-11 its own score code this gives them the five
 * calls they use.  See rt11/stdio.c for what each mode really does.
 */
#ifndef _RT11_STDIO_H
#define _RT11_STDIO_H

#include <stddef.h>

typedef struct rt_file FILE;

FILE *fopen(const char *path, const char *mode);
char *fgets(char *s, int n, FILE *f);
int   fputs(const char *s, FILE *f);
int   fclose(FILE *f);

#define EOF (-1)

#endif
