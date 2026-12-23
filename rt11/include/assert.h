/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * assert.h - compiled out.  There is nowhere useful to report a failure on
 * RT-11 short of halting the machine, and the one assert in main.c is a
 * consistency check that has never been reachable in play.
 */
#ifndef _RT11_ASSERT_H
#define _RT11_ASSERT_H

#define assert(x) ((void) 0)

#endif
