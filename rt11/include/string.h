/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/* string.h - what rt11/libc.c provides.  No more is implemented. */
#ifndef _RT11_STRING_H
#define _RT11_STRING_H

#include <stddef.h>

void  *memcpy(void *dst, const void *src, size_t n);
void  *memmove(void *dst, const void *src, size_t n);
void  *memset(void *dst, int c, size_t n);
size_t strlen(const char *s);
char  *strcpy(char *dst, const char *src);
char  *strcat(char *dst, const char *src);
int    strcmp(const char *a, const char *b);

#endif
