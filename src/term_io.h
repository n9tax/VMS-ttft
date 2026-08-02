/*
 * Copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 */

/**
 * \file
 * Platform abstraction for terminal input, output, and timing.
 *
 * Every byte the game sends to the terminal passes through this layer. Output
 * is accumulated in a buffer and handed to the platform in a single operation
 * by term_flush(). Nothing reaches the terminal until then.
 *
 * The buffering is not just tidiness. On VMS a write to a terminal through the
 * C run-time goes out as an RMS record, and RMS applies carriage control to
 * each record, which corrupts escape sequences. The VMS backend therefore
 * bypasses RMS entirely with $QIO and IO$M_NOFORMAT, and that wants one large
 * write rather than a hundred small ones. On a real VT220 at 9600 baud the
 * per-write overhead matters as much as the byte count does.
 *
 * Note the deliberate absence of any printf-alike. The game already hand-rolls
 * its number formatting (see format_number_u16() in main.c) to keep the printf
 * machinery out of the image, and this layer keeps that property: term_num()
 * and term_move() cover every case the game actually needs.
 */

#ifndef TERM_IO_H
#define TERM_IO_H

#include "my_int.h"
#include "my_bool.h"

/* Acquire the terminal and put it in a state where single characters can be
 * read without echo or line editing. Terminates the process on failure.
 */
extern void term_init(void);

/* Release the terminal and undo whatever term_init() changed. Safe to call
 * more than once.
 */
extern void term_fini(void);

/* Append to the output buffer. */
extern void term_ch(char c);
extern void term_str(const char *s);
extern void term_mem(const char *s, uint16_t len);

/* Append the decimal representation of n, with no padding or separators. */
extern void term_num(uint16_t n);

/* Append a cursor positioning sequence. Column and row are 1-based, matching
 * the terminal's own numbering. A row of 0 is emitted as an empty parameter,
 * which the terminal treats as row 1.
 */
extern void term_move(uint16_t x, uint16_t y);

/* Push the buffered output to the terminal. */
extern void term_flush(void);

/* Undo every display setting the game changes, and flush. Called by each
 * backend's term_fini(); game code should not need it.
 */
extern void term_restore_screen(void);

/* Non-blocking read of a single raw byte. Returns true and stores the
 * character if one was available, false otherwise.
 *
 * Game code should call term_getkey() instead. This is the primitive the key
 * decoder is built on, and reading raw bytes is what made the arrow keys
 * misbehave in the first place.
 */
extern bool term_getch(char *c);

/* Logical key codes returned by term_getkey(). Ordinary characters come back
 * as themselves, so the special keys start above the byte range.
 */
#define TERM_KEY_NONE   0x0000
#define TERM_KEY_UP     0x0100
#define TERM_KEY_DOWN   0x0101
#define TERM_KEY_LEFT   0x0102
#define TERM_KEY_RIGHT  0x0103
#define TERM_KEY_ENTER  0x0104

/* Non-blocking read of one keystroke, with arrow keys and the various forms
 * of Return decoded. Returns TERM_KEY_NONE when nothing was typed.
 */
extern uint16_t term_getkey(void);

/* Wait for the given number of 1/60th second ticks.
 *
 * On VMS the system clock granularity is 10ms, so a tick is rounded up to the
 * next clock tick and the game runs a little slower than 60Hz. This is
 * preferable to the busy-wait the non-Linux UNIX path uses, which would be
 * antisocial on a timesharing VAX.
 */
extern void term_sleep(uint16_t ticks);

/* A value with enough per-invocation variation to seed the piece randomizer. */
extern uint16_t term_seed(void);

/* Two facts about the machine rather than about the terminal. They live here
 * because these backends are where the platform-specific code goes, and one
 * more header for two functions was not worth it.
 */

/* The name of whoever is logged in, for the high score table. Never NULL;
 * falls back to a constant when the platform will not say.
 */
extern const char *term_user_name(void);

/* Candidate high score files, most preferred first: somewhere shared by the
 * whole machine before somewhere private to the player. Fills up to max
 * entries and returns how many. The caller works down the list until one of
 * them proves writable, so a shared file that this player cannot write costs
 * nothing but a failed open.
 */
extern uint16_t term_score_files(const char **paths, uint16_t max);

/* The full path of the scoreboard hub's rendezvous file, where it publishes
 * the mailbox name that scores are sent to. Read-only as far as this game is
 * concerned: if the file is missing, no scoreboard is running and nothing
 * happens. See notify.h -- every failure on that path is deliberately silent.
 */
extern const char *score_rdv_path(void);

/* Internal: implemented by each platform backend, called only by term_flush().
 * Not for use by game code.
 */
extern void term_write_raw(const char *buf, uint16_t len);

#endif /* TERM_IO_H */
