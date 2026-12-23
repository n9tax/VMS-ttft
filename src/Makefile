# Copyright © 2026 Ian D. Romanick
# Portions copyright © 2026 N9TAX
# SPDX-License-Identifier: GPL-3.0-only
#
# Modified 2026 by N9TAX: OpenVMS port.

all: ttft

CC = gcc
CFLAGS = --std=c89 -O -ggdb3 -Wall -DHAVE_DUP2 -DHAVE_UNISTD_H -DHAVE_STDINT_H -DHAVE_STDLIB_H -DHAVE_STDBOOL_H -DHAVE_TERMIOS_H -DHAVE_ATEXIT

OBJS = main.o score.o scorefile.o term_io.o term_unix.o two_player.o notify_posix.o

ttft: $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) -o ttft

main.o: main.c tetrominos.h term_io.h two_player.h score.h scorefile.h scoreproto.h my_bool.h my_int.h
score.o: score.c score.h scorefile.h scoreproto.h notify.h
scorefile.o: scorefile.c scorefile.h scoreproto.h
notify_posix.o: notify_posix.c notify.h scoreproto.h
term_io.o: term_io.c term_io.h my_bool.h my_int.h
term_unix.o: term_unix.c term_io.h scoreproto.h my_bool.h my_int.h
two_player.o: two_player.c two_player.h my_int.h

tetrominos.h: generate-tetrominos.py
	python generate-tetrominos.py > tetrominos.h

# There is no Python for VAX/VMS, so the VMS build uses a checked-in copy of
# the generated header. Refresh it after changing the piece art, and run
# "make vms-header-check" to find out whether it has drifted.
vms-header: generate-tetrominos.py
	python generate-tetrominos.py > ../vms/tetrominos.h

vms-header-check: tetrominos.h
	@diff -u ../vms/tetrominos.h tetrominos.h > /dev/null 2>&1 \
	    && echo "vms/tetrominos.h is up to date" \
	    || { echo "vms/tetrominos.h is STALE; run 'make vms-header'"; exit 1; }

# Replay the game's output onto a screen that follows VMS rules, where a bare
# LF drops a row without returning to column one. A UNIX tty hides that
# difference, so this is the only way to catch a drawing bug of that kind
# without a VAX. "render" prints the screen; "render-check" just fails.
render: ttft
	@cd .. && python3 tools/vms-render.py src

render-check: ttft
	@cd .. && python3 tools/vms-render.py src --check

clean:
	rm -f $(OBJS) ttft tetrominos.h

.PHONY: all clean vms-header vms-header-check render render-check
