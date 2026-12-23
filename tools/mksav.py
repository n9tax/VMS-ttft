#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Joe <joe@n9tax.com>
"""
mksav.py - turn a pdp11-aout executable into an RT-11 .SAV image.

    mksav.py [--base 01000] IN.out OUT.SAV

A .SAV file is a memory image: block N of the file is memory 512*N up to
512*N+511.  Block 0 holds the job's low memory, of which the monitor takes the
communication words (RT-11 Software Support Manual, "Save image format"):

    040   start address
    042   initial stack pointer
    044   job status word
    046   USR swap address (0: the default)
    050   high limit -- highest address the program uses
    0360  bitmap, one bit per block of memory occupied, MSB of 0360 = block 0

Checked against DEC-linked images on the V5.3 kit: SPEED.SAV is four blocks
with a high limit of 3670 and a bitmap of 360 000 ..., which is the layout
produced here.

The executable must be linked as OMAGIC (ld -N) at the base address, so text,
data and bss sit back to back from there; the a.out header says how long each
is.  The bss is written out as zeros so the image reaches the high limit.
"""

import struct
import sys

BLK = 512


def main(argv):
    base = 0o1000
    args = argv[1:]
    if args and args[0] == "--base":
        base = int(args[1], 0)
        args = args[2:]
    if len(args) != 2:
        print(__doc__.strip())
        return 2
    src, dst = args

    with open(src, "rb") as f:
        aout = f.read()
    magic, tsize, dsize, bsize, _syms, entry, _unused, _flag = \
        struct.unpack_from("<8H", aout, 0)
    if magic != 0o407:
        raise SystemExit("%s: magic %o, want 0407 (link with -N)" % (src, magic))

    payload = aout[16:16 + tsize + dsize]
    if len(payload) != tsize + dsize:
        raise SystemExit("%s: truncated" % src)

    top = base + tsize + dsize + bsize          # first address past the program
    if top > 0o160000:
        raise SystemExit("program ends at %o, into the I/O page" % top)
    high = (top - 1) & ~1                       # address of the last word

    nblocks = (top + BLK - 1) // BLK
    image = bytearray(nblocks * BLK)
    image[base:base + len(payload)] = payload

    struct.pack_into("<H", image, 0o40, entry)
    struct.pack_into("<H", image, 0o42, base)    # crt0 moves to its own stack
    struct.pack_into("<H", image, 0o44, 0)
    struct.pack_into("<H", image, 0o46, 0)
    struct.pack_into("<H", image, 0o50, high)

    for b in range(nblocks):
        image[0o360 + b // 8] |= 0x80 >> (b % 8)

    with open(dst, "wb") as f:
        f.write(image)

    print("%s: %d blocks, text %o data %o bss %o, start %o, high %o"
          % (dst, nblocks, tsize, dsize, bsize, entry, high))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
