/*
 * Copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 */

/**
 * \file
 * RT-11 backend for the terminal I/O layer.
 *
 * RT-11 has no terminal driver in the VMS or UNIX sense: the console belongs
 * to the resident monitor, and a program talks to it with .TTINR/.TTYOUT/
 * .PRINT and changes its behaviour through bits in the job status word (JSW,
 * location 44). Three of those bits get the game what O_NDELAY and a raw
 * termios give it on UNIX:
 *
 *   TTSPC$  special mode: characters arrive one at a time, unechoed, with no
 *           ^U or rubout processing.
 *   TCBIT$  .TTINR returns at once with the C bit set when nothing has been
 *           typed, instead of suspending the job. (SJ never waits anyway, but
 *           FB and XM do, and this is the only way to poll there.)
 *   TTLC$   lower case is delivered as typed rather than folded to upper.
 *
 * ^S/^Q stay with the monitor, which is right: a VT100 at 9600 baud asks for
 * a pause with XOFF and the monitor honours it without the game knowing.
 *
 * Output is .PRINT of the whole buffer, one EMT rather than one per byte.
 * The monitor's output path was read for what it does to the bytes on the
 * way (RMONSJ.MAC and RMONFB.MAC on the V5.3 kit): it strips bit 7, expands
 * TAB when the terminal has no hardware tabs, and -- in FB, when SET TT CRLF
 * is in force -- counts every printable byte and inserts CR LF at the width.
 * The game sends no TABs, but that column count does not know escape
 * sequences take no room, so it would break the well apart at "column 80" a
 * few rows into every redraw. term_init() turns CRLF off for the duration and
 * term_fini() puts it back. ESC itself goes through untouched; the "$" the
 * monitor shows for ESC is on the echo path only.
 *
 * ^C: by default two of them abort the job wherever it is, and the terminal
 * would be left in reverse video and the line drawing set with no cursor.
 * .SCCA turns ^C into an ordinary character, and term_getch() makes it an
 * orderly exit instead.
 */

#include "rt11.h"
#include "term_io.h"
#include "scoreproto.h"

/* See term_io.h. Tested: in special mode the monitor delivers ESC
 * intact (ESC A at the name prompt is read as a VT52 up arrow, not as "A").
 */
const bool term_esc_dropped = false;

static unsigned saved_jsw;
static volatile unsigned *tcfig = 0;
static unsigned saved_tcfig;
static volatile unsigned ctrlc_flag = 0;
static bool initialised = false;

/* Clock ticks per second: 60, or 50 where CONFIG says so. */
static uint16_t clock_hz = 60;

void
term_init(void)
{
    unsigned p;

    saved_jsw = RT_JSW;
    RT_JSW = saved_jsw | JSW_TTSPC | JSW_TCBIT | JSW_TTLC;

    rt_scca(&ctrlc_flag);
    rt_rctrlo();

    /* $TCFIG holds the address of the terminal configuration word, in SJ and
     * in FB alike (under multi-terminal support it is the first word of the
     * console's control block, which is where the CRLF$ bit lives there).
     * Anything implausible and the setting is simply left alone.
     */
    p = rt_gval(RMON_TCFIG);
    if (p != 0 && (p & 1) == 0) {
	tcfig = (volatile unsigned *) p;
	saved_tcfig = *tcfig;
	*tcfig = saved_tcfig & ~TCFIG_CRLF;
    }

    if (rt_gval(RMON_CONFIG) & CONFIG_CLK50)
	clock_hz = 50;

    initialised = true;
}

void
term_fini(void)
{
    if (!initialised)
	return;
    initialised = false;

    term_restore_screen();

    if (tcfig != 0)
	*tcfig = saved_tcfig;

    rt_scca(0);
    RT_JSW = saved_jsw;
}

/* .PRINT stops at a NUL (adding CR LF) or a 0200 byte (adding nothing), so the
 * buffer is copied out in pieces with 0200 on the end. The game never sends
 * either byte; if one ever turned up it goes out alone through .TTYOUT rather
 * than cutting the string short.
 */
#define CHUNK 256

void
term_write_raw(const char *buf, uint16_t len)
{
    static char chunk[CHUNK + 1];
    uint16_t n = 0;

    while (len > 0) {
	char c = *buf++;

	len--;
	if (c == '\0' || c == (char) 0200) {
	    if (n > 0) {
		chunk[n] = (char) 0200;
		rt_print(chunk);
		n = 0;
	    }
	    rt_ttyout(c);
	    continue;
	}
	chunk[n++] = c;
	if (n == CHUNK) {
	    chunk[n] = (char) 0200;
	    rt_print(chunk);
	    n = 0;
	}
    }
    if (n > 0) {
	chunk[n] = (char) 0200;
	rt_print(chunk);
    }
}

/* In special mode the monitor still follows every CR it receives with an LF
 * of its own making (see the input interrupt code in RMONSJ.MAC, label 6$).
 * term_getkey() maps both CR and LF to Enter, so one press of Return would be
 * two Enters: confirm the name and then, a moment later, start a new game from
 * the title screen. An LF directly after a CR is dropped here. No terminal
 * the game supports sends CR LF from a single key on its own, so this loses
 * nothing.
 */
static bool last_was_cr = false;

