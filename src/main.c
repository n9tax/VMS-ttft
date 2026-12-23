/*
 * Copyright © 2026 Ian D. Romanick
 * Portions copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Modified 2026 by N9TAX: OpenVMS port.
 */
/* Nothing in this file talks to the operating system directly. Terminal
 * access, timing, and message passing all go through term_io.h and
 * two_player.h, which have a backend per platform.
 */
#include <string.h>
#include <assert.h>

#include "my_bool.h"
#include "score.h"
#include "term_io.h"
#include "two_player.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof(a[0]))
#define MAX2(a, b) ((a) > (b) ? (a) : (b))

/* Tetris well is 10 blocks wide by 20 blocks tall. This will be drawn as 20
 * characters by 20 characters. The well is drawn 2 lines down from the top of
 * the screen. The new piece is initially drawn at a position affectively
 * above the top of the well.
 *
 * The well is stored as an array of 20 integers for the active play
 * field, 3 extra integers for the area above the well where new
 * pieces spawn, and 4 extra integers at the bottom. The extra at
 * bottom is so large so various access to the well (e.g., collision
 * detection) don't have to perform bounds checks on the array. This
 * is the guardband.
 */
#define WELL_SPAWN 3
#define WELL_GUARD_BAND 4
#define WELL_SIZE (20 + WELL_SPAWN + WELL_GUARD_BAND)

struct tetromino_frame {
    uint16_t shift;
    uint8_t draw_len;
    uint8_t erase_len;
    uint16_t mask[4];
    const char *draw;
    const char *erase;
};

struct tetromino {
    /* One of O, I, S, Z, L, J, or T. */
    char name;

    struct tetromino_frame f[4];
};

#include "tetrominos.h"

/* Shown under the title. Bump the last digit on every change that is built,
 * so a glance at the screen confirms the new image is the one running. The
 * kit name (TTFT010) only carries two digits and stays put for a patch level.
 */
#define TTFT_VERSION "V1.0.1"

struct garbage_state {
    uint16_t garbage;
    int16_t remain;
    uint16_t seed;
};

/* After this number of rows of garbage have been added, a new garbage
 * column is selected.
 */
#define GARBAGE_CHANGE_COUNT 9

struct game_mode {
    uint16_t initial_level;
    uint16_t num_players;
    uint16_t rng_mode;

    /* Lines of garbage sent to the other player for a Tetris. */
    uint16_t tetris_garbage;
};


/* Ask the player to type a name for the score table.
 *
 * Needed because a show runs on one shared login: taking the name from the
 * username would put the same one against every score on the board.
 *
 * Return confirms, which is the one job VMS_dev_notes/TERMINAL_KEYS.md says it
 * is safe for -- a poor key for a timed game action, but this is neither.
 * Space is refused: the score file keeps the name in a whitespace-delimited
 * field, and on a keyboard where space is a game key it arrives here by
 * accident.
 */
static void
read_player_name(char *buf, uint16_t max)
{
    uint16_t n = 0;
    bool dirty = true;

    buf[0] = '\0';

    for (;;) {
	uint16_t k;
	uint16_t i;

	/* Redraw only when the name changed, and wait a tick between polls,
	 * like every other input loop here. This one used to repaint the
	 * field on every pass, which kept a 9600 baud line saturated for as
	 * long as the player took to type.
	 */
	if (dirty) {
	    term_move(28, 13);
	    term_str("NAME: ");
	    term_str(buf);
	    for (i = n; i < max; i++)
		term_ch('_');
	    term_flush();
	    dirty = false;
	}

	k = term_getkey();

	if (k == TERM_KEY_NONE) {
	    term_sleep(1);
	    continue;
	}
	if (k == TERM_KEY_ENTER)
	    break;
	if (k == 8 || k == 127) {
	    if (n > 0) {
		buf[--n] = '\0';
		dirty = true;
	    }
	    continue;
	}
	if (k > 32 && k < 127 && n < max) {
	    buf[n++] = (char) k;
	    buf[n] = '\0';
	    dirty = true;
	}
    }
}

static const char q80[] =
    "qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq";

static const char spc80[] =
    "                                                                                ";

static void
draw_box(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint16_t i;

    term_str("\033(0\033[7m");

    term_move(x, y);
    term_str("lw");
    term_mem(q80, w - 4);
    term_str("wk");

    for (i = 2; i < h; i++) {
        term_move(x, y + i - 1);
        term_str("xx\033[0m");
        term_mem(spc80, w - 4);
        term_str("\033[7mxx");
    }

    term_move(x, y + h - 1);
    term_str("wv");
    term_mem(q80, w - 4);
    term_str("vj\033[0m");
}

/* Note the explicit CR LF at the end of each row below. A bare LF drops a line
 * but leaves the column alone; getting back to column one is the CR's job. On
 * UNIX the terminal driver will insert that CR for you unless OPOST is off,
 * which is how this code originally got away with a plain LF. VMS does no such
 * thing under IO$M_NOFORMAT, and every row of the well came out 24 columns
 * further right than the one above it. Spell out both characters.
 *
 * The score box runs from row 3 to row 17 in a one player game. In a two
 * player game it carries on down to row 23, level with the bottom of the well,
 * with the other player's score and line count underneath your own. Knowing
 * where you stand while you are playing is the whole point; before this the
 * first you heard of it was the final score.
 */
