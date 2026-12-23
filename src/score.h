/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * score.h - the high score table, shared by every game that feeds the
 * scoreboard.
 *
 * This file and score.c are COPIED into each game, the way term.c is.  They
 * are the canonical copy; edit them here and re-copy outward.
 *
 * The file is plain text, one entry to a line, in a format every game shares
 * so the hub has one parser:
 *
 *     <score> <name> <detail to end of line>
 *     4820 JOE WAVE 7
 *
 * Text rather than a struct written raw, because the games are compiled
 * separately and a score file outlives the build that wrote it.  <name> may
 * not contain a space (score.c substitutes underscores); <detail> may, because
 * it runs to the end of the line.
 *
 * stdio throughout, not open()/read()/write(): those do not link on VAX/VMS
 * under the names DEC C emits.  Nothing here includes a system header, so it
 * drops into any of the games unchanged.
 *
 * Nothing locks the file.  Two players finishing at the same instant can lose
 * one of the two scores; with one shared login at a show that cannot happen
 * anyway, and the failure is a score not recorded rather than a corrupt table.
 */
#ifndef SCORE_H
#define SCORE_H

#include "scorefile.h"

/* Name this game's table.  Call once at startup, before anything else here.
 * `game` becomes the score file's name and the tag the hub puts on the board,
 * so keep it short and uppercase: "INVADERS", "TETRIS", "MINES". */
void score_init(const char *game);

/* Read the table in.  Safe when no file exists anywhere: the table comes back
 * empty.  Call once, after score_init(). */
void score_load(void);

int  score_count(void);
const ScoreEntry *score_entry(int i);
long score_best(void);

/*
 * Would this score make the table?
 *
 * Deliberately separate from score_add() so a game can ask *before* it
 * interrupts the player to type a name.  Being asked for your name when you
 * did not place is the sort of small wrongness that makes a game feel unfinished,
 * and at a show it is a queue of people waiting while somebody types.
 */
int  score_would_place(long score);

/*
 * Record a score under `name`, with a short `detail` string of the game's
 * choosing ("WAVE 7", "LEVEL 12", "EXPERT 4:21") or NULL for none.  Returns
 * the position taken, 0 being the best, or -1 if it did not place.
 *
 * Writes the file, then nudges the scoreboard hub if one is listening.  The
 * nudge cannot fail in any way the caller needs to know about -- see notify.h.
 */
int  score_add(long score, const char *name, const char *detail);

/* Which file the table is being kept in, or NULL if none could be opened.
 * For diagnostics and the "where do my scores go" question. */
const char *score_file(void);



#endif /* SCORE_H */
