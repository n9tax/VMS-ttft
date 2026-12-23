#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Joe <joe@n9tax.com>
"""
vt-replay.py - replay a captured console byte stream onto a VT100 screen and
print what the terminal would be showing.

    vt-replay.py LOG [--after TEXT] [--frames]

LOG is raw console output, as SIMH writes it to stdout when a session is
scripted with EXPECT/SEND (see tools/simtest.sh).  --after skips everything
up to the last occurrence of TEXT, e.g. "RUN TTFT", so the monitor's own
chatter does not count.  --frames prints the screen every time the game
clears it, not just at the end.

Only what ttft sends is understood: cursor positioning and movement, erase,
SGR (reverse video is all that shows), the G0/G1 character set selection,
SO/SI, CR, LF, BS.  Reverse-video cells print as '#' when blank; the DEC
special graphics set prints as + - | so the boxes are recognisable.  An
escape sequence this does not know is reported, because an unknown sequence
on the real VT is a corrupted screen.
"""

import re
import sys

W, H = 80, 24
GRAPHICS = {"q": "-", "x": "|", "l": "+", "k": "+", "m": "+", "j": "+",
            "w": "+", "v": "+", "t": "+", "u": "+", "n": "+", "a": "#",
            "`": "*", "~": "."}


class VT:
    def __init__(self):
        self.grid = [[" "] * W for _ in range(H)]
        self.x = self.y = 0
        self.rev = False
        self.g = ["B", "B"]
        self.shift = 0
        self.unknown = set()
        self.frames = []

    def put(self, ch):
        if self.x >= W:
            self.x = W - 1
        if self.g[self.shift] == "0":
            ch = GRAPHICS.get(ch, ch)
        if self.rev and ch == " ":
            ch = "#"
        self.grid[self.y][self.x] = ch
        self.x += 1

    def snapshot(self):
        return "\n".join("".join(r).rstrip() for r in self.grid)

    def csi(self, params, final):
        p = [int(v) if v.isdigit() else 0 for v in params.lstrip("?").split(";")] \
            if params else []
        n = (p[0] if p and p[0] else 1)
        if final in "Hf":
            row = p[0] if len(p) > 0 and p[0] else 1
            col = p[1] if len(p) > 1 and p[1] else 1
            self.y, self.x = min(row, H) - 1, min(col, W) - 1
        elif final == "A":
            self.y = max(0, self.y - n)
        elif final == "B":
            self.y = min(H - 1, self.y + n)
        elif final == "C":
            self.x = min(W - 1, self.x + n)
        elif final == "D":
            self.x = max(0, self.x - n)
        elif final == "J":
            mode = p[0] if p else 0
            if mode == 2:
                if any("".join(r).strip() for r in self.grid):
                    self.frames.append(self.snapshot())
                self.grid = [[" "] * W for _ in range(H)]
            elif mode == 0:
                for x in range(self.x, W):
                    self.grid[self.y][x] = " "
                for y in range(self.y + 1, H):
                    self.grid[y] = [" "] * W
        elif final == "K":
            for x in range(self.x, W):
                self.grid[self.y][x] = " "
        elif final == "m":
            for v in (p or [0]):
                if v == 0:
                    self.rev = False
                elif v == 7:
                    self.rev = True
        elif final in "hlcrq":
            pass                                  # modes, DA, margins, LEDs
        else:
            self.unknown.add("CSI %s%s" % (params, final))

    def feed(self, data):
        i = 0
        n = len(data)
        while i < n:
            c = data[i]
            if c == "\033":
                m = re.match(r"\033\[([0-9;?]*)([@-~])", data[i:])
                if m:
                    self.csi(m.group(1), m.group(2))
                    i += m.end()
                    continue
                m = re.match(r"\033([()])([0-9A-Za-z<])", data[i:])
                if m:
                    self.g[0 if m.group(1) == "(" else 1] = m.group(2)
                    i += m.end()
                    continue
                m = re.match(r"\033[<=>78DEMZc\\]", data[i:])
                if m:
                    i += m.end()
                    continue
                if i + 1 < n and data[i + 1] in "ABCDHJKIYFG":   # VT52
                    i += 2
                    continue
                self.unknown.add(repr(data[i:i + 4]))
                i += 1
            elif c == "\r":
                self.x = 0
                i += 1
            elif c == "\n":
                self.y = min(H - 1, self.y + 1)
                i += 1
            elif c == "\b":
                self.x = max(0, self.x - 1)
                i += 1
            elif c == "\016":
                self.shift = 1
                i += 1
            elif c == "\017":
                self.shift = 0
                i += 1
            elif c < " " or c == "\177":
                i += 1
            else:
                self.put(c)
                i += 1


def main(argv):
    args = argv[1:]
    if not args:
        print(__doc__.strip())
        return 2
    after = None
    frames = "--frames" in args
    if "--after" in args:
        after = args[args.index("--after") + 1]
    with open(args[0], "rb") as f:
        data = bytes(b & 0x7f for b in f.read()).decode("latin-1")
    if after:
        k = data.rfind(after)
        if k >= 0:
            data = data[k + len(after):]
    vt = VT()
    vt.feed(data)
    bar = "=" * W
    if frames:
        for fr in vt.frames:
            print(bar)
            print(fr)
    print(bar)
    print(vt.snapshot())
    print(bar)
    if vt.unknown:
        print("unrecognised:", ", ".join(sorted(vt.unknown)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