static void
draw_well_from_scratch(const uint16_t *well, const uint16_t *piece_counts,
		       bool two_player)
{
    uint16_t i;
    uint16_t j;
    char border[2];

    term_str("\033[3;20f\033[7m\033(0");

    border[0] = 'l';
    border[1] = 'k';
    for (i = WELL_SPAWN; i < 20 + WELL_SPAWN; i++) {
	term_str("\033[7m");
	term_mem(border, 2);
	term_str("\033[m");

	for (j = 15; j > 5; j--) {
	    const uint16_t bit = 1u << j;

	    if ((well[i] & bit) != 0) {
		term_str("aa");
	    } else {
		term_str("  ");
	    }
	}

	term_str("\033[7m");
	term_mem(border, 2);
	term_str("\r\n\033[19C");

	border[0] = 'x';
	border[1] = 'x';
    }

    term_str("mvqqqqqqqqqqqqqqqqqqqqvj\033(B");

    term_str("\033[3f\033[7m\033(0");
    term_str("lwqqqqqqqqqqqqwk\r\n");
    term_str("xx\033[m\033[12C\033[7mxx\r\n");
    term_str("xx\033[m \033(BTop Score  \033(0\033[7mxx\r\n");
    term_str("xx\033[m\033[12C\033[7mxx\r\n");
    term_str("xx\033[m\033[12C\033[7mxx\r\n");
    term_str("xx\033[m \033(BScore      \033(0\033[7mxx\r\n");
    term_str("xx\033[m\033[12C\033[7mxx\r\n");
    term_str("xx\033[m\033[12C\033[7mxx\r\n");
    term_str("xx\033[m \033(BLines      \033(0\033[7mxx\r\n");
    term_str("xx\033[m\033[12C\033[7mxx\r\n");
    term_str("xx\033[m\033[12C\033[7mxx\r\n");
    term_str("xx\033[m \033(BLevel      \033(0\033[7mxx\r\n");
    term_str("xx\033[m\033[12C\033[7mxx\r\n");	/* row 15, level value */
    term_str("xx\033[m\033[12C\033[7mxx\r\n");	/* row 16 */

    if (two_player) {
	/* The labels are the same width as the ones above so the two halves of
	 * the box line up, which is why this says OPPONENT once as a heading
	 * rather than repeating "Their" on every line.
	 */
	term_str("xx\033[m \033(BOPPONENT   \033(0\033[7mxx\r\n");	/* 17 */
	term_str("xx\033[m \033(BScore      \033(0\033[7mxx\r\n");	/* 18 */
	term_str("xx\033[m\033[12C\033[7mxx\r\n");	/* row 19, value */
	term_str("xx\033[m \033(BLines      \033(0\033[7mxx\r\n");	/* 20 */
	term_str("xx\033[m\033[12C\033[7mxx\r\n");	/* row 21, value */
	term_str("xx\033[m\033[12C\033[7mxx\r\n");	/* row 22 */
    }

    term_str("mvqqqqqqqqqqqqvj\033(B");

    term_str("\033[3;46f\033[7m\033(0");
    term_str("lwqq\033[m NEXT \033[7mqqwk\033[B\033[14D");
    term_str("xx\033[m          \033[7mxx\033[B\033[14D");
    term_str("xx\033[m          \033[7mxx\033[B\033[14D");
    term_str("xx\033[m          \033[7mxx\033[B\033[14D");
    term_str("xx\033[m          \033[7mxx\033[B\033[14D");
    term_str("xx\033[m          \033[7mxx\033[B\033[14D");
    term_str("xx\033[m          \033[7mxx\033[B\033[14D");
    term_str("mvqqqqqqqqqqvj\033(B");

    term_str("\033[3;61f\033[0m\033)0");
    for (i = 0; i < 7; i++) {
	term_ch(all_pieces[i].name);
	term_str(": ");
	term_num(piece_counts[i]);
	term_move(61, 4 + i);
    }
}

static void
draw_controls(void)
{
    term_str(
	    "\033[13;46f arrows work.  P pauses"
	    "\033[14;46f rotate              rotate"
	    "\033[15;46f counter            clockwise"
	    "\033[16;46fclockwise          /"
	    "\033[17;46f          \\       /"
	    "\033[18;46f           q     e"
	    "\033[19;46f           a  s  d"
	    "\033[20;46f          /   |   \\"
	    "\033[21;46f      move    |    move"
	    "\033[22;46f     left     |     right"
	    "\033[23;46f            hard"
	    "\033[24;46f            drop"
	    "\033[3;61f\033[0m\033)0");
}

static void
erase_piece(const struct tetromino *t,
	   uint16_t x, uint16_t y, uint16_t rotation)
{
    term_str("\033[m\033(0");
    term_move(22 + 2 * x, y);
    term_mem(t->f[rotation].erase, t->f[rotation].erase_len);
    term_str("\033[m\033(B");
}

static void
draw_piece(const struct tetromino *t,
	   uint16_t x, uint16_t y, uint16_t rotation)
{
    term_str("\033[7m\033(0");
    term_move(22 + 2 * x, y);
    term_mem(t->f[rotation].draw, t->f[rotation].draw_len);
    term_str("\033[m\033(B");
}

static void
draw_complete_lines(const uint16_t *complete, uint16_t count)
{
    uint16_t i;

    for (i = 0; i < count; i++) {
	term_move(22, complete[i]);
	term_str("\033(0\033[5maaaaaaaaaaaaaaaaaaaa");
    }
}

static int
format_number_u16(uint16_t n, char *s)
{
    /* 5 digits and one separator. The NUL is not stored here. */
    char buf[5 + 1];
    uint16_t i = 0;
    uint16_t k = 0;

    /* Generate the characters of the string in reverse order. */
    do {
	if (k == 3) {
	    buf[i++] = ',';
	    k = 0;
	}

	buf[i++] = '0' + (n % 10);
	n /= 10;
	k++;
    } while(n > 0);

    /* Reverse the string from the local buffer to the caller's
     * buffer.
     */
    k = 0;
    do {
	s[k] = buf[i - 1 - k];
	k++;
    } while(k < i);

    s[k++] = '\0';
    return k;
}

static int
format_number_u32(uint32_t n, char *s)
{
    /* 10 digits and 3 separators. The NUL is not stored here. */
    char buf[10 + 3];
    uint16_t i = 0;
    uint16_t k = 0;

    /* Generate the characters of the string in reverse order. */
    do {
	if (k == 3) {
	    buf[i++] = ',';
	    k = 0;
	}

	buf[i++] = '0' + (n % 10);
	n /= 10;
	k++;
    } while(n > 0);

    /* Reverse the string from the local buffer to the caller's
     * buffer.
     */
    k = 0;
    do {
	s[k] = buf[i - (k + 1)];
	k++;
    } while(k < i);

    s[k++] = '\0';
    return k;
}

static void
draw_score(uint32_t score, uint32_t top_score, uint16_t lines, uint16_t level)
{
    /* 10 digits, 3 separators, and a NUL. */
    char buf[10 + 3 + 1];
    int len;

    len = format_number_u32(top_score, buf);
    term_str("\033[m");
    term_move((3 + 2 + 10) - len, 6);
    term_mem(buf, len - 1);

    len = format_number_u32(score, buf);
    term_str("\033[m");
    term_move((3 + 2 + 10) - len, 9);
    term_mem(buf, len - 1);

    len = format_number_u16(lines, buf);
    term_move((3 + 2 + 10) - len, 12);
    term_mem(buf, len - 1);

    len = format_number_u16(level, buf);
    term_move((3 + 2 + 10) - len, 15);
    term_mem(buf, len - 1);
}

/* The other player's figures, in the extra part of the score box. Only called
 * when the box was drawn tall enough to have somewhere to put them.
 */
static void
draw_their_stats(uint32_t their_score, uint16_t their_lines)
{
    /* 10 digits, 3 separators, and a NUL. */
    char buf[10 + 3 + 1];
    int len;

    len = format_number_u32(their_score, buf);
    term_move((3 + 2 + 10) - len, 19);
    term_mem(buf, len - 1);

    len = format_number_u16(their_lines, buf);
    term_move((3 + 2 + 10) - len, 21);
    term_mem(buf, len - 1);
}

/* The gap between the two scores, in the empty rows between the NEXT box and
 * the controls.
 */
static void
draw_lead(uint32_t my_score, uint32_t their_score)
{
    term_move(46, 12);
    term_str("\033[m");

    if (my_score > their_score) {
	term_str("Ahead by ");
	term_num((uint16_t) (my_score - their_score));
    } else if (their_score > my_score) {
	term_str("Behind by ");
	term_num((uint16_t) (their_score - my_score));
    } else {
	term_str("Level pegging");
    }

    /* Clear whatever the last, possibly longer, message left behind. */
    term_mem(spc80, 8);
}

/* Something rude, every hundred points the other player pulls ahead. */
static const char *const taunts[] = {
    "They are pulling ahead.",
    "You are falling behind!",
    "Wake up over there.",
    "That is quite a gap now.",
    "This is getting embarrassing.",
    "Are you even trying?"
};

static void
draw_taunt(uint16_t which)
{
    term_move(46, 11);
    term_str("\033[7m");
    term_str(taunts[which % ARRAY_SIZE(taunts)]);
    term_str("\033[m");
    term_mem(spc80, 4);
}

static void
erase_taunt(void)
{
    term_move(46, 11);
    term_str("\033[m");
    term_mem(spc80, 34);
}

static void
draw_paused(void)
{
    term_move(27, 12);
    term_str("\033[7m  PAUSED  \033[m");
    term_move(24, 14);
    term_str("\033[m P or space to resume");
}

static void
draw_final_scores(uint32_t my_score, uint32_t their_score, bool all_done)
{
    /* 10 digits, 3 separators, and a NUL. */
    char buf[10 + 3 + 1];
    int len;

    if (!all_done) {
        term_move(22, 6);
        term_str("Waiting for other   ");
        term_move(22, 7);
        term_str("   player to finish.");
    }

    term_move(22, 9);
    term_str(" Their score:       ");
    term_move(22, 10);

    len = format_number_u32(their_score, buf);
    term_mem(spc80, 20 - len);

    term_str(buf);
    term_ch(' ');

    term_move(22, 12);
    term_str(" Your score:        ");
    term_move(22, 13);

    len = format_number_u32(my_score, buf);
    term_mem(spc80, 20 - len);

    term_str(buf);
    term_ch(' ');

    if (all_done) {
        term_move(22, 15);

        if (their_score > my_score) {
            term_str("==== You  lost. ====");
        } else if (their_score < my_score) {
            term_str("===== You won! =====");
        } else {
            term_str("==== Tie game!! ====");
        }

        term_move(22, 17);
        term_str("Press a key to exit.");
    }
}


/* Simple LFSR random number generated taken directly from
 * https://en.wikipedia.org/wiki/Linear-feedback_shift_register
 */
static uint16_t
lfsr_galois(uint16_t *seed)
{
    uint16_t lfsr = *seed;
    uint16_t msb = lfsr & 0x8000;

    lfsr <<= 1;
    if (msb != 0)
        lfsr ^= 0x002Du;

    *seed = lfsr;

    return lfsr;
}

static void
game_init_well_state(uint16_t *well)
{
    uint16_t i;

    for (i = 0; i < 23; i++)
	well[i] = 0x003f;

    well[23] = 0xffff;
    well[24] = 0xffff;
    well[25] = 0xffff;
    well[26] = 0xffff;
}

static void
game_set_piece(uint16_t *well, const uint16_t *piece, int x, int y)
{
    uint16_t *w = &well[y];

    w[0] |= (piece[0] >> x);
    w[1] |= (piece[1] >> x);
    w[2] |= (piece[2] >> x);
    w[3] |= (piece[3] >> x);
}

static bool
game_can_do(const uint16_t *well, const uint16_t *piece, int x, int y)
{
    const uint16_t *w = &well[y];

    return ((w[0] & (piece[0] >> x)) == 0 &&
	    (w[1] & (piece[1] >> x)) == 0 &&
	    (w[2] & (piece[2] >> x)) == 0 &&
	    (w[3] & (piece[3] >> x)) == 0);
}

static uint16_t
game_check_complete_lines(const uint16_t *well, uint16_t *which)
{
    uint16_t i;
    uint16_t j = 0;

    /* The first 3 rows of the well are not part of the game board. That is
     * the region where pieces spawn.
     */
    for (i = WELL_SPAWN; i < 20 + WELL_SPAWN; i++) {
	if (well[i] == 0xffff)
	    which[j++] = i;
    }

    return j;
}

static void
game_remove_lines(uint16_t * well, const uint16_t *which, uint16_t count)
{
    uint16_t i;
    uint16_t j;

    for (i = 0; i < count; i++) {
	assert(i == 0 || which[i] > which[i - i]);

	for (j = which[i]; j >= WELL_SPAWN; j--)
	    well[j] = well[j - 1];
    }
}

static void
game_insert_garbage(uint16_t *well, uint16_t count, struct garbage_state *state)
{
    uint16_t i;

    /* Move the stack up by count lines. */
    for (i = 0; i < (WELL_SIZE - WELL_GUARD_BAND) - count; i++)
       well[i] = well[i + count];

    for (/* empty */; i < (WELL_SIZE - WELL_GUARD_BAND); i++) {
       if (--state->remain < 0) {
           /* Select a new garbage column. */
           state->garbage =
               ~((uint16_t)0x8000u >> (lfsr_galois(&state->seed) % 10u));

           /* Reset the counter. */
           state->remain = GARBAGE_CHANGE_COUNT - 1;
       }

       well[i] = state->garbage;
    }
}

