#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Joe <joe@n9tax.com>
"""
rt11fs.py - read and write files on an RT-11 disk image.

    rt11fs.py IMAGE ls
    rt11fs.py IMAGE get NAME.EXT [HOSTFILE]
    rt11fs.py IMAGE put HOSTFILE [NAME.EXT] [--text]
    rt11fs.py IMAGE rm NAME.EXT
    rt11fs.py IMAGE init [--blocks N]       # empty volume (RL02 size by default)

The disk is a flat array of 512-byte blocks, as SIMH and most RT-11 transfer
tools keep it.  The layout is the documented one:

    block 1        home block
    block 6..      directory, in 2-block segments
    after that     file data, contiguous, in directory order

Each directory segment starts with a 5-word header (segments available, next
segment, highest segment in use, extra bytes per entry, first data block of
this segment) followed by entries of 7 words plus the extra bytes:

    status, name (2 words RAD50), type (1 word RAD50), length, job/chan, date

Files are contiguous, and an empty area is itself a directory entry (status
E.MPTY).  Writing a file means finding an empty entry big enough, splitting it
into the new file plus the remainder, and inserting one entry -- which can
overflow a segment.  This tool handles that the simple way: it rewrites the
whole directory from a flat list, packing segments afresh.  It refuses only
when the directory as a whole is full.

Text files get CR LF line ends, which is what RT-11 utilities expect; use
--text on put to convert a host file.  Binaries (.SAV) are copied as is.
"""

import datetime
import struct
import sys

BLK = 512
DIR_START = 6

E_TENT = 0o000400
E_MPTY = 0o001000
E_PERM = 0o002000
E_EOS = 0o004000
E_READ = 0o040000
E_PROT = 0o100000

R50 = " ABCDEFGHIJKLMNOPQRSTUVWXYZ$.%0123456789"


def r50_enc(s):
    s = (s.upper() + "   ")[:3]
    v = 0
    for c in s:
        i = R50.find(c)
        if i < 0:
            raise ValueError("not a RAD50 character: %r" % c)
        v = v * 0o50 + i
    return v


