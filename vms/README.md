# TTFT on OpenVMS

The OpenVMS port of Terminal Tetris for Two, for DEC C on V6.2 and later.
Single player at one terminal, or two players head to head at two terminals on
the same machine.

## Building

Copy the tree to the VAX keeping `[.SRC]` and `[.VMS]` side by side, set
default to `[.VMS]`, and run one of:

```
$ MMS                   ! or MMK
$ @BUILD                ! plain DCL, no MMS needed
```

Both produce `TTFT.EXE`. `MMS DEBUG=1` or `@BUILD DEBUG` gives a debug build,
which is worth having if you ever need a traceback: an optimised build
attributes a fault to the enclosing routine rather than the call that caused
it.

`BUILD.COM` prints the version of every source file before compiling. The
sources get here by being copied from another machine, and a file that did not
make the trip is otherwise invisible — the build succeeds and the old behaviour
comes back. Compare those version numbers first if a change appears to have had
no effect.

Two escape hatches, neither needed on the systems tested so far. Add either to
the `/DEFINE` list in `BUILD.COM` or `DESCRIP.MMS` if the build complains:

| Macro | For |
|---|---|
| `TTFT_NO_CREMBX_FLAGS` | a `$CREMBX` that takes seven arguments rather than eight |
| `HAVE_STDINT_H` | a DEC C with `<stdint.h>`, so `MY_INT.H` defers to it |

`generate-tetrominos.py` is not used here: there is no Python for VAX/VMS, and
the name contains a hyphen, which ODS-2 does not allow. `TETROMINOS.H` in this
directory is a checked-in copy of its output. After changing the piece art,
regenerate it on the UNIX side with `make vms-header` and copy it across;
`make vms-header-check` reports whether the copy has gone stale.

## Building and installing a kit

```
$ @MAKEKIT              ! builds the image, then the kit
$ @MAKEKIT NOBUILD      ! package the TTFT.EXE already sitting here
```

The result is `TTFT010.A`, a VMSINSTAL saveset holding the image,
`KITINSTAL.COM`, and the release notes. Install from a privileged account:

```
$ @SYS$UPDATE:VMSINSTAL TTFT010 device:[directory]
$ @SYS$UPDATE:VMSINSTAL TTFT010 device:[directory] OPTIONS N   ! + release notes
```

`TTFT.EXE` goes into `SYS$SYSTEM`. Then:

```
$ TTFT :== $SYS$SYSTEM:TTFT.EXE
$ TTFT
```

The kit name is not arbitrary. VMSINSTAL reads `TTFT010` as facility `TTFT`,
version `010` meaning V1.0, and `.A` as the first saveset. Renaming the file
will not change the product it installs. To cut a new version, change `KITNAME`
in `MAKEKIT.COM` **and** rename `TTFT010.RELEASE_NOTES` to match, since
VMSINSTAL looks the notes up by that name.

`KITINSTAL.COM` copies the image with `COPY` rather than the `PROVIDE_IMAGE`
callback, and then checks `F$SEARCH("SYS$SYSTEM:TTFT.EXE")` before reporting
success — testing the path a player will actually type rather than the one the
file was written to. That check is in the install phase rather than the IVP on
purpose: an IVP is optional and the installer can decline to run it, so nothing
that decides whether the installation worked can live only there. The trade is
that VMSINSTAL cannot roll the copy back.

## Two players

Both players run `TTFT` from their own terminal and choose **2 Player**. The
first process to start creates a mailbox and publishes its device name in a
rendezvous file; the second reads the name, connects, and the two exchange a
randomizer seed so both games get the same sequence of pieces.

Start the two a few seconds apart. Without `O_EXCL` — see the linking note
below — `CLAIM_RENDEZVOUS()` decides who is the server by writing its mailbox
name and reading it back to see whether it stuck. Two players starting within
about a tenth of a second of each other is the case that can go wrong; if both
end up waiting, delete the rendezvous file and try again.

The file is `SYS$LOGIN:TTFT.RDV` by default, which works when both players
share an account. For separate accounts, point both at somewhere they can both
write:

```
$ DEFINE/SYSTEM TTFT$RENDEZVOUS DISK$SCRATCH:[GAMES]TTFT.RDV
```

No privileges are needed to play. The mailboxes are temporary and are created
with a protection mask that denies nothing, so the two processes can reach each
other across accounts.

A game that ends badly can leave the rendezvous file behind. The next player to
start detects that the mailbox named in it no longer exists, clears it out, and
takes over as the server, so this recovers on its own.

## High scores

The table holds eight entries and is shown on the title screen. A score that
places asks the player to type a name, because a show runs on one shared login
and the username would put the same name against every score.

The table is `TETRIS.SCORES`, kept the way every game in the arcade keeps its
own so that the scoreboard hub can read it (`VMS_Scoreboard/SCORING.md` is
the contract; `SCORE.C`, `SCOREFILE.C`, `SCOREPROTO.H` and `NOTIFY_VMS.C` are
copies of its `common/` directory and should be refreshed from there, not
edited here). Two directories are tried, and the first the player can write
wins:

1. Whatever the `SCORE_DIR` logical points at, if it is defined.
2. `SYS$LOGIN:`, which always works.

Nothing is shared for writing and no protection needs setting up: the game
owns its file, the hub only reads it. To gather every game's table in one
place for a show:

```
$ DEFINE/SYSTEM SCORE_DIR DISK$SCRATCH:[GAMES]
```

The format is plain text, `score name detail`, one entry to a line, with
`LEVEL n` as the detail. Editing or deleting it by hand is fine. Nothing locks
the file, so two players finishing in the same instant can lose one of the
two scores.

A score that places is also sent to the hub's mailbox, found through
`SYS$LOGIN:SCOREBOARD.RDV` (or `SCORE$RDV`). Every failure on that path is
silent by design; see `NOTIFY.H`.

## How the port works

The game logic in `MAIN.C` is platform independent. Everything that touches the
operating system sits behind three interfaces, each with a UNIX and a VMS
implementation:

| Interface | UNIX | VMS |
|---|---|---|
| `TERM_IO.H` | `TERM_UNIX.C` | `TERM_VMS.C` |
| `TWO_PLAYER.H` | `TWO_PLAYER.C` | `TWO_PLAYER_VMS.C` |
| `HIGH_SCORE.H` | `HIGH_SCORE.C` (portable) | |

Each backend is wrapped in `#ifdef VMS` / `#ifndef VMS` and every platform
compiles all of its own sources, so a stray reference compiles to nothing
rather than failing to link.

**Output does not go through stdio.** Writing to a terminal through the C
run-time on VMS produces RMS records, and RMS attaches carriage control to each
one, which corrupts cursor positioning. All output is buffered by `TERM_IO.C`
and written with a single `$QIO` using `IO$_WRITEVBLK | IO$M_NOFORMAT`, which
hands the bytes to the driver untouched. Batching is worth having on a real
VT220 at 9600 baud regardless.

**Input needs the driver out of the way.** `IO$_TTYREADALL` bypasses line
editing, `IO$M_NOFILTR` stops control characters being filtered, and
`IO$M_TIMED` with a zero timeout gives the non-blocking behaviour that
`O_NDELAY` provides on UNIX. `TERM_INIT()` clears `TT$M_ESCAPE` so the driver
does not parse cursor keys on the program's behalf, and turns off broadcasts so
an OPCOM or MAIL message cannot scribble over the well.

**Channel numbers are not portable between processes.** A System V message
queue identifier means the same thing system-wide, so the UNIX code puts its
`qid` in a message and lets the other player use it. A VMS channel number is
private to the process that assigned it, so the VMS wire format carries the
sender's mailbox *device name* instead, which the receiver passes to `$ASSIGN`.

Both players must be running the same build. The messages carry no version
number, so a mismatch is not detected.

## Platform notes

These are the non-obvious things about VMS that this code has had to
accommodate. Worth reading before changing the terminal or file handling.

### A terminal read does not put the terminating character in the buffer

