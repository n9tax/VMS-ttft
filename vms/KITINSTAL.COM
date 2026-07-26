$ ! Copyright © 2026 N9TAX
$ ! SPDX-License-Identifier: GPL-3.0-only
$ !
$ ! VMSINSTAL procedure for TTFT V1.0.
$ !
$ ! This file is not run by hand. It goes inside the saveset TTFT010.A, and
$ ! VMSINSTAL calls it once per phase with the phase name in P1:
$ !
$ !     $ @SYS$UPDATE:VMSINSTAL TTFT010 device:[directory]
$ !
$ ! MAKEKIT.COM builds the saveset. See README.MD.
$ !
$ ! On why this copies the image itself rather than calling the PROVIDE_IMAGE
$ ! callback: the first version of this file did use PROVIDE_IMAGE, the
$ ! installation reported success, and no image appeared anywhere. The
$ ! callback's exact argument order was guessed at, and a callback given the
$ ! wrong arguments does not necessarily complain. A COPY does exactly one
$ ! thing and can be checked afterwards, which is what matters more here than
$ ! being idiomatic. The trade is that VMSINSTAL cannot roll this back.
$ !
$ IF P1 .EQS. "VMI$_INSTALL" THEN GOTO INSTALL
$ IF P1 .EQS. "VMI$_IVP"     THEN GOTO IVP
$ EXIT VMI$_UNSUPPORTED
$ !
$ !----------------------------------------------------------------------
$ INSTALL:
$ !----------------------------------------------------------------------
$ !
$ ! The VMS backends use $CREMBX with its later argument count and expect
$ ! DEC C rather than VAX C, so refuse anything older than V6.2 rather than
$ ! install something that will not run.
$ !
$ VMI$CALLBACK CHECK_VMS_VERSION VERSION_OK "V6.2"
$ IF .NOT. VERSION_OK THEN GOTO TOO_OLD
$ !
$ ! VMI$KWD is the working directory VMSINSTAL restored saveset A into.
$ !
$ IF F$SEARCH("VMI$KWD:TTFT.EXE") .EQS. "" THEN GOTO NO_SOURCE
$ !
$ VMI$CALLBACK MESSAGE I INSTALLING -
      "Copying TTFT.EXE into SYS$COMMON:[SYSEXE]."
$ !
$ COPY VMI$KWD:TTFT.EXE SYS$COMMON:[SYSEXE]TTFT.EXE
$ SET FILE/PROTECTION=(S:RWED,O:RWED,G:RE,W:RE) SYS$COMMON:[SYSEXE]TTFT.EXE
$ !
$ ! Check the exact thing the player is going to type, not the place the file
$ ! was written to. Those are only the same if SYS$SYSTEM resolves the way
$ ! this procedure assumed, and if it does not then the install has failed
$ ! however well the copy went.
$ !
$ INSTALLED = F$SEARCH("SYS$SYSTEM:TTFT.EXE")
$ IF INSTALLED .EQS. "" THEN GOTO NOT_THERE
$ !
$ VMI$CALLBACK MESSAGE I INSTALLED "Installed ''INSTALLED'"
$ !
$ ! A machine-wide high score table needs a file everybody can write. Create
$ ! it here rather than leaving the first player to make it with whatever
$ ! protection they happen to have, which would lock everyone else out.
$ ! Players who cannot write it fall back to SYS$LOGIN:TTFT.SCORES on their
$ ! own, so this failing is not fatal.
$ !
$ SET NOON
$ IF F$SEARCH("SYS$COMMON:[SYSEXE]TTFT.SCORES") .EQS. "" THEN -
      CREATE SYS$COMMON:[SYSEXE]TTFT.SCORES
$ SET FILE/PROTECTION=(S:RWED,O:RWED,G:RWED,W:RWED) -
      SYS$COMMON:[SYSEXE]TTFT.SCORES
$ ON ERROR THEN GOTO NOT_THERE
$ !
$ VMI$CALLBACK MESSAGE I HOWTORUN -
      "To play:  $ TTFT :== $SYS$SYSTEM:TTFT.EXE  then  $ TTFT"
$ !
$ VMI$CALLBACK MESSAGE I TWOPLAYER -
      "Across accounts, define TTFT$RENDEZVOUS to a shared file first."
$ !
$ EXIT VMI$_SUCCESS
$ !
$ TOO_OLD:
$ VMI$CALLBACK MESSAGE E OLDVMS "TTFT needs OpenVMS V6.2 or later."
$ EXIT VMI$_FAILURE
$ !
$ NO_SOURCE:
$ VMI$CALLBACK MESSAGE E NOSOURCE -
      "TTFT.EXE is not in the saveset. The kit is built wrong."
$ EXIT VMI$_FAILURE
$ !
$ NOT_THERE:
$ VMI$CALLBACK MESSAGE E NOTTHERE -
      "Copied TTFT.EXE but SYS$SYSTEM:TTFT.EXE cannot be found."
$ VMI$CALLBACK MESSAGE E NOTTHERE2 -
      "Check where SYS$SYSTEM points and copy it there by hand."
$ EXIT VMI$_FAILURE
$ !
$ !----------------------------------------------------------------------
$ IVP:
$ !----------------------------------------------------------------------
$ !
$ ! The install phase already checks this, deliberately: the IVP is optional
$ ! and the installer can decline to run it, so nothing that decides whether
$ ! the installation worked can live only here.
$ !
$ ! The game takes over the terminal and waits for a keystroke, so there is
$ ! nothing here that can sensibly run it. Confirm the image is reachable and
$ ! leave playing it to the installer.
$ !
$ IF F$SEARCH("SYS$SYSTEM:TTFT.EXE") .EQS. "" THEN GOTO IVP_FAILED
$ !
$ VMI$CALLBACK MESSAGE I IVPOK -
      "TTFT.EXE is in place and reachable as SYS$SYSTEM:TTFT.EXE."
$ VMI$CALLBACK MESSAGE I IVPPLAY -
      "Run it from a VT100 or VT220, or anything that emulates one."
$ !
$ EXIT VMI$_SUCCESS
$ !
$ IVP_FAILED:
$ VMI$CALLBACK MESSAGE E NOIMAGE -
      "SYS$SYSTEM:TTFT.EXE not found. The installation did not complete."
$ EXIT VMI$_FAILURE