/* This is mostly the "guideline scoring system." T-spins are not detected, so
 * extra points are not awarded for those. Access as "(number of lines * 2) +
 * previous was Tetris."
 */
static const uint16_t points_for_lines[] = {
    0, 0, 100, 100, 300, 300, 500, 500, 800, 1200
};

static const uint16_t delay_for_level[] = {
/*   0   1   2   3   4   5   6   7   8   9 */
    48, 43, 38, 33, 28, 23, 18, 13,  8,  6,
     5,  5,  5,  4,  4,  4,  3,  3,  3,  2,
     2,  2,  2,  2,  2,  2,  2,  2,  2,  1,
};

/* Back-to-back bonus is +1 lines of garbage. This bonus should also be awarded
 * for T-spin clears. Perfect clears, which are not currently tracked, should be
 * 10 lines of garbage (total) regardless of the clear count or bonus situation.
 */
static const uint16_t garbage_for_lines[] = {
    0, 0, 0, 0, 1, 1, 2, 2, 4, 5
};

/* Which entry the last game earned, so it can be picked out of the table on
 * the way back to the title screen. -1 when the last game did not place.
 */
static int16_t last_placed = -1;

/* One line of the table. Columns are chosen so the widest possible entry --
 * twelve characters of name, a score in the millions and a fifteen character
 * detail -- still fits.
 */
static void
draw_high_score(uint16_t rank, const ScoreEntry *h, bool highlight)
{
    /* 10 digits, 3 separators, and a NUL. */
    char buf[10 + 3 + 1];
    uint16_t row = 8 + rank;
    uint16_t len;

    term_move(22, row);
    term_str(highlight ? "\033[7m" : "\033[m");

    if (rank + 1 < 10)
	term_ch(' ');

    term_num(rank + 1);
    term_str(". ");

    len = (uint16_t) strlen(h->name);
    term_mem(h->name, len);
    term_mem(spc80, 13 - len);

    len = (uint16_t) format_number_u32((uint32_t) h->score, buf);
    term_mem(spc80, 13 - (len - 1));
    term_mem(buf, len - 1);

    term_str("   ");
    term_str(h->detail);
    term_str("\033[m");
}

static int
do_title_screen(void)
{
    uint16_t n = (uint16_t) score_count();
    uint16_t i;

    /* Cursor off, clear screen. */
    term_str("\033[?25l\033[2J");
    term_move(40 - (23 / 2), 4);
    term_str("Terminal Tetris for Two");
    term_move(40 - (sizeof(TTFT_VERSION) - 1) / 2, 5);
    term_str(TTFT_VERSION);

    if (n > 0) {
	term_move(40 - (11 / 2), 6);
	term_str("HIGH SCORES");

	for (i = 0; i < n; i++)
	    draw_high_score(i, score_entry((int) i), (int16_t) i == last_placed);
    } else {
	term_move(40 - (28 / 2), 8);
	term_str("No high scores recorded yet.");
    }

    term_move(40 - (42 / 2), 20);
    term_str("Press Q to quit, or any other key to play.");
    term_flush();

    /* The highlight belongs to the screen just drawn, not to the next one. */
    last_placed = -1;

    while (true) {
	uint16_t key = term_getkey();

	if (key != TERM_KEY_NONE) {
            if (key == 'q' || key == 'Q')
                return 1;

            return 0;
        }

        term_sleep(1);
    }

    return 0;
}

struct widget {
    int8_t x, y;
    /* Up, right, down, left. */
    int8_t move[4];
    bool selected, highlighted;
    const char *text;
};

struct widget level_widgets[] = {
    { 42, 4, {  0,  1,  5,  0 }, true,  true,  "0" },
    { 48, 4, {  0,  1,  5, -1 }, false, false, "1" },
    { 54, 4, {  0,  1,  5, -1 }, false, false, "2" },
    { 60, 4, {  0,  1,  5, -1 }, false, false, "3" },
    { 66, 4, {  0,  0,  5, -1 }, false, false, "4" },
    { 42, 7, { -5,  1,  0, -1 }, false, false, "5" },
    { 48, 7, { -5,  1,  0, -1 }, false, false, "6" },
    { 54, 7, { -5,  1,  0, -1 }, false, false, "7" },
    { 60, 7, { -5,  1,  0, -1 }, false, false, "8" },
    { 66, 7, { -5,  0,  0, -1 }, false, false, "9" },
    {  1, 4, {  1,  1,  1,  1 }, false, false, "            Initial level of play" },
    { -1, },
};

struct widget players_widgets[] = {
    {  1, 11, {  1,  1,  1,  1 }, false, false, "                     # of players" },
    { 42, 11, {  0,  1,  0,  0 }, true,  false, "1 Player" },
    { 59, 11, {  0,  0,  0, -1 }, false, false, "2 Player" },
    { -1, },
};

struct widget rng_widgets[] = {
    { 42, 15, {  0,  1,  0,  0 }, true,  false, "Classic RNG" },
    { 56, 15, {  0,  0,  0, -1 }, false, false, "Shuffle RNG" },
    {  1, 15, {  1,  1,  1,  1 }, false, false, "Piece selection (not implemented)" },
    { -1, },
};

/* How many lines to dump on the other player for a Tetris. The index into this
 * row is doubled to get the line count, so the choices are 0, 2, 4, 6, and 8.
 * Four is selected by default because that is what the game did before the
 * choice existed.
 */
struct widget garbage_widgets[] = {
    { 42, 18, {  0,  1,  0,  0 }, false, false, "0" },
    { 48, 18, {  0,  1,  0, -1 }, false, false, "2" },
    { 54, 18, {  0,  1,  0, -1 }, true,  false, "4" },
    { 60, 18, {  0,  1,  0, -1 }, false, false, "6" },
    { 66, 18, {  0,  0,  0, -1 }, false, false, "8" },
    {  1, 18, {  1,  1,  1,  1 }, false, false, "         Garbage lines per Tetris" },
    { -1, },
};

struct widget start_widgets[] = {
    { 29, 21, {  0,  1,  0,  0 }, true,  false, "Start" },
    { 42, 21, {  0,  0,  0, -1 }, false, false, "Return to title" },
    { -1, },
};

