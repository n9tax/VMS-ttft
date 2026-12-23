/*
 * Copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 */

/**
 * \file
 * Platform independent half of the terminal I/O layer: the output buffer and
 * the two formatting helpers. The platform backends supply term_write_raw()
 * and everything else declared in term_io.h.
 */

#include "term_io.h"

/* Large enough that a full redraw by draw_well_from_scratch() followed by
 * draw_controls() fits without an intermediate flush. Those two together come
 * to a little under 2500 bytes.
 */
#define TERM_BUF_SIZE 4096

static char term_buf[TERM_BUF_SIZE];
static uint16_t term_used = 0;

void
term_flush(void)
{
    if (term_used != 0) {
	term_write_raw(term_buf, term_used);
	term_used = 0;
    }
}

void
term_ch(char c)
{
    if (term_used == TERM_BUF_SIZE)
	term_flush();

    term_buf[term_used++] = c;
}

void
term_mem(const char *s, uint16_t len)
{
    /* Overflowing the buffer part way through a sequence is harmless. The
     * byte stream the terminal sees is the same either way.
     */
    while (len > 0) {
	uint16_t space = TERM_BUF_SIZE - term_used;
	uint16_t n = len < space ? len : space;
	uint16_t i;

	for (i = 0; i < n; i++)
	    term_buf[term_used + i] = s[i];

	term_used += n;
	s += n;
	len -= n;

	if (term_used == TERM_BUF_SIZE)
	    term_flush();
    }
}

void
term_str(const char *s)
{
    while (*s != '\0')
	term_ch(*s++);
}

void
term_num(uint16_t n)
{
    /* 65535 is the largest value, so five digits. */
    char buf[5];
    uint16_t i = 0;

    /* Generate the digits in reverse order, then unwind. */
    do {
	buf[i++] = (char)('0' + (n % 10));
	n /= 10;
    } while (n > 0);

    while (i > 0)
	term_ch(buf[--i]);
}

void
term_restore_screen(void)
{
    /* Everything the game changes about the display, put back, in one place.
     *
     * Turning the cursor back on used to happen at the end of main() and
     * nowhere else, so any other way out left the terminal without one. It
     * also only ever turned the cursor on: a game that ended while reverse
     * video or the line drawing character set was still selected left those
     * behind too, which is why the shell prompt afterwards could look wrong
     * as well.
     *
     *   ESC [ m        attributes off, so no lingering reverse video
     *   ESC ( B        G0 back to ASCII, out of the line drawing set
     *   ESC [ ? 25 h   cursor visible again
     *   ESC [ 24 ; 1 f cursor to the bottom left
     *
     * Note the column: the old code said column 0, which is out of range for
     * a 1-based sequence and which some terminals reject outright, taking the
     * rest of the sequence with it.
     */
    term_str("\033[m\033(B\033[?25h\033[24;1f\r\n");
    term_flush();
}

void
term_move(uint16_t x, uint16_t y)
{
    term_str("\033[");

    if (y != 0)
	term_num(y);

    term_ch(';');
    term_num(x);
    term_ch('f');
}

/* Arrow keys arrive as a multi-byte escape sequence: ESC [ A for up, ESC [ D
 * for left, and so on. Reading one byte at a time and switching on it, as the
 * game used to, leaves the ESC and the '[' unmatched and then takes the final
 * letter for an ordinary keystroke. That is why the left arrow used to move
 * the piece right (it ends in 'D') and the up arrow moved it left ('A'), while
 * the right and down arrows ('C' and 'B') did nothing at all.
 *
 * The sequence is decoded across successive calls rather than by waiting for
 * the remaining bytes to turn up. At 9600 baud those three bytes take about
 * three milliseconds, and spinning on the terminal for that long on every
 * keystroke is not worth it on a machine this slow. The cost is that an arrow
 * key is recognised two ticks after a plain one, which is not perceptible.
 */
#define ESC_NONE    0
#define ESC_SEEN    1	/* ESC */
#define ESC_INTRO   2	/* ESC [ or ESC O */

static uint8_t esc_state = ESC_NONE;

