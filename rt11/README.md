# TTFT on RT-11

Terminal Tetris for Two, running as an RT-11 `.SAV` program on a PDP-11.
Built and tested on a simulated PDP-11/23 under RT-11 V5.3 SJ and FB, with a
VT100 on the console at 9600 baud.

## Requirements

- A PDP-11 with EIS (11/23, 11/34, 11/40 with EIS, 11/44, 11/73 …). No FPU
  needed. The image is about 28 KB, so any RT-11 system has room for it.
- RT-11 V5. SJ, FB and XM monitors should all work. SJ and FB are tested.
- A VT100 or VT220 (or compatible) on the console, 80×24.
- A line clock is preferred. Without one the game still runs, using a timing
  loop, but its speed is then only roughly right.

## Building (on Linux)

The program is cross-compiled with gcc for the `pdp11-aout` target. Build
the toolchain once (about ten minutes; it installs to `~/opt/pdp11-aout`):

```sh
tools/build-toolchain.sh
```

Then, from the project root:

```sh
make                              # build/TTFT.SAV
make sim                          # copy to the simulator disk and boot RT-11
make image IMAGE=/path/to/disk    # copy to a disk image for the real machine
```

`make -C src` still builds the POSIX version for development.

## Putting it on the machine

`make image` writes `TTFT.SAV` into any RT-11 disk image (RL01/RL02, RK05,
RX, or a single MSCP partition). It saves the original first as
`IMAGE.bak` (once only; it is never overwritten). For a QBone, copy the
disk image off the BeagleBone, run `make image` on it, and copy it back with
the 11 halted (or the drive offline). Then:

```
.RUN TTFT
```

`tools/rt11fs.py IMAGE ls` lists a disk image and `get` copies files off it.

## Playing

The controls are the same as on the other platforms (see the main README).
In addition:

- **^C** quits at any time. The display is put back first, so the monitor's
  prompt is readable afterwards.
- High scores go in `DK:TETRIS.SCO`, a plain text file (`TYPE TETRIS.SCO`).
  RT-11 file types are three letters, so this is the `TETRIS.SCORES` of the
  other ports. To keep it on another disk, `ASSIGN` DK there before running.
- **2 Player** is in the menu but not connected on RT-11 yet. Choosing it
  shows "failed" and goes back to the title. See `src/two_player_rt11.c` for
  the transports considered.
- There is no scoreboard hub on RT-11; the score file is the whole record.

## How it fits RT-11

- **Terminal.** Special mode (JSW `TTSPC$`) with `TCBIT$`, so keys arrive
  one at a time, unechoed and without waiting. ^S/^Q stay with the monitor.
  Output is one `.PRINT` per frame.
- **`SET TT CRLF`** makes the monitor insert CR LF at the terminal width,
  counting escape sequences as printable characters, which would tear the
  screen apart. The game turns it off while running and back on at exit.
- **Return.** In special mode the monitor follows each CR with an LF. The
  game drops that LF, so one Return is one Enter.
- **Timing** is `.GTIM` (clock ticks since midnight) against a running
  deadline. 50 Hz clocks are detected from CONFIG and allowed for.
- **Keeping up.** At 9600 baud, and on an 11/23's CPU, a frame that moves
  anything takes longer than the 1/60 s tick the game is written in. Rather
  than slow down, `term_sleep()` reports how many ticks really went by, and
  the game moves the piece that many ticks' worth: gravity drops several rows
  in one frame when it is owed them, and a hard drop falls a row per tick
  however few frames get drawn. The piece jumps rather than glides at high
  levels, but it lands when it should. A piece that lands part way through
  such a jump is not locked at once, so it still gets the usual moment to be
  slid. A stall of over half a second is written off rather than paid back.
- **Files** use `.LOOKUP`/`.ENTER`/`.READW`/`.WRITW`/`.CLOSE` on channel 0.
  The score file is written whole on close; the old one is replaced only when
  the new one is closed, so a failed write leaves the previous table intact.

All of the above was checked against the monitor sources (`RMONSJ.MAC`,
`RMONFB.MAC`) and `SYSMAC.SML` shipped on the V5.3 kit, and exercised in SIMH.

## Layout

| Path | What |
|---|---|
| `src/term_rt11.c` | terminal, timing, score directory for RT-11 |
| `src/two_player_rt11.c` | two-player stub (interface kept) |
| `src/notify_rt11.c` | scoreboard hub stub |
| `rt11/crt0.s` | entry point: own 4 KB stack, clears BSS, calls `main`, `.EXIT` |
| `rt11/sys.s`, `rt11.h` | the programmed requests used, callable from C |
| `rt11/stdio.c` | `fopen`/`fgets`/`fputs`/`fclose` on RT-11 files |
| `rt11/libc.c` | `mem*`/`str*` |
| `rt11/ttft.ld` | link at 1000 (octal) |
| `tools/mksav.py` | a.out to `.SAV` (block 0 layout checked against DEC's LINK) |
| `tools/rt11fs.py` | read/write files on RT-11 disk images |
| `tools/simtest.sh`, `vt-replay.py` | run the game in SIMH from a script and print the screen |
| `tools/build-toolchain.sh` | the cross compiler |