static void
draw_widget(const struct widget *w)
{
    uint16_t len = strlen(w->text);

    term_move(w->x, w->y);

    term_str(w->highlighted ? "\033[7m" : "\033[0m");
    term_mem(spc80, len + 4);

    term_move(w->x, w->y + 1);
    term_mem(spc80, 2);

    if (w->selected != w->highlighted)
        term_str(w->selected ? "\033[7m" : "\033[0m");

    term_str(w->text);

    if (w->selected != w->highlighted)
        term_str(w->highlighted ? "\033[7m" : "\033[0m");

    term_mem(spc80, 2);

    term_move(w->x, w->y + 2);

    term_mem(spc80, len + 4);
}

static void
draw_widgets(const struct widget *w)
{
    uint16_t i;

    for (i = 0; w[i].x >= 0; i++)
        draw_widget(&w[i]);
}

static void
clear_highlighted(struct widget *w)
{
    uint16_t i;

    for (i = 0; w[i].x >= 0; i++)
        w[i].highlighted = false;
}

static void
copy_selected_to_highlighted(struct widget *w)
{
    uint16_t i;

    for (i = 0; w[i].x >= 0; i++)
        w[i].highlighted = w[i].selected;
}

static int16_t
get_highlighted(struct widget *w)
{
    uint16_t i;

    for (i = 0; w[i].x >= 0; i++)
        if (w[i].highlighted)
            return i;

    return -1;
}

static int16_t
get_selected(struct widget *w)
{
    uint16_t i;

    for (i = 0; w[i].x >= 0; i++)
        if (w[i].selected)
            return i;

    return -1;
}

static bool
do_menu_screen(struct game_mode *mode)
{
    static struct widget *menus[] = {
        level_widgets,
        players_widgets,
        rng_widgets,
        garbage_widgets,
        start_widgets,
    };
    uint16_t m = 0;

    /* Cursor off, clear screen. */
    term_str("\033[?25l\033[2J");

    term_move(2, 2);
    term_str("Arrows or W-A-S-D to move, up and down between rows.");
    term_move(2, 3);
    term_str("Enter or space to choose. Tab to skip a row.");

    copy_selected_to_highlighted(level_widgets);
    clear_highlighted(players_widgets);
    clear_highlighted(rng_widgets);
    clear_highlighted(garbage_widgets);
    clear_highlighted(start_widgets);

    draw_widgets(level_widgets);
    draw_widgets(players_widgets);
    draw_widgets(rng_widgets);
    draw_widgets(garbage_widgets);
    draw_widgets(start_widgets);

    term_flush();

    while (m < ARRAY_SIZE(menus)) {
        int16_t h = get_highlighted(menus[m]);
        int16_t old_h = h;
        int16_t s = get_selected(menus[m]);
        int16_t old_s = s;
        uint16_t old_m = m;
        uint16_t key = term_getkey();
        bool redraw = false;

	if (key != TERM_KEY_NONE) {
            switch (key) {
            /* Up and down move within a row of choices where the row has
             * somewhere to go -- the level grid is two rows deep -- and
             * otherwise step between rows of the menu. That is what makes it
             * possible to go back: before this, a row you had left, or skipped
             * with Tab by accident, was gone for good and the only way to
             * change it was to quit the game and start again.
             */
            case 'w':
            case 'W':
            case TERM_KEY_UP:
                if (menus[m][h].move[0] != 0) {
                    menus[m][h].highlighted = false;
                    h += menus[m][h].move[0];
                    menus[m][h].highlighted = true;
                } else if (m > 0) {
                    menus[m][h].highlighted = false;
                    m--;
                }
                redraw = true;
                break;
            case 'a':
            case 'A':
            case TERM_KEY_LEFT:
                menus[m][h].highlighted = false;
                h += menus[m][h].move[3];
                menus[m][h].highlighted = true;
                redraw = true;
                break;
            case 's':
            case 'S':
            case TERM_KEY_DOWN:
                if (menus[m][h].move[2] != 0) {
                    menus[m][h].highlighted = false;
                    h += menus[m][h].move[2];
                    menus[m][h].highlighted = true;
                } else if (m + 1 < ARRAY_SIZE(menus)) {
                    menus[m][h].highlighted = false;
                    m++;
                }
                redraw = true;
                break;
            case 'd':
            case 'D':
            case TERM_KEY_RIGHT:
                menus[m][h].highlighted = false;
                h += menus[m][h].move[1];
                menus[m][h].highlighted = true;
                redraw = true;
                break;
            case '\t':
                menus[m][h].highlighted = false;
                redraw = true;
                m++;
                break;
            case TERM_KEY_ENTER:
            case ' ':
                s = h;

                if (old_s >= 0)
                    menus[m][old_s].selected = false;

                menus[m][s].selected = true;
                menus[m][s].highlighted = false;
                m++;

                redraw = true;
                break;
            }

            if (redraw) {
                draw_widget(&menus[old_m][old_h]);
                draw_widget(&menus[old_m][h]);
                draw_widget(&menus[old_m][old_s]);
                draw_widget(&menus[old_m][s]);

                if (m != old_m && m < ARRAY_SIZE(menus)) {
                    copy_selected_to_highlighted(menus[m]);
                    draw_widget(&menus[m][get_highlighted(menus[m])]);
                }

                term_flush();
            }
        }

        term_sleep(1);
    }

    mode->initial_level = get_selected(level_widgets);
    mode->num_players = get_selected(players_widgets);
    mode->rng_mode = get_selected(rng_widgets);

    /* The choices are 0, 2, 4, 6, 8, so the index doubled is the line count. */
    mode->tetris_garbage = get_selected(garbage_widgets) * 2;

    return get_selected(start_widgets) <= 0;
}

