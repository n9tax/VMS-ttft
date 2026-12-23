/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * scorefile.h - the score file format, and nothing else.
 *
 * Split out from score.h so that a program which only wants to *read* tables
 * does not drag in the machinery for owning one.  The scoreboard hub holds
 * five games' tables at once and never records a score, so it links this and
 * not score.c -- which also means it does not carry a notifier it would never
 * call.
 *
 * One parser, shared by the games and the hub, deliberately: a hub with its
 * own copy of the format would drift from the games the first time either
 * side changed.
 *
 * The format is plain text, one entry to a line:
 *
 *     <score> <name> <detail to end of line>
 *     4820 JOE WAVE 7
 *
 * <name> may not contain a space, or reading the line back would split it
 * (scorefile.c substitutes underscores).  <detail> may, because it runs to the
 * end of the line.  Text rather than a raw struct because the games are
 * compiled separately and a score file outlives the build that wrote it.
 *
 * stdio only: open()/read()/write() do not link on VAX/VMS under the names
 * DEC C emits.  No system header, so this drops into any of the games.
 */
#ifndef SCOREFILE_H
#define SCOREFILE_H

#include "scoreproto.h"

typedef struct {
    long score;
    char name[SCORE_NAME_LEN];
    char detail[SCORE_DETAIL_LEN];
} ScoreEntry;

/* Read up to `max` entries from `path`.  Returns how many were read.  A
 * missing file reads as zero and malformed lines are skipped; neither is an
 * error, because a score file is something a person may well have edited. */
int scorefile_read(const char *path, ScoreEntry *out, int max);

/* Write `n` entries to `path`, replacing what is there.  Returns 0 on success.
 *
 * Deliberately does NOT remove the file first.  On VMS that would stop a new
 * version being created, but a new version inherits the previous version's
 * protection whereas a file created where none exists gets the writing
 * process's default -- so deleting first would mean the first player to place
 * a score turned the show's world-writable shared table into a private one,
 * and every other game silently fell back to its own copy.  The install kit
 * caps version growth with /VERSION_LIMIT instead. */
int scorefile_write(const char *path, const ScoreEntry *in, int n);

/* Copy into a fixed field, replacing anything that would break the format.
 * `allow_space` is for the detail field, which runs to end of line. */
void scorefile_clean(char *dst, int size, const char *src, int allow_space);

#endif /* SCOREFILE_H */