def r50_dec(w):
    out = ""
    for div in (0o3100, 0o50, 1):
        out += R50[(w // div) % 0o50]
    return out


def split_name(name):
    name = name.upper()
    if "." in name:
        n, e = name.split(".", 1)
    else:
        n, e = name, ""
    if len(n) > 6 or len(e) > 3 or not n:
        raise ValueError("RT-11 names are 1-6 characters, type 0-3: %s" % name)
    return (r50_enc(n[:3]), r50_enc(n[3:6]), r50_enc(e))


def join_name(w):
    n = (r50_dec(w[0]) + r50_dec(w[1])).rstrip()
    e = r50_dec(w[2]).rstrip()
    return n + "." + e


def rt_date(d=None):
    """RT-11 date word: month<<10 | day<<5 | (year-1972) & 31.

    V5.5 and later use bits 14-15 as an "age" (extra multiples of 32 years),
    but V5.3 calls any date with them set -BAD-.  So they are left clear and
    the year wraps in 32s -- 2026 reads as 1994, which is what SIMH itself
    tells an old RT-11 the year is, so files written here and files written
    on the simulated machine agree."""
    d = d or datetime.date.today()
    y = d.year - 1972
    return d.month << 10 | d.day << 5 | (y & 31)


def date_str(w):
    if w == 0:
        return ""
    m = (w >> 10) & 15
    dd = (w >> 5) & 31
    y = 1972 + (w & 31) + ((w >> 14) & 3) * 32
    mon = "JanFebMarAprMayJunJulAugSepOctNovDec"
    if 1 <= m <= 12:
        return "%02d-%s-%d" % (dd, mon[(m - 1) * 3:(m - 1) * 3 + 3], y)
    return "?"


class Volume:
    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = bytearray(f.read())
        self.nblocks = len(self.data) // BLK
        self.read_dir()

    def word(self, blk, off):
        return struct.unpack_from("<H", self.data, blk * BLK + off)[0]

    def read_dir(self):
        base = DIR_START * BLK
        nseg, _, _, extra, _ = struct.unpack_from("<5H", self.data, base)
        if nseg < 1 or nseg > 31 or extra & 1:
            raise SystemExit("%s: no RT-11 directory here" % self.path)
        self.nseg = nseg
        self.extra = extra
        self.entries = []          # dicts, in disk order, empties included
        seg = 1
        seen = set()
        while seg and seg not in seen:
            seen.add(seg)
            off = base + (seg - 1) * 2 * BLK
            _, nxt, _, _, start = struct.unpack_from("<5H", self.data, off)
            p = off + 10
            blk = start
            while True:
                st = struct.unpack_from("<H", self.data, p)[0]
                if st & E_EOS:
                    break
                n1, n2, ty, ln, jc, dt = struct.unpack_from("<6H", self.data, p + 2)
                ex = bytes(self.data[p + 14:p + 14 + extra])
                self.entries.append(dict(status=st, name=(n1, n2, ty),
                                         length=ln, jobchan=jc, date=dt,
                                         extra=ex, start=blk))
                blk += ln
                p += 14 + extra
            seg = nxt
        self.data_start = DIR_START + self.nseg * 2

    def write_dir(self):
        esize = 14 + self.extra
        per_seg = (2 * BLK - 10 - 2) // esize   # leave room for end mark
        # RT-11 keeps a few slots free in each segment so a later insert does
        # not immediately spill; PIP/DUP pack to about 2/3.  Matching that
        # keeps the volume pleasant for the real utilities afterwards.
        per_seg = max(1, per_seg - 3)
        chunks = [self.entries[i:i + per_seg]
                  for i in range(0, len(self.entries), per_seg)] or [[]]
        if len(chunks) > self.nseg:
            raise SystemExit("directory full (%d segments)" % self.nseg)
        base = DIR_START * BLK
        self.data[base:base + self.nseg * 2 * BLK] = bytes(self.nseg * 2 * BLK)
        blk = self.data_start
        for i, chunk in enumerate(chunks):
            off = base + i * 2 * BLK
            nxt = i + 2 if i + 1 < len(chunks) else 0
            struct.pack_into("<5H", self.data, off, self.nseg, nxt,
                             len(chunks), self.extra, blk)
            p = off + 10
            for e in chunk:
                struct.pack_into("<7H", self.data, p, e["status"], *e["name"],
                                 e["length"], e["jobchan"], e["date"])
                self.data[p + 14:p + 14 + self.extra] = \
                    (e["extra"] + bytes(self.extra))[:self.extra]
                e["start"] = blk
                blk += e["length"]
                p += esize
            struct.pack_into("<H", self.data, p, E_EOS)

    def save(self):
        self.write_dir()
        with open(self.path, "wb") as f:
            f.write(self.data)

    def find(self, name):
        key = split_name(name)
        for e in self.entries:
            if e["status"] & E_PERM and e["name"] == key:
                return e
        return None

    def ls(self):
        used = free = nfiles = 0
        for e in self.entries:
            if e["status"] & E_PERM:
                nfiles += 1
                used += e["length"]
                print("%-10s %6d  %s%s" % (join_name(e["name"]), e["length"],
                                           date_str(e["date"]),
                                           "  P" if e["status"] & E_PROT else ""))
            elif e["status"] & E_MPTY:
                free += e["length"]
        print(" %d files, %d blocks\n %d free blocks" % (nfiles, used, free))

    def get(self, name):
        e = self.find(name)
        if e is None:
            raise SystemExit("%s: not found" % name)
        a = e["start"] * BLK
        return bytes(self.data[a:a + e["length"] * BLK])

    def rm(self, name):
        e = self.find(name)
        if e is None:
            return False
        if e["status"] & E_PROT:
            raise SystemExit("%s is protected" % name)
        e["status"] = E_MPTY
        e["name"] = (0, 0, 0)
        self.coalesce()
        return True

    def coalesce(self):
        out = []
        for e in self.entries:
            if out and e["status"] & E_MPTY and out[-1]["status"] & E_MPTY:
                out[-1]["length"] += e["length"]
            else:
                out.append(e)
        self.entries = out

    def put(self, name, payload):
        nblk = max(1, (len(payload) + BLK - 1) // BLK)
        payload = payload + bytes(nblk * BLK - len(payload))
        self.rm(name)
        # Best fit, so a small file does not carve up the big free area.
        best = None
        for i, e in enumerate(self.entries):
            if e["status"] & E_MPTY and e["length"] >= nblk:
                if best is None or e["length"] < self.entries[best]["length"]:
                    best = i
        if best is None:
            raise SystemExit("no free area of %d blocks; squeeze the volume" % nblk)
        hole = self.entries[best]
        new = dict(status=E_PERM, name=split_name(name), length=nblk,
                   jobchan=0, date=rt_date(), extra=b"", start=0)
        rest = hole["length"] - nblk
        self.entries[best:best + 1] = [new] + (
            [dict(hole, length=rest)] if rest else [])
        self.write_dir()
        a = new["start"] * BLK
        self.data[a:a + nblk * BLK] = payload


def init(path, blocks, nseg=4):
    data = bytearray(blocks * BLK)
    # Home block: just enough for DIR and DUP to accept the volume.
    home = 1 * BLK
    struct.pack_into("<H", data, home + 0o722, 1)          # pack cluster size
    struct.pack_into("<H", data, home + 0o724, DIR_START)  # first dir block
    data[home + 0o726:home + 0o730] = struct.pack("<H", r50_enc("V3A"))
    data[home + 0o730:home + 0o744] = b"RT11A       "
    data[home + 0o744:home + 0o760] = b"            "
    data[home + 0o760:home + 0o774] = b"DECRT11A    "
    s = sum(struct.unpack_from("<255H", data, home)) & 0xffff
    struct.pack_into("<H", data, home + 0o776, s)
    with open(path, "wb") as f:
        f.write(data)
    base = DIR_START * BLK
    first = DIR_START + nseg * 2
    struct.pack_into("<5H", data, base, nseg, 0, 1, 0, first)
    struct.pack_into("<7H", data, base + 10, E_MPTY, 0, 0, 0,
                     blocks - first, 0, 0)
    struct.pack_into("<H", data, base + 24, E_EOS)
    with open(path, "wb") as f:
        f.write(data)


def to_rt_text(b):
    b = b.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    return b


def main(argv):
    if len(argv) < 3:
        print(__doc__.strip())
        return 2
    img, cmd, args = argv[1], argv[2], argv[3:]
    if cmd == "init":
        # An RL02 is 20480 blocks; RT-11 keeps the last track (20 sectors of
        # 256 bytes, so 10 blocks) for the bad block table.  SIMH's images are
        # the 20460 RT-11 can see.
        blocks = 20460
        if "--blocks" in args:
            blocks = int(args[args.index("--blocks") + 1])
        init(img, blocks)
        return 0
    v = Volume(img)
    if cmd == "ls":
        v.ls()
    elif cmd == "get":
        data = v.get(args[0])
        out = args[1] if len(args) > 1 else args[0].lower()
        with open(out, "wb") as f:
            f.write(data)
    elif cmd == "put":
        text = "--text" in args
        args = [a for a in args if a != "--text"]
        with open(args[0], "rb") as f:
            data = f.read()
        if text:
            data = to_rt_text(data)
        name = args[1] if len(args) > 1 else args[0].rsplit("/", 1)[-1]
        v.put(name, data)
        v.save()
    elif cmd == "rm":
        if not v.rm(args[0]):
            raise SystemExit("%s: not found" % args[0])
        v.save()
    else:
        print(__doc__.strip())
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