The driver reports the character that **ended** a read in the IOSB, in the word
after the transfer count, and the count covers only the data before it.
`IO$_TTYREADALL` is documented to recognise no terminators, but in practice
reads still end on CR and on ESC, so code that looks only at `iosb.count` never
sees either character. Pressing Return produces:

```
status=0001 count=0 term=13 termsize=1
```

`TERM_GETCH()` appends the terminator to the data it returns, gated on both
`iosb.terminator_size` and `iosb.terminator` being non-zero — a read that ends
because the buffer filled also reports `SS$_NORMAL`, and trusting the character
alone would insert a stray byte.

A key that appears to send nothing at all may simply be arriving as a
terminator. Check that word before concluding the character never arrived.

### The C run-time's UNIX emulation does not link

`open()`, `read()`, `write()`, `close()`, and `getpid()` do not resolve at link
time, with `<unistd.h>`, with `<unixio.h>`, or with any other header. They
compile without complaint — C89 lets an undeclared function default to `int` —
and then the link fails with an undefined uppercase `OPEN`, `READ`, or `WRITE`.

This is not a missing library. The rest of the C run-time resolves perfectly
well: `fprintf`, `fopen`, `getenv`, `remove`, and the string functions all
link. So the rule for these backends is:

> Use system services, or the standard C library. Never the UNIX emulation.

An undefined **uppercase** symbol at link time is the signature of having
broken that rule. `TERM_SEED()` avoids needing the process ID at all, and the
rendezvous and high score files are handled with stdio.

Under `/STANDARD=ANSI89`, DEC C also declares `fopen()` with the strict
two-argument signature from the C standard and rejects RMS keyword arguments;
`open()` stays variadic and accepts them, but see above.

### Line endings must be spelled out

A LF drops a row and leaves the column alone; getting back to column one is the
CR's job. A UNIX terminal driver inserts that CR unless `OPOST` is cleared,
which is how the original drawing code got away with a bare LF. Under
`IO$M_NOFORMAT` VMS does no such thing. The drawing code emits `\r\n`
explicitly, and the UNIX backend clears `OPOST` so both platforms put identical
bytes on the wire. `make render-check` on the UNIX side replays the output
through VMS rules and fails on any bare LF.

### Timing

The game is built around a 1/60s tick, which the VAX cannot deliver directly:
the system clock only advances every 10ms, so a 16.67ms request is rounded up
to 20ms and each tick loses a fifth of its time. Anything the loop itself spent
came off the top as well.

`TERM_SLEEP()` therefore waits until a running absolute deadline rather than
for a fixed duration. Each call asks only for the time still owed, so a tick
that overshot is repaid by the next one waiting less, and the average comes out
right even though no individual wait can be that precise. It uses `LIB$WAIT`
rather than `$SETIMR`/`$WAITFR` because its interface has been stable across
VMS versions, and it does not busy-wait.

Measured on a real VAX: 600 single ticks at **58.70 Hz**, 97% of intended, and
ten one-second waits at 61.22 Hz. A 2% shortfall is not something a player can
feel. If the game seems slow, it is the falling speeds and not the clock —
those are Nintendo's original frame counts, and levels 0 and 1 are gentle by
design.

## Troubleshooting

**Box drawing appears as lower-case letters.** The terminal is not honouring
the `ESC ( 0` character set switch.

**The display is skewed diagonally.** Something is emitting a bare LF. Run
`make render-check` on the UNIX side.

**Arrow keys do the wrong thing.** The decoder accepts the ANSI form
(`ESC [ A`), the application keypad form (`ESC O A`), the VT52 form (`ESC A`),
and a bare `[` or `O` with no escape at all. If they still misbehave, the bytes
arriving are none of those.

**No cursor after quitting.** `TERM_FINI()` restores it, but a process stopped
in a way that skips exit handlers cannot run. To fix by hand:

```
$ ESC[0,8] = 27
$ WRITE SYS$OUTPUT ESC + "[m" + ESC + "(B" + ESC + "[?25h"
```

**Two-player connects but no messages arrive.** Check what `DVI$_DEVNAM`
returns for the mailbox channel; it is expected to be `_MBAnnn:` and must be
something the other process can `$ASSIGN`.
