/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * notify_rt11.c - the scoreboard hub link, for a machine with no hub.
 *
 * The hub is a VMS program and RT-11 has no mailboxes to reach it with, so
 * every call is a no-op.  That is the documented behaviour for "no hub is
 * running" (see notify.h): the score has already been written to the game's
 * own table, and nothing a game does may depend on the hub answering.
 */
#include "notify.h"

void notify_placed(const char *game, long score, const char *name,
                   const char *detail, int place)
{
    (void) game;
    (void) score;
    (void) name;
    (void) detail;
    (void) place;
}

void notify_rescan(void)
{
}

int notify_connected(void)
{
    return 0;
}

void notify_shutdown(void)
{
}