bool
term_getch(char *c)
{
    int ch;

    for (;;) {
	ch = rt_ttinr();
	if (ch < 0)
	    return false;

	ch &= 0177;
	if (ch == '\n' && last_was_cr) {
	    last_was_cr = false;
	    continue;
	}
	last_was_cr = ch == '\r';
	break;
    }

    /* ^C: leave the way the game itself would, display restored. */
    if (ch == 003 || (ctrlc_flag & 0100000) != 0) {
	term_fini();
	rt_exit();
    }

    *c = (char) ch;
    return true;
}

/* The monitor keeps the time of day as a 32-bit count of clock ticks since
 * midnight, which .GTIM hands over high word first.
 */
static uint32_t
now_ticks(void)
{
    unsigned t[2];

    rt_gtim(t);
    return ((uint32_t) t[0] << 16) | t[1];
}

static uint32_t tick_due;
static uint16_t tick_frac = 0;
static bool tick_due_valid = false;

/* Some RT-11 systems run with no line clock at all -- an 11/23 with the
 * BEVNT jumper out, or a monitor built without clock support -- and then the
 * time of day never moves. Waiting for it to would hang the game on its first
 * tick. If it has not moved after this many polls, give up on it for good and
 * spin a fixed loop per tick instead. The count was chosen so that the
 * fallback loop is roughly a 60th of a second on an 11/23; it is only there
 * so the game is playable, not accurate.
 */
#define DEAD_CLOCK_POLLS 30000u
#define SPIN_PER_TICK    1500u

static bool clock_dead = false;

/* Counts every call to term_sleep(). The title screen sleeps a tick at a time
 * until a key is pressed, so by the time a seed is wanted this reflects how
 * long a person took to press it -- which is all the randomness a clockless
 * machine has to offer.
 */
static uint16_t sleep_calls = 0;

static void
spin_ticks(uint16_t ticks)
{
    volatile uint16_t i;

    while (ticks-- > 0)
	for (i = 0; i < SPIN_PER_TICK; i++)
	    ;
}

/* The most a single call reports beyond what it was asked to wait. A stall
 * longer than this (a disk access, a long redraw) is written off rather than
 * handed to the game, so the piece never leaps half the well at once.
 */
#define MAX_LATE_TICKS 30u

uint16_t
term_sleep(uint16_t ticks)
{
    uint32_t now;
    uint16_t polls = 0;

    sleep_calls++;

    if (ticks == 0)
	return 0;

    if (clock_dead) {
	spin_ticks(ticks);
	return ticks;
    }

    /* Wait until an absolute deadline, the same reasoning as the VMS backend:
     * whatever the loop spent drawing is paid back by the next wait being
     * shorter, so the game holds its speed on average.
     *
     * The game counts in 60ths of a second. On a 50 Hz clock five game ticks
     * are a little over four clock ticks, so the remainder is carried in
     * tick_frac (in units of 1/60 clock tick) rather than being rounded away
     * every time, which would run the game a sixth fast or slow.
     */
    now = now_ticks();

    if (!tick_due_valid) {
	tick_due = now;
	tick_due_valid = true;
    }

    tick_frac += ticks * clock_hz;
    tick_due += tick_frac / 60;
    tick_frac %= 60;

    /* Already behind: a frame took longer to draw than a tick, which at 9600
     * baud is most frames that move anything. The deadline cannot be clawed
     * back with zero-length waits -- the next frame would be just as slow --
     * so restart it from now, and instead tell the game how much time really
     * went by so it can move the piece that much further in one frame.
     */
    if (tick_due <= now) {
	uint32_t late = now - tick_due;
	uint16_t extra = MAX_LATE_TICKS;

	if (late < MAX_LATE_TICKS)
	    extra = (uint16_t) ((uint16_t) late * 60u / clock_hz);
	if (extra > MAX_LATE_TICKS)
	    extra = MAX_LATE_TICKS;

	tick_due = now;
	return ticks + extra;
    }

    /* The deadline is absurdly far off. Midnight, when the count goes back
     * to zero, lands here too.
     */
    if (tick_due - now > 2 * (uint32_t) clock_hz) {
	tick_due = now;
	return ticks;
    }

    while (now < tick_due) {
	uint32_t t = now_ticks();

	if (t == now) {
	    if (++polls == DEAD_CLOCK_POLLS) {
		clock_dead = true;
		return ticks;
	    }
	    continue;
	}
	if (t < now) {			/* midnight */
	    tick_due = t;
	    return ticks;
	}
	now = t;
	polls = 0;
    }

    return ticks;
}

uint16_t
term_seed(void)
{
    uint16_t seed = (uint16_t) now_ticks() ^ (uint16_t) (sleep_calls * 40503u);

    /* A zero seed is fatal: the Galois LFSR in main.c shifts zero to zero
     * forever, and every piece would come out the same.
     */
    return seed != 0 ? seed : 0xace1u;
}

/* The score table lives on DK:, the default device, as TETRIS.SCO (RT-11
 * types are three letters; rt11/stdio.c does the cutting). DK: is normally
 * the system disk; ASSIGN DK to put the table somewhere else.
 */
int
score_dirs(const char **dirs, int max)
{
    if (max <= 0)
	return 0;
    dirs[0] = "DK:";
    return 1;
}

/* There is no scoreboard hub on RT-11 (see notify_rt11.c). The name is
 * returned for completeness and never opened.
 */
const char *
score_rdv_path(void)
{
    return "DK:SCORE.RDV";
}