static int
do_two_player_screen(uint16_t *seed)
{
    const int box_x = 40 - (46 / 2);
    struct tetris_message tm;
    bool i_am_ready = false;
    bool they_are_ready = false;
    uint16_t i;

    draw_box(box_x, 7, 46, 7);

    term_move(box_x + 3, 9);
    term_str("\033(BConnecting to other player...");

    term_flush();

    term_move(box_x + 3 + 30, 9);

    if (connect_to_other_game(seed) < 0) {
        term_str("failed.");
        term_move(box_x + 3, 11);
        term_str("Press a key to return to the title screen.");
        term_flush();

        /* Wait for an acknowledgement rather than dropping straight back to
         * the title screen, so the reason for the failure stays on screen
         * long enough to read.
         */
        for (i = 0; i < 1800; i++) {
            if (term_getkey() != TERM_KEY_NONE)
                break;

            term_sleep(1);
        }

        return -1;
    }

    term_str("connected.");
    term_move(box_x + 3, 10);
    term_str("Press any key when ready to play.");
    term_flush();

    for (i = 0; i < 1800; i++) {
	if (term_getkey() != TERM_KEY_NONE) {
            i_am_ready = true;

            if (!they_are_ready) {
                term_move(box_x + 3, 10);
                term_str("Waiting for the other player... ");
                term_flush();
            }

            send_ready();
        }

        if (poll_message(&tm) > 0) {
            if (tm.msg_type == READY_TO_PLAY) {
                they_are_ready = true;

                if (!i_am_ready) {
                    term_move(box_x + 3, 11);
                    term_str("(Other player is ready.)");
                    term_flush();
                }
            }
        }

        if (i_am_ready && they_are_ready)
            break;

        term_sleep(1);
    }

    if (i == 1800)
        return -1;

    term_move(box_x + 3, 9);
    term_str("                                        ");
    term_move(box_x + 3, 10);
    term_str("3...                                    ");
    term_move(box_x + 3, 11);
    term_str("                                        ");

    term_flush();
    term_sleep(60);
    term_move(box_x + 3 + 5, 10);
    term_str("2...");
    term_flush();
    term_sleep(60);
    term_move(box_x + 3 + 10, 10);
    term_str("1...");
    term_flush();
    term_sleep(60);
    term_move(box_x + 3 + 15, 10);
    term_str("TETRIS!!!");
    term_flush();
    term_sleep(60);

    return 0;
}

struct rng_state {
    uint8_t prev;
    uint8_t curr;
    uint16_t seed;
};

static void
rng_state_init(struct rng_state *s, uint16_t seed)
{
    /* Tetrominos are numbered [0, 6]. For the initial state, select different
     * invalid numbers for curr and prev.
     */
    s->prev = 7;
    s->curr = 8;
    s->seed = seed;
}

static const struct tetromino *
select_piece(struct rng_state *s)
{
    uint8_t rng = (lfsr_galois(&s->seed) >> 8) % 7u;

    /* According to https://harddrop.com/wiki/Tetris_(Game_Boy)#Randomizer, the
     * goal of the Game Boy Tetris randomizer was to prevent getting the same
     * piece 3 times in a row. Maintain the spirit of the algorithm without
     * duplicating all of the details.
     */
    if (s->prev == s->curr) {
        if (s->curr == rng) {
            rng = (lfsr_galois(&s->seed) >> 8) % 7u;

            if (s->curr == rng) {
                rng = (lfsr_galois(&s->seed) >> 8) % 7u;
            }
        }
    }

    s->prev = s->curr;
    s->curr = rng;
    return &all_pieces[rng];
}

enum game_state {
    normal,
    drop_one,

    /* Hard drop state must appear before states where the hard drop input is
     * ignored.
     */
    hard_drop,
    lock_piece,
    clearing_lines,
    spawn_piece,
    close_window,
    waiting_other_game_over,
    waiting_game_over,

    /* A trailing comma here would be C99. DEC C in C89 mode rejects it. */
    game_over
};

