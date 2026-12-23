/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * ttft.ld - lay the program out as RT-11 expects a background job.
 *
 * Text starts at 1000 (octal): below that is the vector area and the job's
 * communication words, which mksav.py fills in.  Text, data and bss follow
 * one another with no gaps, because a .SAV image is a straight copy of
 * memory and mksav.py relies on the a.out sizes adding up.
 */
OUTPUT_FORMAT("a.out-pdp11")
ENTRY(_start)
SECTIONS
{
    . = 0x200;
    .text : { *(.text) *(.rodata) *(.rodata.*) }
    .data : { *(.data) *(.data.*) }
    .bss  : {
        __bss_start = .;
        *(.bss) *(.bss.*) *(COMMON)
        . = ALIGN(2);
        __bss_end = .;
    }
}
