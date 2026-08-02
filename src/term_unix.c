/*
 * Copyright © 2026 Ian D. Romanick
 * Portions copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Terminal setup and tick timing lifted from main.c and adapted.
 */

/**
 * \file
 * UNIX backend for the terminal I/O layer.
 */

#ifndef VMS

#ifdef HAVE_UNISTD_H
#include <unistd.h>
#endif

#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif

#ifdef HAVE_TERMIOS_H
#include <termios.h>
#else
#include <termio.h>
#endif

#ifdef linux
#include <time.h>
#endif

#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <sys/times.h>

#include "term_io.h"
#include "scoreproto.h"

static int tty_fd = -1;
static bool tty_modified = false;

#ifdef HAVE_TERMIOS_H
static struct termios saved_mode;
#else
static struct termio saved_mode;
#endif

void
term_init(void)
{
#ifdef HAVE_TERMIOS_H
    struct termios raw;
#else
    struct termio raw;
#endif
    int fd;

    fd = open("/dev/tty", O_RDWR | O_NDELAY);
    if (fd == -1) {
	perror("opening TTY");
	exit(1);
    }

    /* Clearing OPOST matters as much as the echo and line editing do. With it
     * set, the driver turns every LF into CR LF, and the game used to lean on
     * that to get back to column one when drawing the well. VMS applies no
     * such translation under IO$M_NOFORMAT, so the drawing code now emits CR
     * LF for itself and this side has to stop helping. Both platforms then put
     * exactly the same bytes on the wire, which means a problem of this kind
     * shows up when testing on UNIX instead of only on the VAX.
     */
#ifdef HAVE_TERMIOS_H
    tcgetattr(fd, &saved_mode);
    raw = saved_mode;
    raw.c_lflag &= ~(ECHO | ICANON);
    raw.c_oflag &= ~OPOST;
    tcsetattr(fd, TCSAFLUSH, &raw);
#else
    ioctl(fd, TCGETA, &saved_mode);
    raw = saved_mode;
    raw.c_lflag &= ~(ECHO | ICANON);
    raw.c_oflag &= ~OPOST;
    raw.c_iflag &= ~(ICRNL | INLCR);

    /* The curses napms uses VTIME to implement the wait. */
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;

    ioctl(fd, TCSETA, &raw);
#endif

    tty_modified = true;

#ifdef HAVE_DUP2
    dup2(fd, 0);
    dup2(fd, 1);
#else
    close(0);
    dup(fd);

    close(1);
    dup(fd);
#endif

    tty_fd = fd;

#ifdef HAVE_ATEXIT
    atexit(term_fini);
#endif
}

void
term_fini(void)
{
    /* The original code left the terminal in raw mode on exit, which leaves
     * the invoking shell without echo. Put back what was found.
     */
    if (!tty_modified)
	return;

    /* Doing this here rather than at the end of main() means it happens on
     * every exit that runs exit handlers at all, since term_init() registers
     * this with atexit() -- a crash, a connection that could not be made, an
     * interrupt.
     */
    term_restore_screen();

#ifdef HAVE_TERMIOS_H
    tcsetattr(tty_fd, TCSAFLUSH, &saved_mode);
#else
    ioctl(tty_fd, TCSETA, &saved_mode);
#endif

    tty_modified = false;
}

void
term_write_raw(const char *buf, uint16_t len)
{
    uint16_t off = 0;

    while (off < len) {
	int n = write(1, buf + off, len - off);

	if (n <= 0) {
	    /* The descriptor is non-blocking, so a full output queue shows up
	     * here. There is nothing useful to do but retry.
	     */
	    continue;
	}

	off += (uint16_t)n;
    }
}

bool
term_getch(char *c)
{
    return read(0, c, 1) > 0;
}

void
term_sleep(uint16_t ticks)
{
#if defined linux
    uint16_t x = ticks % 60;
    struct timespec duration;

    duration.tv_sec = ticks / 60;
    duration.tv_nsec = 0;

    if (x != 0)
	duration.tv_nsec = 1000000000 / (60 / x);

    nanosleep(&duration, NULL);
#else
    struct tms tm;

    long x = times(&tm) + ticks;

    while (times(&tm) < x)
	;
#endif
}

const char *
term_user_name(void)
{
    const char *n = getenv("USER");

    if (n == NULL || *n == '\0')
	n = getenv("LOGNAME");

    return (n != NULL && *n != '\0') ? n : "PLAYER";
}

uint16_t
term_score_files(const char **paths, uint16_t max)
{
    static char home_path[256];
    uint16_t n = 0;
    const char *p;

    p = getenv("TTFT_SCORES");
    if (p != NULL && *p != '\0' && n < max)
	paths[n++] = p;

    /* The conventional home for this sort of thing. Whether the game can
     * actually write there is up to whoever set the machine up; if not, the
     * player's own file below takes over.
     */
    if (n < max)
	paths[n++] = "/var/games/ttft.scores";

    p = getenv("HOME");
    if (p != NULL && *p != '\0' && n < max) {
	size_t len = strlen(p);

	if (len + sizeof("/.ttft.scores") <= sizeof(home_path)) {
	    strcpy(home_path, p);
	    strcat(home_path, "/.ttft.scores");
	    paths[n++] = home_path;
	}
    }

    return n;
}

uint16_t
term_seed(void)
{
    struct tms t;
    uint16_t seed = (uint16_t) times(&t);

    /* A zero seed is fatal: the Galois LFSR in main.c shifts zero to zero
     * forever, and every piece would come out the same.
     */
    return seed != 0 ? seed : 0xace1u;
}

#endif /* !VMS */

/* The development twin of the VMS version. */
const char *
score_rdv_path(void)
{
    static char buf[256];
    const char *p = getenv("SCORE_RDV");
    const char *d = getenv("SCORE_DIR");

    if (p != NULL && *p != '\0')
	return p;

    strcpy(buf, (d != NULL && *d != '\0') ? d : ".");
    if (buf[strlen(buf) - 1] != '/')
	strcat(buf, "/");
    strcat(buf, SCORE_RENDEZVOUS);
    return buf;
}
