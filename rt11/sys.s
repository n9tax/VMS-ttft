/ SPDX-License-Identifier: GPL-3.0-or-later
/ Copyright (C) 2026 Joe <joe@n9tax.com>
/
/ sys.s - the RT-11 programmed requests the game uses, callable from C.
/
/ Calling convention (gcc, pdp11): arguments are pushed right to left, so the
/ first is at 2(sp) on entry; the result comes back in R0; R0 and R1 are the
/ caller's to lose, R2-R5 must be preserved.  Nothing here touches R2-R5.
/
/ The request codes were checked against SYSMAC.SML from the V5.3 kit, not
/ recalled: .GVAL is 28., .GTIM 17., .SCCA 29. through EMT 375; .CLOSE is
/ code 6 and .PURGE code 3 through EMT 374.  See rt11.h for the C side.
/
/ Where a request can fail it reports it with the C bit and an error code in
/ the byte at location 52 (ERRBYT).  The generic wrappers turn that into a
/ negative return, -1 - code, so that zero and positive results (a block count
/ from .LOOKUP, a word count from .READW) stay distinguishable.

	.text

/ int rt_ttinr(void) -- .TTINR, the next typed character or -1.
/ Non-blocking only because rt11.h's caller sets TCBIT$ in the JSW; without it
/ the FB monitor would suspend the job until something is typed.

	.globl	_rt_ttinr
_rt_ttinr:
	emt	0340
	bcs	1f
	bic	$0177400, r0
	rts	pc
1:
	mov	$-1, r0
	rts	pc

/ void rt_ttyout(int c) -- .TTYOUT, retried while the output ring is full.

	.globl	_rt_ttyout
_rt_ttyout:
1:
	movb	2(sp), r0
	emt	0341
	bcs	1b
	rts	pc

/ void rt_print(const char *s) -- .PRINT.  The string must end in a 0200 byte
/ (no CR LF appended) or a NUL (CR LF appended).  The monitor waits for ring
/ space itself, so one EMT moves the whole string.

	.globl	_rt_print
_rt_print:
	mov	2(sp), r0
	emt	0351
	rts	pc

/ void rt_rctrlo(void) -- .RCTRLO, so a stray ^O typed earlier does not
/ leave the game drawing to nothing.

	.globl	_rt_rctrlo
_rt_rctrlo:
	emt	0355
	rts	pc

/ unsigned rt_gval(unsigned offset) -- .GVAL: a word from the monitor's
/ fixed offset area.  The two-word argument block is built on the stack.

	.globl	_rt_gval
_rt_gval:
	mov	2(sp), -(sp)
	mov	$016000, -(sp)
	mov	sp, r0
	emt	0375
	cmp	(sp)+, (sp)+
	rts	pc

/ void rt_gtim(unsigned *t) -- .GTIM: ticks since midnight, high word in
/ t[0] and low word in t[1], as the monitor stores them.

	.globl	_rt_gtim
_rt_gtim:
	mov	2(sp), -(sp)
	mov	$010400, -(sp)
	mov	sp, r0
	emt	0375
	cmp	(sp)+, (sp)+
	rts	pc

/ void rt_scca(volatile unsigned *flag) -- .SCCA.  With an address, ^C stops
/ aborting the job and is delivered as an ordinary character instead; bit 15
/ of *flag is set on a double ^C.  With 0, the default comes back.  The
/ monitor also cancels this itself on .EXIT.

	.globl	_rt_scca
_rt_scca:
	mov	2(sp), -(sp)
	mov	$016400, -(sp)
	mov	sp, r0
	emt	0375
	cmp	(sp)+, (sp)+
	rts	pc

/ int rt_emt375(unsigned *area) -- any EMT 375 request whose argument block
/ the caller has filled in.  Returns R0, or -1 - ERRBYT on failure.

	.globl	_rt_emt375
_rt_emt375:
	mov	2(sp), r0
	emt	0375
	bcs	rterr
	rts	pc

/ int rt_emt374(unsigned code_chan) -- EMT 374 requests (.CLOSE, .PURGE),
/ which take code * 256 + channel in R0 and no argument block.

	.globl	_rt_emt374
_rt_emt374:
	mov	2(sp), r0
	emt	0374
	bcs	rterr
	clr	r0
	rts	pc

rterr:
	movb	*$052, r0
	bic	$0177400, r0
	com	r0
	rts	pc
