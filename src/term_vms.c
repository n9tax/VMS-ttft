/*
 * Copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 */

/**
 * \file
 * VMS backend for the terminal I/O layer.
 *
 * Output goes out with $QIO and IO$M_NOFORMAT rather than through the C
 * run-time. Writing to a terminal through stdio on VMS produces RMS records,
 * and RMS decides on its own what carriage control to attach to each one,
 * which mangles cursor positioning sequences. IO$M_NOFORMAT tells the terminal
 * driver to pass the buffer through untouched, which is exactly what a screen
 * oriented program wants.
 *
 * Input uses IO$_TTYREADALL, which bypasses the driver's line editing and
 * terminator recognition, with IO$M_TIMED and a zero timeout to get the
 * non-blocking behaviour that O_NDELAY provides on UNIX.
 */

#ifdef VMS

#include <descrip.h>
#include <iodef.h>
#include <ssdef.h>
#include <ttdef.h>
#include <starlet.h>
#include <lib$routines.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "term_io.h"
#include "scoreproto.h"

/* I/O status block.
 *
 * For a terminal read the last two words matter as much as the first two. The
 * driver reports the character that ended the read in the terminator field and
 * does *not* place it in the caller's buffer, so a read ended by Return comes
 * back with a transfer count of zero and the CR sitting in the IOSB. Code that
 * only looks at the count never sees that character at all. See term_getch().
 */
struct iosb {
    unsigned short status;
    unsigned short count;
    unsigned short terminator;
    unsigned short terminator_size;
};

/* Terminal characteristics, as returned by IO$_SENSEMODE. The second longword
 * carries the TT$M_ flags in its low 24 bits and the page length in the high
 * byte; the third carries the TT2$M_ flags.
 */
struct tt_mode {
    unsigned char class;
    unsigned char type;
    unsigned short page_width;
    unsigned int basic;
    unsigned int extended;
};

static unsigned short tt_chan = 0;
static struct tt_mode saved_mode;
static bool mode_modified = false;

void
term_init(void)
{
    $DESCRIPTOR(tt_name, "TT:");
    $DESCRIPTOR(cmd_name, "SYS$COMMAND");
    struct tt_mode mode;
    struct iosb iosb;
    int status;

    /* TT: is the process's terminal, the closest thing VMS has to /dev/tty.
     * Fall back to SYS$COMMAND for the cases where TT: is not defined.
     */
    status = sys$assign(&tt_name, &tt_chan, 0, 0);
    if ((status & 1) == 0)
	status = sys$assign(&cmd_name, &tt_chan, 0, 0);

    if ((status & 1) == 0) {
	fprintf(stderr, "Cannot assign a channel to the terminal (%d).\n",
		status);
	exit(status);
    }

    status = sys$qiow(0, tt_chan, IO$_SENSEMODE, &iosb, 0, 0,
		      &saved_mode, sizeof(saved_mode), 0, 0, 0, 0);

    if ((status & 1) != 0 && (iosb.status & 1) != 0) {
	mode = saved_mode;

	/* An OPCOM or MAIL broadcast landing in the middle of the well would
	 * scribble over the display, and the game has no way to notice. Turn
	 * broadcasts off for the duration.
	 */
	mode.basic |= TT$M_NOBRDCST;

	/* Turn off escape sequence recognition. With it on, the driver parses
	 * cursor keys itself and what reaches the program is the body of the
	 * sequence without the ESC that introduced it -- a left arrow arrives
	 * as a bare '[' then 'D'. The game wants the raw bytes and does its
	 * own decoding. term_fini() puts the original characteristics back.
	 */
	mode.basic &= ~TT$M_ESCAPE;

	status = sys$qiow(0, tt_chan, IO$_SETMODE, &iosb, 0, 0,
			  &mode, sizeof(mode), 0, 0, 0, 0);

	if ((status & 1) != 0 && (iosb.status & 1) != 0)
	    mode_modified = true;
    }

    atexit(term_fini);
}

void
term_fini(void)
{
    struct iosb iosb;

    if (tt_chan == 0)
	return;

    /* Put the display back before letting go of the channel: attributes off,
     * character set back to ASCII, cursor visible again. term_init() registers
     * this with atexit(), so it happens however the image exits, not only when
     * main() runs to the end.
     */
    term_restore_screen();

    if (mode_modified) {
	sys$qiow(0, tt_chan, IO$_SETMODE, &iosb, 0, 0,
		 &saved_mode, sizeof(saved_mode), 0, 0, 0, 0);
	mode_modified = false;
    }

    sys$dassgn(tt_chan);
    tt_chan = 0;
}

void
term_write_raw(const char *buf, uint16_t len)
{
    struct iosb iosb;

    sys$qiow(0, tt_chan, IO$_WRITEVBLK | IO$M_NOFORMAT, &iosb, 0, 0,
	     (char *) buf, len, 0, 0, 0, 0);
}

/* Characters already collected from the terminal but not yet handed out.
 *
 * Reading a byte at a time was a $QIO per keystroke, and worse, it asked the
 * driver to split a three byte cursor key sequence across three separate
 * reads. Taking whatever is waiting in one go means a whole sequence arrives
 * together, and cuts the system call count in the game loop as well, which is
 * worth having on a slow machine.
 */
#define IN_BUF_SIZE 16

static char in_buf[IN_BUF_SIZE];
static uint16_t in_used = 0;
static uint16_t in_next = 0;

bool
term_getch(char *c)
{
    struct iosb iosb;
    int status;

    if (in_next < in_used) {
	*c = in_buf[in_next++];
	return true;
    }

    in_next = 0;
    in_used = 0;

    /* P3 is the timeout in seconds. Zero, together with IO$M_TIMED, means
     * complete immediately with whatever is already in the type-ahead buffer.
     * A status of SS$_TIMEOUT is the ordinary "nothing typed" case, so the
     * transfer count is what actually decides.
     *
     * IO$M_NOFILTR stops the driver acting on control characters on their way
     * through. Between that and clearing TT$M_ESCAPE in term_init(), what
     * arrives here should be exactly what was typed.
     */
    status = sys$qiow(0, tt_chan,
		      IO$_TTYREADALL | IO$M_NOECHO | IO$M_TIMED | IO$M_NOFILTR,
		      &iosb, 0, 0, in_buf, sizeof(in_buf), 0, 0, 0, 0);

    if ((status & 1) == 0)
	return false;

    in_used = iosb.count;

    /* Recover the character that ended the read.
     *
     * A terminal read hands back the terminating character in the IOSB rather
     * than in the buffer, and the transfer count covers only what came before
     * it. IO$_TTYREADALL is supposed to recognise no terminators at all, but
     * this driver still ends a read on CR and on ESC, and both were being
     * dropped on the floor: Return did nothing whatsoever, and a cursor key
     * arrived as a bare '[' and a letter with its escape missing.
     *
     * SS$_TIMEOUT is the ordinary "nothing more to read" completion and
     * carries no terminator, so only a normal completion is trusted here.
     *
     * The terminator size is the reliable indicator that there was one at all.
     * A read that completed because the buffer filled rather than because
     * something ended it also reports SS$_NORMAL, and trusting the terminator
     * character on its own would insert a stray byte into the input. Both
     * fields have to say a terminator is present. A Return gives
     * status=0001 count=0 term=13 termsize=1.
     */
    if (iosb.status == SS$_NORMAL && iosb.terminator_size != 0 &&
	iosb.terminator != 0 && in_used < IN_BUF_SIZE)
	in_buf[in_used++] = (char) (iosb.terminator & 0xff);

    if (in_used == 0)
	return false;

    *c = in_buf[in_next++];
    return true;
}

/* VMS keeps time as a 64-bit count of 100ns units. A 1/60s tick is 166667 of
 * them.
 */
#define TICK_100NS 166667u

static unsigned int tick_due[2];
static bool tick_due_valid = false;

/* Advance a 64-bit VMS time by amount, carrying into the high longword. */
static void
time_add(unsigned int *t, unsigned int amount)
{
    unsigned int lo = t[0] + amount;

    if (lo < t[0])
	t[1]++;

    t[0] = lo;
}

/* out = a - b. Returns false when a is no later than b. */
static bool
time_diff(const unsigned int *a, const unsigned int *b, unsigned int *out)
{
    if (a[1] < b[1] || (a[1] == b[1] && a[0] <= b[0]))
	return false;

    out[1] = a[1] - b[1];
    out[0] = a[0] - b[0];

    if (a[0] < b[0])
	out[1]--;

    return true;
}

