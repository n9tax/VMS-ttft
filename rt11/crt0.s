/ SPDX-License-Identifier: GPL-3.0-or-later
/ Copyright (C) 2026 Joe <joe@n9tax.com>
/
/ crt0.s - entry point for a C program running as an RT-11 .SAV image.
/
/ The monitor loads the image, sets SP from location 42 of block 0 and jumps
/ to the address in location 40.  mksav.py puts this routine's address there.
/
/ The stack RT-11 hands over is the default one, growing down from 1000 into
/ the vector area -- about 160 words before it meets the device vectors, which
/ is fine for MACRO-11 programs and nowhere near enough for C.  The first thing
/ done here is to move to a stack of our own at the bottom of BSS.
/
/ The BSS is part of the image file (mksav.py writes zeros out to the high
/ limit) so clearing it again is belt and braces, but it is what a C program is
/ promised and it costs a few milliseconds once.
/
/ main()'s return value is ignored.  RT-11 has no exit status to put it in;
/ the DCL-ish $STATUS of later monitors is set through the user error byte,
/ which nothing here needs.

	.text
	.globl	___main
	.globl	_start
	.globl	_main
	.globl	_rt_exit

_start:
	mov	$stktop, sp
	mov	$__bss_start, r0
1:
	cmp	r0, $__bss_end
	bhis	2f
	clr	(r0)+
	br	1b
2:
	jsr	pc, _main

/ .EXIT.  R0 is cleared because the monitor looks at it on the way out (a
/ nonzero R0 asks for a command line to be passed on); zero is the plain exit.

_rt_exit:
	clr	r0
	emt	0350

/ __main() is called by gcc at the top of main() on targets with no .init
/ section, to run C++ constructors.  libgcc's version registers an atexit
/ handler, and there is no atexit here -- nor anything for it to do in a C
/ program, so this empty one is linked instead.

___main:
	rts	pc

	.bss
	.even
stack:
	.space	4096
stktop:
