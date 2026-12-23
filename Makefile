# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Joe <joe@n9tax.com>
#
# RT-11 build: TTFT.SAV for a PDP-11, cross-compiled with gcc for pdp11-aout.
# The POSIX development build is still "make -C src".
#
#   make            build/TTFT.SAV
#   make disk       copy it onto the simulator's system disk
#   make sim        boot RT-11 in SIMH (11/23, RL02) -- then RUN TTFT
#   make image IMAGE=path/to/qbone.dsk
#                   put TTFT.SAV on a copy of the real machine's disk image
#                   (the original is kept as path/to/qbone.dsk.bak)
#   make simtest    boot, play the title screen, print it -- no terminal needed
#   make size       how much of the 11's memory it takes
#   make clean

PDP11   ?= $(HOME)/opt/pdp11-aout/bin/pdp11-aout-
CC       = $(PDP11)gcc
AS       = $(PDP11)as
LD       = $(PDP11)ld
PYTHON  ?= python3

SIMDIR  ?= ../simh
SIMDISK ?= $(SIMDIR)/disks/rt11sys.dsk

# -m40: the 11/40 instruction set, which is what an 11/23 has (EIS: MUL,
#       DIV, ASH, SOB).  No FIS, and the FPU is optional on a KDF11, so
#       -msoft-float -- not that the game has a float anywhere.
# -std=c89 -pedantic: what the VMS port is held to as well, so the source
#       stays buildable by DEC C.
CPU      = -m40 -msoft-float
# min-pagesize=0 and no-delete-null-pointer-checks: on a PDP-11 the bottom
#       of memory is real, and the JSW at 44 is read and written from C.
#       Without these gcc warns about it, and may optimise on the assumption
#       that low addresses cannot be dereferenced.
CFLAGS   = $(CPU) -std=c89 -pedantic -Wall -Os -ffreestanding \
           --param=min-pagesize=0 -fno-delete-null-pointer-checks \
           -Irt11/include -Irt11 -Isrc -Ibuild
LIBGCC   = $(shell $(CC) $(CPU) -print-libgcc-file-name)

B        = build
GAME     = main score scorefile term_io term_rt11 two_player_rt11 notify_rt11
RT       = libc stdio
OBJS     = $(B)/crt0.o $(B)/sys.o $(GAME:%=$(B)/%.o) $(RT:%=$(B)/%.o)

all: $(B)/TTFT.SAV

$(B):
	mkdir -p $(B)

$(B)/tetrominos.h: src/generate-tetrominos.py | $(B)
	$(PYTHON) src/generate-tetrominos.py > $@

$(B)/%.o: src/%.c | $(B)
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/%.o: rt11/%.c | $(B)
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/%.o: rt11/%.s | $(B)
	$(AS) $< -o $@

$(B)/main.o: $(B)/tetrominos.h src/term_io.h src/two_player.h src/score.h

$(B)/ttft.out: $(OBJS) rt11/ttft.ld
	$(LD) -N -T rt11/ttft.ld $(OBJS) $(LIBGCC) -o $@

$(B)/TTFT.SAV: $(B)/ttft.out tools/mksav.py
	$(PYTHON) tools/mksav.py $< $@

size: $(B)/ttft.out
	$(PDP11)size $<

disk: $(B)/TTFT.SAV
	$(PYTHON) tools/rt11fs.py $(SIMDISK) put $(B)/TTFT.SAV TTFT.SAV
	@echo "TTFT.SAV is on $(SIMDISK)"

sim: disk
	cd $(SIMDIR) && ./pdp11 rt11.ini

image: $(B)/TTFT.SAV
	@test -n "$(IMAGE)" || { echo "usage: make image IMAGE=path/to/disk.dsk"; exit 1; }
	@test -f "$(IMAGE).bak" || cp "$(IMAGE)" "$(IMAGE).bak"
	$(PYTHON) tools/rt11fs.py "$(IMAGE)" put $(B)/TTFT.SAV TTFT.SAV
	$(PYTHON) tools/rt11fs.py "$(IMAGE)" ls | grep -i 'TTFT\|free'

simtest: $(B)/TTFT.SAV
	tools/simtest.sh

clean:
	rm -rf $(B)

.PHONY: all size disk sim image simtest clean