/* Set when ESC_INTRO was entered on a bare '[' or 'O' with no ESC before it,
 * and which of the two it was. See the ESC_INTRO case.
 */
static bool esc_bare = false;
static char esc_intro = 0;

/* One character read but not yet handed out; -1 when empty. */
static int16_t pending = -1;

uint16_t
term_getkey(void)
{
    char c;

    if (pending >= 0) {
	c = (char) pending;
	pending = -1;
    } else if (!term_getch(&c)) {
	return TERM_KEY_NONE;
    }

    switch (esc_state) {
    case ESC_NONE:
	if (c == '\033') {
	    esc_state = ESC_SEEN;
	    return TERM_KEY_NONE;
	}

	/* A cursor key whose ESC never arrived.
	 *
	 * Some VMS terminal settings hand over the body of the sequence but
	 * swallow the escape that introduces it, so a left arrow turns up as a
	 * bare '[' followed by 'D'. That is not a decoding problem and the
	 * terminal side of it is dealt with in term_vms.c, but the game should
	 * not be at the mercy of a terminal characteristic either.
	 *
	 * Neither '[' nor 'O' is a key the game uses for anything, so treating
	 * them as introducers in their own right costs nothing and makes the
	 * arrows work whether or not the escape survives the trip.
	 */
	if (term_esc_dropped && (c == '[' || c == 'O')) {
	    esc_state = ESC_INTRO;
	    esc_bare = true;
	    esc_intro = c;
	    return TERM_KEY_NONE;
	}
	break;

    case ESC_SEEN:
	/* '[' is the ANSI cursor key form and 'O' the application keypad
	 * form. Which one a VT sends depends on how it is set, so take both.
	 */
	if (c == '[' || c == 'O') {
	    esc_state = ESC_INTRO;
	    esc_bare = false;
	    return TERM_KEY_NONE;
	}

	esc_state = ESC_NONE;

	/* VT52 cursor keys carry no intermediate byte at all: the arrows are
	 * ESC A through ESC D, with no bracket to wait for. A terminal set to
	 * VT52, or an ANSI one with DECANM turned off, sends these. Without
	 * this case the 'A' falls through as an ordinary keystroke, which is
	 * precisely the confusion this decoder exists to prevent.
	 */
	switch (c) {
	case 'A':
	    return TERM_KEY_UP;
	case 'B':
	    return TERM_KEY_DOWN;
	case 'C':
	    return TERM_KEY_RIGHT;
	case 'D':
	    return TERM_KEY_LEFT;
	default:
	    break;
	}

	/* A bare ESC followed by something else. Drop the ESC and let the
	 * character through rather than swallowing it.
	 */
	break;

    case ESC_INTRO:
	esc_state = ESC_NONE;

	switch (c) {
	case 'A':
	    return TERM_KEY_UP;
	case 'B':
	    return TERM_KEY_DOWN;
	case 'C':
	    return TERM_KEY_RIGHT;
	case 'D':
	    return TERM_KEY_LEFT;
	case 'M':
	    /* ESC O M is the keypad ENTER. */
	    return TERM_KEY_ENTER;
	default:
	    /* A bare '[' or 'O' that turned out not to start a cursor key was
	     * just a letter being typed -- the name prompt at the end of a
	     * game takes letters, and swallowing them there lost the O and
	     * the letter after it, so JOE came out as J. Hand back the
	     * introducer now and the character that followed it next time.
	     * The cost is that the pairs OA..OD, OM and [A..[D still read as
	     * keys, which is the price of the ESC-less VMS workaround above.
	     */
	    if (esc_bare) {
		pending = (int16_t) (unsigned char) c;
		return (uint16_t) (unsigned char) esc_intro;
	    }

	    /* Some other sequence, a function key most likely. Ignore it
	     * rather than letting its final character act as a keystroke.
	     */
	    return TERM_KEY_NONE;
	}
    }

    /* Return arrives as CR from most terminals and as LF from some. Both mean
     * the same thing here, and so does the keypad ENTER handled above.
     */
    if (c == '\r' || c == '\n')
	return TERM_KEY_ENTER;

    return (uint16_t) (unsigned char) c;
}
