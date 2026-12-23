/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * libc.c - the part of the C library the game uses, which is not much.
 *
 * There is no C run-time on RT-11 for gcc to lean on, so this supplies the
 * string functions main.c and score.c call, plus memcpy and memset, which gcc
 * itself emits calls to for structure assignment and initialisation even
 * where the source never names them.
 *
 * Simple byte loops.  Nothing here is on a hot path: the game's own inner
 * loops are already written to avoid the library.
 */
#include <string.h>

void *
memcpy(void *dst, const void *src, size_t n)
{
    char *d = dst;
    const char *s = src;

    while (n-- != 0)
        *d++ = *s++;
    return dst;
}

void *
memmove(void *dst, const void *src, size_t n)
{
    char *d = dst;
    const char *s = src;

    if (d <= s || d >= s + n)
        return memcpy(dst, src, n);
    d += n;
    s += n;
    while (n-- != 0)
        *--d = *--s;
    return dst;
}

void *
memset(void *dst, int c, size_t n)
{
    char *d = dst;

    while (n-- != 0)
        *d++ = (char) c;
    return dst;
}

size_t
strlen(const char *s)
{
    const char *p = s;

    while (*p != '\0')
        p++;
    return (size_t) (p - s);
}

char *
strcpy(char *dst, const char *src)
{
    char *d = dst;

    while ((*d++ = *src++) != '\0')
        ;
    return dst;
}

char *
strcat(char *dst, const char *src)
{
    strcpy(dst + strlen(dst), src);
    return dst;
}

int
strcmp(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int) (unsigned char) *a - (int) (unsigned char) *b;
}