static void
play_game(const struct game_mode *mode, uint16_t seed)
{
    const bool two_player = mode->num_players == 2;
    uint16_t well[WELL_SIZE];
    uint16_t piece_counts[7];
    struct garbage_state gs;
    struct rng_state rngs;

    uint16_t x = 4;
    uint16_t y = 0;
    uint16_t rotation = 0;
    uint16_t old_x = 0;
    uint16_t old_y = 0xffff;
    uint16_t old_rotation = 0;
    uint16_t level = mode->initial_level;
    uint16_t delay_reset = delay_for_level[level];
    uint16_t delay = delay_reset;
    uint16_t lines = 0;
    uint32_t score = 0;
    uint32_t their_score = 0;
    uint16_t their_lines = 0;
    bool their_game_over = false;
    bool prev_was_tetris = false;
    uint16_t garbage_lines = 0;

    /* Pausing is a one player courtesy. Stopping the clock in a two player
     * game would just be a way of stealing thinking time.
     */
    bool paused = false;

    /* How many whole hundreds of points behind the player was when last
     * taunted, and how long the taunt has left on screen.
     */
    uint16_t taunt_step = 0;
    int16_t taunt_timer = 0;

    int16_t send_score_delay = 60;

    /* Ticks that really went by during the last pass round the loop, as
     * term_sleep() reports them. Always 1 where drawing keeps up with the
     * clock. On a slow terminal line it is more, and gravity and the hard
     * drop move the piece further per frame to make up for it, so the game
     * plays at its proper speed instead of the speed of the wire.
     */
    uint16_t elapsed = 1;

    /* Ticks owed to gravity beyond the moment the next row was due. */
    uint16_t late = 0;

    int16_t lines_next_level = 10 * (level + 1);

    uint16_t complete[4];
    uint16_t complete_count = 0;	/* set in lock_piece before clearing_lines reads it */

    const struct tetromino *next_piece;
    const struct tetromino *piece;
    enum game_state state;

    gs.garbage = 0;
    gs.remain = 0;
    gs.seed = seed;

    rng_state_init(&rngs, seed);

    game_init_well_state(well);

    /* Cursor off, clear screen. */
    term_str("\033[?25l\033[2J");

    next_piece = select_piece(&rngs);
    piece = next_piece;

    memset(piece_counts, 0, sizeof(piece_counts));
    piece_counts[piece - all_pieces]++;

    draw_well_from_scratch(well, piece_counts, two_player);
    draw_controls();
    draw_score(score, MAX2(score, (uint32_t) score_best()), lines, level);

    if (two_player) {
	draw_their_stats(their_score, their_lines);
	draw_lead(score, their_score);
    }

    draw_piece(piece, x, y, rotation);

    state = spawn_piece;
    while (state != game_over) {
        bool redraw_piece = false;
        bool redraw_score = false;
        struct tetris_message tm;
        uint16_t key = term_getkey();

	/* Pausing stops the clock entirely: no falling, no locking, and no
	 * messages acted on. Only offered in a one player game.
	 */
	if (paused) {
	    if (key == 'p' || key == 'P' || key == ' ') {
		paused = false;

		draw_well_from_scratch(well, piece_counts, two_player);
		draw_score(score, MAX2(MAX2(score, their_score), (uint32_t) score_best()),
                       lines, level);
		draw_piece(piece, x, y, rotation);
		term_flush();
	    }

	    /* Time spent paused, or redrawing on the way out, is not game
	     * time: it must not come back as rows the piece owes.
	     */
	    term_sleep(1);
	    elapsed = 1;
	    continue;
	}

	if ((key == 'p' || key == 'P') && !two_player) {
	    paused = true;
	    draw_paused();
	    term_flush();
	    term_sleep(1);
	    elapsed = 1;
	    continue;
	}

	old_x = x;
	old_y = y;
	old_rotation = rotation;

	if (key != TERM_KEY_NONE) {
	    switch (key) {
            case 'a':
            case 'A':
            case TERM_KEY_LEFT:
		if (x > 0)
		    x--;
		break;

            case 'd':
            case 'D':
            case TERM_KEY_RIGHT:
		x++;
		break;

            case 's':
            case 'S':
            case TERM_KEY_DOWN: {
                if (state < hard_drop)
                    state = hard_drop;

		break;
	    }

            case 'e':
            case 'q':
            case 'E':
            case 'Q':
            case TERM_KEY_UP: {
		/* Up is clockwise, matching every modern Tetris. Testing for
		 * 'e' alone used to send the upper case 'E' the wrong way.
		 */
		bool clockwise = key == 'e' || key == 'E' ||
		                key == TERM_KEY_UP;
		int16_t dir = clockwise ? 1 : -1;
		int16_t delta;

		rotation = (rotation + dir) & 3;

		delta = piece->f[old_rotation].shift - piece->f[rotation].shift;
		x = (int16_t)x >= delta ? x - delta : 0;
		break;
	    }

	    case 'r':
	    case 'R':
		draw_well_from_scratch(well, piece_counts, two_player);
		term_flush();
		break;
	    }
	}

        /* Count down by the time that really passed. delay is unsigned and
         * every state waits for it to reach exactly zero, so it stops there;
         * whatever went past zero is kept in late for gravity to pay out.
         */
        if (elapsed > delay) {
            late += elapsed - delay;
            delay = 0;
        } else {
            delay -= elapsed;
        }

        switch (state) {
        case normal:
        case drop_one:
            if (x != old_x || rotation != old_rotation) {
                if (!game_can_do(well, piece->f[rotation].mask, x, y)) {
                    x = old_x;
                    rotation = old_rotation;
                } else {
                    redraw_piece = true;
                }
            }

            if (state == drop_one) {
                /* One row is due, plus one for every further delay_reset + 1
                 * ticks the loop fell behind (a row every delay_reset + 1
                 * ticks is the speed when it keeps up). Any remainder comes
                 * off the wait for the next row.
                 */
                uint16_t rows = 1;
                uint16_t moved = 0;

                if (late > 0)
                    late--;
                while (late > delay_reset) {
                    late -= delay_reset + 1;
                    rows++;
                }

                while (moved < rows &&
                       game_can_do(well, piece->f[rotation].mask, x, y + 1)) {
                    y++;
                    moved++;
                }

                if (moved == 0) {
                    /* Already resting on something: lock, as before. */
                    state = lock_piece;
                } else {
                    /* Landing part way through a catch-up does not lock the
                     * piece. The player sees it land and gets the usual one
                     * row's grace to slide it, as if the frames had kept up.
                     */
                    redraw_piece = true;
                    state = normal;
                    delay = delay_reset - late;
                }
                late = 0;
            } else if (delay == 0) {
                state = drop_one;
            }
            break;

        case lock_piece: {
            /* old_x and old_rotation are used to ignore lateral movement or
             * rotation while locking. This state will immediately transition to a differnt
             */
	    game_set_piece(well, piece->f[old_rotation].mask, old_x, y);

	    complete_count = game_check_complete_lines(well, complete);
	    if (complete_count > 0) {
                uint16_t idx = 2 * complete_count + prev_was_tetris;

		draw_complete_lines(complete, complete_count);

		lines += complete_count;
		/* level is zero-based, so the guideline multiplier is level + 1.
		 * Multiplying by level alone scored every clear at level 0 as
		 * nothing, and the only points on the board came from hard drops.
		 */
		/* Widen before multiplying. Both operands are 16 bits, and
		 * where int is 16 bits (the PDP-11) the product is computed
		 * in unsigned int and wraps at 65536 before it ever reaches
		 * the 32-bit score: a back-to-back Tetris from level 54 on.
		 */
		score += (uint32_t) (level + 1) * points_for_lines[idx];
		prev_was_tetris = complete_count == 4;

		lines_next_level -= complete_count;
		if (lines_next_level <= 0) {
		    lines_next_level += 10;

		    level++;

                    if (level >= ARRAY_SIZE(delay_for_level))
                        delay_reset = delay_for_level[ARRAY_SIZE(delay_for_level) - 1];
                    else
                        delay_reset = delay_for_level[level];
                }

                delay = 20;
                state = clearing_lines;
                redraw_score = true;

                if (two_player) {
                    uint16_t garbage = garbage_for_lines[idx];

                    /* A Tetris sends whatever the menu was set to rather than
                     * the fixed four. The back-to-back bonus rides on top of
                     * it, as it does for the smaller clears.
                     */
                    if (complete_count == 4)
                        garbage = mode->tetris_garbage +
                                  (idx == 9 ? 1 : 0);

                    send_score(score, garbage, lines, level);
                    send_score_delay = 60;
                }
	    } else {
                state = spawn_piece;
            }
            break;
        }

        case hard_drop:
            /* Ignore lateral movement or rotation during hard drop. */
            x = old_x;
            rotation = old_rotation;

            /* Similar to drop_one except the game stays in this state until
             * transitioning to lock_piece. Also accumulate points along the
             * way. The drop falls a row per tick, so a frame that took
             * several ticks to draw moves it several rows.
             */
            {
                uint16_t n;

                for (n = 0; n < elapsed; n++) {
                    if (!game_can_do(well, piece->f[rotation].mask, x, y + 1)) {
                        state = lock_piece;
                        break;
                    }
                    y++;
                    score += 2;
                    redraw_piece = true;
                }
            }

            redraw_score = true;
            break;

        case clearing_lines:
            if (delay == 0) {
		game_remove_lines(well, complete, complete_count);
		draw_well_from_scratch(well, piece_counts, two_player);

                state = spawn_piece;
                redraw_score = true;
            }
            break;

        case spawn_piece:
	    piece_counts[next_piece - all_pieces]++;

	    x = 4;
	    y = 0;
            old_x = x;
	    rotation = 0;

            old_x = x;
            old_y = y;
            old_rotation = rotation;

	    piece = next_piece;

	    next_piece = select_piece(&rngs);

            delay = delay_reset;
            late = 0;
            state = normal;
            redraw_piece = true;

           if (garbage_lines > 0) {
               game_insert_garbage(well, garbage_lines, &gs);
               draw_well_from_scratch(well, piece_counts, two_player);
               garbage_lines = 0;
           }

	    erase_piece(piece, 14 + piece->f[0].shift, 5, 0);
	    draw_piece(next_piece, 14 + next_piece->f[0].shift, 5, 0);

	    /* If the new piece cannot be placed, the well is full, and the
	     * game is over.
	     */
	    if (!game_can_do(well, piece->f[rotation].mask, x, y)) {
                if (two_player)
                    send_game_over(score);

                delay = 1;
                y = 3;
                state = close_window;
            }

            break;

        case close_window:
            y = old_y;

            /* delay is unsigned, so "<= 0" only ever meant "== 0". It works
             * because delay is always set to a positive value and counted
             * down to exactly zero, but saying so plainly keeps the next
             * reader (and DEC C, which warns about it) from wondering.
             */
            if (delay == 0) {
                if (y < 23) {
                    term_move(22, y);
                    term_str("====================");
                    term_flush();

                    delay = 7;
                    y++;
                } else {
                    /* Offer the score to the table once the curtain has
                     * finished coming down. The result is remembered so the
                     * title screen can pick the new row out.
                     */
                    {
                        /* Only interrupt the player if the score earned it.
                         * Being asked for a name when you did not place is the
                         * small wrongness that makes a game feel unfinished --
                         * and at a show it is a queue of people waiting while
                         * somebody types. */
                        char who[SCORE_NAME_LEN];
                        char detail[SCORE_DETAIL_LEN];
                        uint16_t d = 0;

                        who[0] = '\0';
                        if (score_would_place((long) score))
                            read_player_name(who, SCORE_NAME_LEN - 1);

                        /* "LEVEL n", the detail the board shows beside a
                         * Tetris score. Built by hand: there is no printf
                         * anywhere in this program. */
                        strcpy(detail, "LEVEL ");
                        d = (uint16_t) strlen(detail);
                        if (level >= 10)
                            detail[d++] = (char) ('0' + (level / 10) % 10);
                        detail[d++] = (char) ('0' + level % 10);
                        detail[d] = '\0';

                        last_placed = (int16_t)
                            score_add((long) score, who, detail);
                    }

                    if (two_player) {
                        draw_final_scores(score, their_score, their_game_over);
                        state = waiting_other_game_over;
                    } else {
                        if (last_placed >= 0) {
                            term_move(22, 11);
                            term_str("\033[7m HIGH SCORE  No. ");
                            term_num((uint16_t) (last_placed + 1));
                            term_str(" \033[m");
                        }

                        term_move(22, 13);
                        term_str("Press a key to exit.");

                        state = waiting_game_over;
                    }

                    term_flush();
                }
            }
            break;

        case waiting_other_game_over:
            if (their_game_over)
                state = waiting_game_over;
            break;

        case waiting_game_over:
            if (key != TERM_KEY_NONE)
                state = game_over;
            break;

        case game_over:
            break;
        }

        if (poll_message(&tm) > 0) {
            if (tm.msg_type == SEND_SCORE) {
                /* FINISHME: Some protocol robustness is in order here.
                 * The received score must be >= the existing known score.
                 */
                their_score = tm.msg_data[0];
                garbage_lines += tm.msg_data[1];
                their_lines = (uint16_t) tm.msg_data[2];
                redraw_score = true;
            } else if (tm.msg_type == MY_GAME_OVER) {
                their_game_over = true;
                their_score = tm.msg_data[0];
            }
        }

        /* Every hundred points the other player gets ahead, say so. The step
         * is remembered so one taunt is produced per hundred rather than one
         * per tick, and it resets on catching up so the next slide earns a
         * fresh set.
         */
        if (two_player) {
            if (their_score > score) {
                uint16_t behind = (uint16_t) ((their_score - score) / 100u);

                if (behind > taunt_step) {
                    taunt_step = behind;
                    draw_taunt(behind - 1);
                    taunt_timer = 3 * 60;
                    redraw_score = true;
                }
            } else if (taunt_step != 0) {
                taunt_step = 0;
            }

            if (taunt_timer > 0 && --taunt_timer == 0) {
                erase_taunt();
                term_flush();
            }
        }

        if (redraw_score) {
            draw_score(score, MAX2(MAX2(score, their_score), (uint32_t) score_best()),
                       lines, level);

            if (two_player) {
                draw_their_stats(their_score, their_lines);
                draw_lead(score, their_score);
            }

            if (two_player && (state == waiting_other_game_over ||
                               state == waiting_game_over)) {
                draw_final_scores(score, their_score, their_game_over);
            }
        }

	if (redraw_piece) {
	    erase_piece(piece, old_x, old_y, old_rotation);
	    draw_piece(piece, x, y, rotation);
	}

        /* So the other player knows this player still exists, send the score
         * about once per second.
         */
        if (two_player && --send_score_delay < 0) {
            send_score(score, 0, lines, level);
            send_score_delay = 60;
        }

        if (redraw_score || redraw_piece)
            term_flush();

	elapsed = term_sleep(1);
    }

    return;
}

int
main(int argc, char **argv)
{
    term_init();
    score_init("TETRIS");
    score_load();

    while (true) {
        struct game_mode mode;

        if (do_title_screen() == 1)
            break;

        if (do_menu_screen(&mode)) {
            uint16_t seed = term_seed();

            if (mode.num_players == 2) {
                /* If the connection fails for any reason, go back to the title
                 * screen.
                 */
                if (do_two_player_screen(&seed) < 0)
                    continue;
            }

            play_game(&mode, seed);
        }
    }

    fully_disconnect();

    /* term_fini() puts the display back and flushes. Doing it there rather
     * than here means it also happens when the image exits some other way.
     */
    term_fini();
    return 0;
}
