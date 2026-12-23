$ ! Copyright © 2026 N9TAX
$ ! SPDX-License-Identifier: GPL-3.0-only
$ !
$ ! Build TTFT on OpenVMS with DEC C. Use this when MMS or MMK is not
$ ! available; DESCRIP.MMS does the same job with dependency tracking.
$ !
$ ! Run it from the [.VMS] directory. The sources live one level up in
$ ! [.SRC], and TETROMINOS.H is taken from this directory rather than
$ ! generated, because there is no Python for VAX/VMS.
$ !
$ ! $ @BUILD
$ ! $ @BUILD DEBUG
$ !
$ ! ON ERROR aborts the procedure on an ERROR or SEVERE status, which is what
$ ! stops a failed compile from going on to the link. Informational messages
$ ! (DOLLARID for the '$' in VMS identifiers, QUESTCOMPARE, and so on) and
$ ! warnings do not stop the build.
$ !
$ ! Do not "SET NOON" here, and do not test status by hand as
$ !     IF $STATUS .AND. 1 .EQ. 0 THEN ...
$ ! DCL binds .EQ. tighter than .AND., so that parses as
$ ! "$STATUS .AND. (1 .EQ. 0)", which is always false and never fires. The
$ ! parenthesised form "IF ($STATUS .AND. 1) .EQ. 0" is the correct spelling.
$ !
$ ON ERROR THEN GOTO FAILED
$ ON SEVERE_ERROR THEN GOTO FAILED
$ !
$ IF P1 .EQS. "DEBUG"
$ THEN
$     CFLAGS = "/DEBUG/NOOPTIMIZE"
$     LFLAGS = "/DEBUG"
$ ELSE
$     CFLAGS = "/OPTIMIZE"
$     LFLAGS = ""
$ ENDIF
$ !
$ ! /STANDARD=VAXC would relax the checking, but the code is C89 and is meant
$ ! to stay that way. /DEFINE=VMS selects the VMS backends; the compiler also
$ ! predefines VMS itself, and defining it here keeps the intent visible.
$ ! /INCLUDE picks up TETROMINOS.H from this directory.
$ !
$ ! Two escape hatches, both described in README.MD:
$ !   TTFT_NO_CREMBX_FLAGS  - if SYS$CREMBX here takes seven arguments, not
$ !                           eight.
$ !   HAVE_STDINT_H         - if this DEC C has <stdint.h>, so that MY_INT.H
$ !                           defers to it instead of declaring its own.
$ !                           HAVE_STDBOOL_H likewise for MY_BOOL.H.
$ ! Add them to the /DEFINE list below if the build complains.
$ !
$ CFLAGS = CFLAGS + "/STANDARD=ANSI89/DEFINE=(VMS)/INCLUDE=([],[-.SRC])"
$ !
$ ! Print what is about to be compiled, versions included. The sources arrive
$ ! here by being copied from another machine, and a file that did not make the
$ ! trip is otherwise invisible: the build succeeds and the old behaviour comes
$ ! back. Compare these version numbers if a fix appears to have no effect.
$ !
$ WRITE SYS$OUTPUT "Sources:"
$ WRITE SYS$OUTPUT "  ", F$SEARCH("[-.SRC]MAIN.C")
$ WRITE SYS$OUTPUT "  ", F$SEARCH("[-.SRC]SCORE.C")
$ WRITE SYS$OUTPUT "  ", F$SEARCH("[-.SRC]SCOREFILE.C")
$ WRITE SYS$OUTPUT "  ", F$SEARCH("[-.SRC]SCOREPROTO.H")
$ WRITE SYS$OUTPUT "  ", F$SEARCH("[-.SRC]NOTIFY_VMS.C")
$ WRITE SYS$OUTPUT "  ", F$SEARCH("[-.SRC]TERM_IO.C")
$ WRITE SYS$OUTPUT "  ", F$SEARCH("[-.SRC]TERM_IO.H")
$ WRITE SYS$OUTPUT "  ", F$SEARCH("[-.SRC]TERM_VMS.C")
$ WRITE SYS$OUTPUT "  ", F$SEARCH("[-.SRC]TWO_PLAYER_VMS.C")
$ WRITE SYS$OUTPUT "  ", F$SEARCH("TETROMINOS.H")
$ WRITE SYS$OUTPUT ""
$ !
$ WRITE SYS$OUTPUT "Compiling..."
$ !
$ CC 'CFLAGS' [-.SRC]MAIN.C
$ CC 'CFLAGS' [-.SRC]SCORE.C
$ CC 'CFLAGS' [-.SRC]SCOREFILE.C
$ CC 'CFLAGS' [-.SRC]TERM_IO.C
$ CC 'CFLAGS' [-.SRC]TERM_VMS.C
$ CC 'CFLAGS' [-.SRC]NOTIFY_VMS.C
$ CC 'CFLAGS' [-.SRC]TWO_PLAYER_VMS.C
$ !
$ WRITE SYS$OUTPUT "Linking..."
$ !
$ ! Undefined symbols come back from LINK as %LINK-W-NUDFSYMS, a warning
$ ! rather than an error, and the linker still writes an image. For a build
$ ! that is a failure, so tighten the handler to catch warnings across the
$ ! link only. Compiler warnings deliberately do not stop the build.
$ !
$ ON WARNING THEN GOTO LINK_FAILED
$ !
$ LINK 'LFLAGS' /EXECUTABLE=TTFT.EXE -
      MAIN.OBJ, SCORE.OBJ, SCOREFILE.OBJ, TERM_IO.OBJ, TERM_VMS.OBJ, -
      NOTIFY_VMS.OBJ, TWO_PLAYER_VMS.OBJ
$ !
$ ON ERROR THEN GOTO FAILED
$ !
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "Built TTFT.EXE. To play:"
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "    $ TTFT :== $''F$ENVIRONMENT(""DEFAULT"")'TTFT.EXE"
$ WRITE SYS$OUTPUT "    $ TTFT"
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "To wrap this image as an installable kit without building it again:"
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "    $ @MAKEKIT NOBUILD"
$ WRITE SYS$OUTPUT ""
$ EXIT
$ !
$ LINK_FAILED:
$ SAVED_STATUS = $STATUS
$ SET NOON
$ ! The linker writes an image even when it only warns, so a half-linked
$ ! TTFT.EXE is sitting there. Remove it rather than leave something that
$ ! looks runnable and is not.
$ IF F$SEARCH("TTFT.EXE") .NES. "" THEN DELETE TTFT.EXE;*
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "Link FAILED. See the undefined symbols above."
$ EXIT SAVED_STATUS
$ !
$ FAILED:
$ SAVED_STATUS = $STATUS
$ SET NOON
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "Build FAILED."
$ EXIT SAVED_STATUS
