# Copyright © 2026 N9TAX
# SPDX-License-Identifier: GPL-3.0-only
#
# MMS/MMK description file for TTFT on OpenVMS.
#
#   $ MMS            ! or MMK
#   $ MMS DEBUG=1
#   $ MMS CLEAN
#
# Run from the [.VMS] directory. Sources are in [-.SRC]; TETROMINOS.H comes
# from here rather than being generated, because there is no Python on
# VAX/VMS. See "make vms-header" in the UNIX makefile for regenerating it.
#
# Two escape hatches, both described in README.MD. Add either to the /DEFINE
# list below if the build complains:
#   TTFT_NO_CREMBX_FLAGS - if SYS$CREMBX here takes seven arguments, not eight.
#   HAVE_STDINT_H        - if this DEC C has <stdint.h>, so MY_INT.H defers to
#                          it rather than declaring its own. Likewise
#                          HAVE_STDBOOL_H for MY_BOOL.H.

.IFDEF DEBUG
CFLAGS = /DEBUG/NOOPTIMIZE/STANDARD=ANSI89/DEFINE=(VMS)/INCLUDE=([],[-.SRC])
LFLAGS = /DEBUG
.ELSE
CFLAGS = /OPTIMIZE/STANDARD=ANSI89/DEFINE=(VMS)/INCLUDE=([],[-.SRC])
LFLAGS =
.ENDIF

SRC = [-.SRC]

OBJS = MAIN.OBJ, SCORE.OBJ, SCOREFILE.OBJ, TERM_IO.OBJ, TERM_VMS.OBJ, -
       NOTIFY_VMS.OBJ, TWO_PLAYER_VMS.OBJ

TTFT.EXE : $(OBJS)
	LINK $(LFLAGS) /EXECUTABLE=$(MMS$TARGET) $(OBJS)

MAIN.OBJ : $(SRC)MAIN.C TETROMINOS.H $(SRC)TERM_IO.H $(SRC)TWO_PLAYER.H -
           $(SRC)SCORE.H $(SRC)SCOREFILE.H $(SRC)SCOREPROTO.H -
           $(SRC)MY_BOOL.H $(SRC)MY_INT.H
	$(CC) $(CFLAGS) $(SRC)MAIN.C

NOTIFY_VMS.OBJ : $(SRC)NOTIFY_VMS.C $(SRC)NOTIFY.H $(SRC)SCOREPROTO.H
	$(CC) $(CFLAGS) $(SRC)NOTIFY_VMS.C

SCORE.OBJ : $(SRC)SCORE.C $(SRC)SCORE.H $(SRC)SCOREFILE.H $(SRC)SCOREPROTO.H -
            $(SRC)NOTIFY.H
	$(CC) $(CFLAGS) $(SRC)SCORE.C

SCOREFILE.OBJ : $(SRC)SCOREFILE.C $(SRC)SCOREFILE.H $(SRC)SCOREPROTO.H
	$(CC) $(CFLAGS) $(SRC)SCOREFILE.C

TERM_IO.OBJ : $(SRC)TERM_IO.C $(SRC)TERM_IO.H $(SRC)MY_BOOL.H $(SRC)MY_INT.H
	$(CC) $(CFLAGS) $(SRC)TERM_IO.C

TERM_VMS.OBJ : $(SRC)TERM_VMS.C $(SRC)TERM_IO.H $(SRC)SCOREPROTO.H -
               $(SRC)MY_BOOL.H $(SRC)MY_INT.H
	$(CC) $(CFLAGS) $(SRC)TERM_VMS.C

TWO_PLAYER_VMS.OBJ : $(SRC)TWO_PLAYER_VMS.C $(SRC)TWO_PLAYER.H -
                     $(SRC)TERM_IO.H $(SRC)MY_INT.H
	$(CC) $(CFLAGS) $(SRC)TWO_PLAYER_VMS.C

CLEAN :
	- DELETE *.OBJ;*
	- DELETE TTFT.EXE;*
