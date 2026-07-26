# TTFT — Terminal Tetris for Two

Tetris for VT100 and VT220 terminals, drawn with escape sequences and the DEC
special graphics character set. No curses, no shareable libraries, nothing to
install but the image itself.

One player at a terminal, or two players at two terminals on the same machine,
playing head to head with garbage lines going back and forth.

Runs on UNIX and on OpenVMS.

```
lwqqqqqqqqqqqqwk   lk                    lk  lwqq NEXT qqwk O: 4
xx            xx   xx                    xx  xx          xx I: 2
xx Top Score  xx   xx                    xx  xx  aaaaaa  xx S: 3
xx     12,340 xx   xx        []          xx  xx    aa    xx Z: 1
xx            xx   xx        []          xx  xx          xx L: 2
xx Score      xx   xx        []          xx  mvqqqqqqqqqqvj T: 5
xx      9,820 xx   xx        []          xx
xx            xx   xx      aa            xx  Behind by 2,520
xx Lines      xx   xx  aaaaaaaa    aaaa  xx   arrows work.  P pauses
xx         31 xx   xx  aaaaaaaaaaaaaaaa  xx   rotate              rotate
xx            xx   mvqqqqqqqqqqqqqqqqqqqqvj   counter            clockwise
```

## Origin

Many years ago, I wrote an implementation of Tetris for VT100/VT220 terminals.
I was inspired to write it after seeing John Tromp's [entry in the 1989
International Obfuscated C Code Contest](https://github.com/ioccc-src/winner/tree/master/1989/tromp)
that implemented a fully playable version of VT100 Tetris.

I eventually ported the core mechanics of my VT220 Tetris to run on a 8051
microcontroller connected to a Sega Master System game pad and a VT220 terminal
(with no keyboard) for a project at Portland State University. I believe this
was in 1997. Unfortunately that hardware (both the terminal and the 8051 board)
and source code are lost to time.

After seeing some of Adrian Black's videos about the [Plexus
P/20](https://youtu.be/lBprWU9cHXs?si=81Ji5NabZubfZgmB) inspired me to revive
this long dead project. What would an implementation of terminal Tetris look
like for a very low powered Unix system? How many modern Tetris quality-of-life
improvements could be added? That is this project.

— Ian D. Romanick

This repository carries that work forward with an OpenVMS port.

## Requirements

- A VT100 or VT220, or a terminal emulator pretending to be one.
- An 80 by 24 screen. The layout assumes exactly that.
- UNIX with a C89 compiler, or OpenVMS V6.2 or later with DEC C.

## Building on UNIX

```sh
cd src
make
./ttft
```

`make clean` removes the objects and the generated piece table.

## Building on OpenVMS

Copy the tree to the VAX, keeping `[.SRC]` and `[.VMS]` side by side, set
default to `[.VMS]`, and run one of:

```
$ MMS                   ! or MMK
$ @BUILD                ! plain DCL, no MMS needed
```

Both produce `TTFT.EXE` in `[.VMS]`. `MMS DEBUG=1` or `@BUILD DEBUG` gives a
debug build.

## Installing on OpenVMS

To build an installable kit:

```
$ @MAKEKIT
```

That produces `TTFT010.A`, a VMSINSTAL saveset holding the image, the
installation procedure, and the release notes. Install it from a privileged
account:

```
$ @SYS$UPDATE:VMSINSTAL TTFT010 device:[directory]
```

Add `OPTIONS N` to that line to read the release notes first. The image goes
into `SYS$SYSTEM`, and the installer creates a world-writable high score file
alongside it. Then:

```
$ TTFT :== $SYS$SYSTEM:TTFT.EXE
$ TTFT
```

See [vms/README.md](vms/README.md) for the details of the port, two-player
setup, and troubleshooting.

## Controls

| | Menus | Playing |
|---|---|---|
| `a` / left arrow | move left | move piece left |
| `d` / right arrow | move right | move piece right |
| `w` / up arrow | move up, or to the row above | rotate clockwise |
| `s` / down arrow | move down, or to the row below | hard drop |
| `q` | — | rotate counter-clockwise |
| `e` | — | rotate clockwise |
| `p` | — | pause (one player only) |
| `r` | — | redraw the screen |
| Return, Enter, or space | choose | — |
| Tab | skip the row | — |

Return, keypad Enter, and space are all accepted wherever a menu wants a
choice, so a keyboard without a dedicated Return key is fine.

Up and down move between rows of the menu once a row has nowhere further to go,
so a row already passed — or skipped with Tab by accident — can be gone back
to.

## Two players

Both players start the game from their own terminal and choose **2 Player**.
Start them a few seconds apart; the two processes find each other through a
shared file, and a simultaneous start is the one case the arbitration can get
wrong.

The score box grows in a two-player game, carrying the other player's score and
line count underneath your own, and the gap between the two scores is shown
beside the well. Every hundred points they pull ahead, the game will mention
it.

Clearing two or more lines at once sends garbage to the other player, arriving
at the bottom of their well with a hole in each line. How many a Tetris sends
is set in the menu, from none to eight. The back-to-back bonus adds one more.

Pausing is deliberately one-player only; stopping the clock in a two-player
game would just be a way of taking extra thinking time.

On UNIX the two games talk over a System V message queue. On OpenVMS they use
mailboxes — see [vms/README.md](vms/README.md), which covers the case of two
players on different accounts.

## High scores

A ten-entry table is shown on the title screen, with the name taken from
whoever is logged in. Three locations are tried in turn and the first one the
player can write is used, so the table is machine-wide where that is possible
and personal where it is not:

| | UNIX | OpenVMS |
|---|---|---|
| 1 | `$TTFT_SCORES` | `TTFT$SCORES` |
| 2 | `/var/games/ttft.scores` | `SYS$COMMON:[SYSEXE]TTFT.SCORES` |
| 3 | `$HOME/.ttft.scores` | `SYS$LOGIN:TTFT.SCORES` |

For a shared table the file in the middle row has to exist and be writable by
everyone who plays. The VMS kit creates it that way at install time; on UNIX
that is up to whoever set the machine up.

The file is plain text — `score level lines name`, one entry per line — so
editing or deleting it by hand is fine. Nothing locks it, so two players
finishing in the same instant can lose one of the two scores.

## Still to be done

- As completed lines are removed, the graphics used for the remaining blocks
  should stay the same. The only data that is explicitly stored now is whether
  a block is occupied.
- Provide modern "shuffle" RNG mode. Classic NES and Game Boy Tetris would
  select each tetromino at random. This could lead to long droughts. Modern
  Tetris implementations instead shuffle the 7 possible tetrominos. Once all 7
  have been provided, they are shuffled again. This means that a particular
  piece can only occur twice in a row, and that there can be at most 12 pieces
  between occurrences of any particular piece. This is sometimes called
  "7-bag." If you've ever had a long S / Z burst while waiting for an I, you
  know how much less irritating the shuffle RNG mode is.
- In classic RNG mode, a drought counter. When it has been more than 12
  tetrominos since the last I, the game is in drought. Display the running
  tally.
- Allow the RNG seed to be specified somehow.
- Add a "Tetris rate" display.

## Licence

GPL-3.0-only. See [COPYING](COPYING) for the full text.

Copyright © 2026 Ian D. Romanick, who wrote the game.
Portions copyright © 2026 N9TAX for the OpenVMS port.

Upstream is at <https://github.com/ianromanick/ttft>.
