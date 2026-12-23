/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * rt11.h - RT-11 programmed requests and monitor locations, for C.
 *
 * The requests themselves are in sys.s.  Only the platform files
 * (term_rt11.c, stdio.c) include this, the same rule that keeps system
 * headers out of main.c on the other targets.
 *
 * Bit values are from EDTGBL.MAC on the V5.3 kit.
 */
#ifndef RT11_H
#define RT11_H

/* Job status word, location 44. */
#define RT_JSW          (*(volatile unsigned *) 044)
#define JSW_TCBIT       0000100   /* .TTINR/.TTYOUT return C instead of waiting */
#define JSW_TTSPC       0010000   /* special mode: no echo, no line editing */
#define JSW_TTLC        0040000   /* pass lower case through unconverted */

/* User error byte, location 52. */
#define RT_ERRBYT       (*(volatile unsigned char *) 052)

/* Monitor fixed offsets, for rt_gval(). */
#define RMON_CONFIG     0300      /* CONFIG: CLK50$ says a 50 Hz line clock */
#define RMON_TCFIG      0424      /* $TCFIG: address of the terminal config word */
#define CONFIG_CLK50    0000040
#define TCFIG_CRLF      0000002   /* SET TT CRLF: wrap at the width */

/* EMT 375 request codes, high byte of the first word of the argument block. */
#define RT_LOOKUP       1
#define RT_ENTER        2
#define RT_READ         8
#define RT_WRITE        9

/* EMT 374 request codes. */
#define RT_PURGE        3
#define RT_CLOSE        6

int      rt_ttinr(void);
void     rt_ttyout(int c);
void     rt_print(const char *s);
void     rt_rctrlo(void);
unsigned rt_gval(unsigned offset);
void     rt_gtim(unsigned *t);
void     rt_scca(volatile unsigned *flag);
int      rt_emt375(unsigned *area);
int      rt_emt374(unsigned code_chan);
void     rt_exit(void);

/* "DEV:NAME.EXT" into the 4-word RAD50 block .LOOKUP and .ENTER want.
 * Returns 0 on success, -1 if the name has a character RAD50 cannot hold. */
int rt_parse_name(const char *path, unsigned dblk[4]);

#endif
