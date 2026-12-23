/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * notify.h - the game's side of the link to the scoreboard hub.
 *
 * COPIED into each game alongside score.c.  Two implementations:
 *   notify_vms.c    - a VMS mailbox, found via the rendezvous file
 *   notify_posix.c  - a UDP datagram to localhost, for development
 *
 * Chosen by the build, not by #ifdef: the Makefile compiles the POSIX one,
 * BUILD.COM the VMS one.
 *
 *
 * THE ONE RULE
 *
 * Nothing in here may block, retry, wait, or report a failure the caller has
 * to handle.  Every function returns void and swallows every error.
 *
 * That is not laziness, it is the entire safety argument for putting IPC in a
 * game at all.  The hub is a convenience: the score has already been written
 * to a file that the hub reads at startup, so a message that never arrives
 * costs a second of staleness on a display and nothing else.  Against that,
 * a game that stalls mid-play because a scoreboard process wedged is a
 * disaster in front of an audience -- and at a show the hub is exactly the
 * process somebody will kill and restart.
 *
 * So: non-blocking writes only (IO$M_NOW on VMS), no reply is ever awaited, a
 * missing or stale rendezvous file is normal and silent, and a mailbox that
 * cannot be assigned is forgotten rather than retried in a loop.
 *
 * If you ever find yourself wanting a return code here, the design has gone
 * wrong somewhere else.
 */
#ifndef NOTIFY_H
#define NOTIFY_H

#include "scoreproto.h"

/*
 * Tell the hub that `game`'s table changed because `name` placed `score` at
 * position `place` (0 being best).  `detail` may be NULL.
 *
 * Connects on first use and keeps the channel for the life of the process.
 * Called from score_add(); a game does not normally call this itself.
 */
void notify_placed(const char *game, long score, const char *name,
                   const char *detail, int place);

/* Ask the hub to re-read every table.  For an operator tool, not for games. */
void notify_rescan(void);

/* Drop the connection, if there is one.  Safe to call when there is not, and
 * safe never to call at all -- exiting closes it.  Games that restore the
 * terminal on exit may as well tidy this up in the same place. */
/* Whether a hub endpoint was found.  Games ignore this -- it exists so an
 * operator tool can say "no hub is listening" instead of reporting success it
 * cannot vouch for. */
int  notify_connected(void);

void notify_shutdown(void);

#endif /* NOTIFY_H */
