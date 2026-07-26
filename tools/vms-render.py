#!/usr/bin/env python3
#
# Copyright © 2026 N9TAX
# SPDX-License-Identifier: GPL-3.0-only

"""Render ttft's output the way a VMS terminal would, without a VAX.

The game is driven under a pty, its output captured, and the byte stream
replayed onto a screen that follows VMS rules rather than UNIX ones. The
difference that matters is LF: a UNIX tty with OPOST set quietly turns every LF
into CR LF, while VMS under IO$M_NOFORMAT does not, so a bare LF drops a row and
leaves the column where it was. Drawing code that leans on the UNIX behaviour
looks perfect on Linux and comes out as a diagonal smear on a VT220.

    ./tools/vms-render.py src            # print the screen as VMS would show it
    ./tools/vms-render.py src --check    # exit non-zero if a bare LF is emitted

The --check form is the one worth running after touching any drawing code.
"""

import os
import pty
import re
import select
import sys
import time

WIDTH, HEIGHT = 80, 24


class Screen(object):
    """Just enough VT to lay the game out: cursor positioning, relative
    movement, erase, and the CR/LF pair. Attributes and character sets are
    parsed and discarded, since neither moves the cursor."""

    def __init__(self, w=WIDTH, h=HEIGHT):
        self.w, self.h = w, h
        self.grid = [[' '] * w for _ in range(h)]
        self.x = self.y = 0

    def put(self, ch):
        if 0 <= self.y < self.h and 0 <= self.x < self.w:
            self.grid[self.y][self.x] = ch
        self.x += 1
        if self.x >= self.w:
            self.x = 0
            self.y += 1

    def feed(self, data):
        i = 0
        while i < len(data):
            b = data[i]
            if b == 0x1b:
                m = re.match(rb'\x1b\[([0-9;]*)([A-Za-z])', data[i:])
                if m:
                    parts = m.group(1).decode().split(';')
                    p = [int(x) if x else 0 for x in parts]
                    cmd = m.group(2).decode()
                    if cmd in 'fH':
                        self.y = p[0] - 1 if p[0] else 0
                        self.x = p[1] - 1 if len(p) > 1 and p[1] else 0
                    elif cmd == 'A':
                        self.y -= max(p[0], 1)
                    elif cmd == 'B':
                        self.y += max(p[0], 1)
                    elif cmd == 'C':
                        self.x += max(p[0], 1)
                    elif cmd == 'D':
                        self.x -= max(p[0], 1)
                    elif cmd == 'J':
                        self.grid = [[' '] * self.w for _ in range(self.h)]
                    i += m.end()
                    continue
                for pattern in (rb'\x1b[()][0-9A-B]', rb'\x1b\[\?[0-9]+[a-z]'):
                    m = re.match(pattern, data[i:])
                    if m:
                        i += m.end()
                        break
                else:
                    i += 1
                continue

            if b == 0x0d:
                self.x = 0
            elif b == 0x0a:
                # VMS: down a row, column untouched. This is the whole point.
                self.y += 1
            else:
                self.put(chr(b))
            i += 1

    def __str__(self):
        return '\n'.join(''.join(r).rstrip() for r in self.grid)


def capture(cwd, keys, seconds=7.0):
    pid, fd = pty.fork()
    if pid == 0:
        os.chdir(cwd)
        os.environ['TERM'] = 'vt220'
        os.execv('./ttft', ['./ttft'])

    out = b''
    deadline = time.time() + seconds
    for k in keys:
        time.sleep(0.45)
        try:
            os.write(fd, k)
        except OSError:
            break
    while time.time() < deadline:
        r, _, _ = select.select([fd], [], [], 0.3)
        if not r:
            break
        try:
            chunk = os.read(fd, 65536)
        except OSError:
            break
        if not chunk:
            break
        out += chunk

    try:
        os.kill(pid, 9)
    except OSError:
        pass
    os.waitpid(pid, 0)
    return out


def bare_line_feeds(data):
    return [i for i, b in enumerate(data)
            if b == 0x0a and (i == 0 or data[i - 1] != 0x0d)]


def main():
    cwd = sys.argv[1] if len(sys.argv) > 1 else 'src'
    check = '--check' in sys.argv

    # Title, then Enter through every option row and Start. Enter is sent more
    # times than there are rows so that adding one does not silently stop this
    # from reaching the playfield -- once the game is running Enter does
    # nothing, so the spares are harmless.
    data = capture(cwd, [b'x'] + [b'\r'] * 8)

    bare = bare_line_feeds(data)
    if check:
        if bare:
            sys.stderr.write(
                "FAIL: %d bare LF(s) with no preceding CR, at offsets %s.\n"
                "On VMS these drop a row without returning to column one and\n"
                "the display comes out skewed. Emit \\r\\n explicitly.\n"
                % (len(bare), bare[:8]))
            return 1
        print("ok: no bare LF; %d CR LF pairs" % data.count(b'\r\n'))
        return 0

    screen = Screen()
    screen.feed(data)
    print(screen)
    if bare:
        sys.stderr.write("\nwarning: %d bare LF(s) present\n" % len(bare))
    return 0


if __name__ == '__main__':
    sys.exit(main())
