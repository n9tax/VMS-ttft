$ ! Copyright © 2026 N9TAX
$ ! SPDX-License-Identifier: GPL-3.0-only
$ !
$ ! Build TTFT and wrap it up as a VMSINSTAL kit.
$ !
$ ! Run it from the [.VMS] directory:
$ !
$ !     $ @MAKEKIT
$ !     $ @MAKEKIT NOBUILD      ! use the TTFT.EXE that is already here
$ !
$ ! The result is TTFT010.A, a BACKUP saveset holding the image, the
$ ! installation procedure, and the release notes. Install it with:
$ !
$ !     $ @SYS$UPDATE:VMSINSTAL TTFT010 device:[directory]
$ !
$ ! The name is what VMSINSTAL expects: facility, then three digits of
$ ! version, then the saveset letter. TTFT010 is TTFT V1.0. Renaming the
$ ! file alone will not work -- the release notes inside are named to match,
$ ! so change KITNAME below and rename the .RELEASE_NOTES file with it.
$ !
$ ON ERROR THEN GOTO FAILED
$ ON SEVERE_ERROR THEN GOTO FAILED
$ !
$ KITNAME = "TTFT010"
$ WORK    = "[.KITWORK]"
$ !
$ IF P1 .EQS. "NOBUILD" THEN GOTO STAGE
$ !
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "Building the image first..."
$ WRITE SYS$OUTPUT ""
$ @BUILD
$ !
$ STAGE:
$ !
$ IF F$SEARCH("TTFT.EXE") .EQS. "" THEN GOTO NO_IMAGE
$ !
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "Assembling ''KITNAME'.A ..."
$ !
$ ! A staging directory holding exactly what belongs in the saveset and
$ ! nothing else. BACKUP takes everything it is pointed at, so building the
$ ! saveset straight out of [.VMS] would sweep up the object files too.
$ !
$ IF F$SEARCH("KITWORK.DIR;1") .EQS. "" THEN CREATE/DIRECTORY 'WORK'
$ !
$ SET NOON
$ IF F$SEARCH("''WORK'*.*;*") .NES. "" THEN DELETE 'WORK'*.*;*
$ ON ERROR THEN GOTO FAILED
$ ON SEVERE_ERROR THEN GOTO FAILED
$ !
$ COPY TTFT.EXE                    'WORK'TTFT.EXE
$ COPY KITINSTAL.COM               'WORK'KITINSTAL.COM
$ COPY 'KITNAME'.RELEASE_NOTES     'WORK''KITNAME'.RELEASE_NOTES
$ !
$ SET NOON
$ IF F$SEARCH("''KITNAME'.A;*") .NES. "" THEN DELETE 'KITNAME'.A;*
$ ON ERROR THEN GOTO FAILED
$ ON SEVERE_ERROR THEN GOTO FAILED
$ !
$ ! /INTERCHANGE is what makes this a kit rather than a backup: it leaves
$ ! behind the file identifiers, ACLs, and directory structure that would
$ ! otherwise tie the saveset to the disk it was built on.
$ !
$ BACKUP/INTERCHANGE 'WORK'*.*;* 'KITNAME'.A/SAVE_SET
$ !
$ SET NOON
$ DELETE 'WORK'*.*;*
$ ON ERROR THEN GOTO FAILED
$ !
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "Built ''KITNAME'.A"
$ WRITE SYS$OUTPUT ""
$ DIRECTORY/SIZE=ALL/DATE 'KITNAME'.A
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "To install it:"
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT -
      "    $ @SYS$UPDATE:VMSINSTAL ''KITNAME' ''F$ENVIRONMENT(""DEFAULT"")'"
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "Add OPTIONS N to that line to read the release notes."
$ WRITE SYS$OUTPUT ""
$ EXIT
$ !
$ NO_IMAGE:
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "There is no TTFT.EXE here to package. Run @BUILD first,"
$ WRITE SYS$OUTPUT "or @MAKEKIT without NOBUILD."
$ EXIT %X10000000
$ !
$ FAILED:
$ SAVED_STATUS = $STATUS
$ SET NOON
$ WRITE SYS$OUTPUT ""
$ WRITE SYS$OUTPUT "Kit build FAILED."
$ EXIT SAVED_STATUS