void
term_sleep(uint16_t ticks)
{
    unsigned int now[2];
    unsigned int remain[2];
    float seconds;

    if (ticks == 0)
	return;

    /* Sleep until an absolute deadline rather than for a fixed duration.
     *
     * The VAX system clock only ticks every 10ms, so a request to wait 1/60s
     * is rounded up to 20ms and every single tick of the game loses a fifth of
     * its time. Whatever the loop itself spent -- a $QIO write to a 9600 baud
     * terminal is not quick -- was lost on top of that. The game ran perhaps
     * two thirds of the speed it was written for, and no amount of choosing a
     * higher level made up for it.
     *
     * Keeping a running deadline fixes both. Each wait asks only for the time
     * still owed, so a tick that overshot is paid back by the next one waiting
     * less. The average comes out at a true 1/60s even though no individual
     * wait can be that precise.
     *
     * LIB$WAIT rather than $SETIMR/$WAITFR because its interface has been
     * stable across VMS versions, where $SETIMR gained an argument. It does
     * not busy-wait, so it stays polite on a timesharing machine.
     */
    sys$gettim((void *) now);

    if (!tick_due_valid) {
	tick_due[0] = now[0];
	tick_due[1] = now[1];
	tick_due_valid = true;
    }

    time_add(tick_due, (unsigned int) ticks * TICK_100NS);

    /* Already behind, or the deadline is implausibly far off because the game
     * sat still for a while. Write the lost time off and start again from now;
     * trying to claw it back would only produce a burst of zero length waits.
     */
    if (!time_diff(tick_due, now, remain) || remain[1] != 0) {
	tick_due[0] = now[0];
	tick_due[1] = now[1];
	return;
    }

    seconds = (float) remain[0] / 10000000.0F;
    lib$wait(&seconds);
}

const char *
term_user_name(void)
{
    /* DEC C's getenv() knows about USER as well as resolving logical names.
     * If it ever comes back empty the table will show PLAYER for everyone,
     * which is a cosmetic disappointment rather than a fault; asking
     * $GETJPI for JPI$_USERNAME is the next thing to try, and is deliberately
     * not being guessed at here after $GETJPIW took an ACCVIO in term_seed().
     */
    const char *n = getenv("USER");

    return (n != NULL && *n != '\0') ? n : "PLAYER";
}

uint16_t
term_score_files(const char **paths, uint16_t max)
{
    uint16_t n = 0;
    const char *p;

    /* A system-wide logical is the way to put the table somewhere everybody
     * can write:
     *
     *     $ DEFINE/SYSTEM TTFT$SCORES DISK$SCRATCH:[GAMES]TTFT.SCORES
     */
    p = getenv("TTFT$SCORES");
    if (p != NULL && *p != '\0' && n < max)
	paths[n++] = p;

    /* Next to the image. Works if whoever installed the game left the file
     * writable; players without write access to SYSEXE fall through.
     */
    if (n < max)
	paths[n++] = "SYS$COMMON:[SYSEXE]TTFT.SCORES";

    /* The player's own, which always works and is nobody else's business. */
    if (n < max)
	paths[n++] = "SYS$LOGIN:TTFT.SCORES";

    return n;
}

uint16_t
term_seed(void)
{
    unsigned int now[2];
    uint16_t seed;

    /* $GETTIM is the only call here on purpose. An earlier version also mixed
     * in the process ID from $GETJPIW, and that combination took an ACCVIO on
     * a null address the first time it ran. The PID was never worth much: the
     * clock already differs between two runs, and in a two-player game both
     * sides end up on the client's seed anyway.
     *
     * The system time is kept in 100ns units but only advances once per 10ms
     * clock tick, so the low 17 or so bits never change. Take bits above that.
     *
     * The cast keeps this quiet whether the local starlet.h prototypes the
     * argument as a quadword struct or as a plain pointer.
     */
    now[0] = 0;
    now[1] = 0;

    sys$gettim((void *) now);

    seed = (uint16_t) (now[0] >> 16);

    /* A zero seed is fatal: the Galois LFSR in main.c shifts zero to zero
     * forever, and every piece would come out the same. This also covers
     * $GETTIM failing and leaving the buffer as it was.
     */
    return seed != 0 ? seed : 0xace1u;
}

#endif /* VMS */

/* Where the scoreboard hub publishes its mailbox name. SYS$LOGIN: by default,
 * which is right when the hub and the games share one login -- how a show is
 * run. Override with SCORE$RDV if they ever run under different accounts.
 */
const char *
score_rdv_path(void)
{
    static char buf[256];
    const char *p = getenv("SCORE$RDV");

    if (p != NULL && *p != '\0')
	return p;

    strcpy(buf, "SYS$LOGIN:");
    strcat(buf, SCORE_RENDEZVOUS);
    return buf;
}
