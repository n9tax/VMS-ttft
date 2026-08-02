/*
 * Copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 */

/**
 * \file
 * A high score table, kept in a file shared by everyone on the machine where
 * that is possible and in the player's own directory where it is not.
 *
 * The file is plain text, one entry to a line:
 *
 *     score level lines name
 *
 * Text rather than a struct written out raw, because the two platforms do not
 * agree on structure padding and a score file is exactly the sort of thing
 * that outlives the build that wrote it.
 *
 * Everything here is portable C. Only the candidate file names and the
 * player's name come from the platform, through term_io.h.
 */

#ifndef HIGH_SCORE_H
#define HIGH_SCORE_H

#include "my_int.h"
#include "my_bool.h"

#define HIGH_SCORE_COUNT 10

/* A VMS username is at most 12 characters, which is roomier than most UNIX
 * login names as well.
 */
#define HIGH_SCORE_NAME_LEN 13

struct high_score {
    uint32_t score;
    uint16_t lines;
    uint16_t level;
    char name[HIGH_SCORE_NAME_LEN];
};

/* Read the table in. Safe to call when there is no file anywhere: the table
 * simply comes back empty. Call once at startup.
 */
extern void high_score_load(void);

/* How many entries the table holds, and the entry at a position. Position 0
 * is the best score. Out of range positions return NULL.
 */
extern uint16_t high_score_count(void);
extern const struct high_score *high_score_entry(uint16_t i);

/* The best score on record, or zero when the table is empty. */
extern uint32_t high_score_best(void);

/* Offer a score to the table, writing the file back out if it places.
 * Returns the position it took, or -1 if it did not make the table.
 */
/* Would this score make the table? Ask before prompting for a name, so the
 * player is only interrupted when they have earned it.
 */
extern bool high_score_would_place(uint32_t score);

/* `name` is what the player typed. It used to be taken from the VMS username,
 * which is wrong the moment a machine is set up for a show: everybody shares
 * one login, so every score on the board would carry the same name.
 */
extern int16_t high_score_add(uint32_t score, uint16_t lines, uint16_t level,
			      const char *name);

/* Which file the scores are being kept in, or NULL if none could be opened.
 * For reporting only.
 */
extern const char *high_score_file(void);

#endif /* HIGH_SCORE_H */
