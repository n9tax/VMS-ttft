#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Joe <joe@n9tax.com>
#
# Build the pdp11-aout cross toolchain the RT-11 build uses: binutils (as, ld)
# and gcc with libgcc, C only, no C library (rt11/ supplies what the game
# needs).  About ten minutes on a modern machine.
#
#   tools/build-toolchain.sh [WORKDIR]
#
# Installs to $PREFIX (default ~/opt/pdp11-aout) -- deliberately outside the
# Nextcloud tree, which would otherwise sync a couple of hundred megabytes of
# compiler.  The Makefile looks there unless PDP11= says otherwise.
#
# Versions are pinned: gcc's pdp11 back end is maintained but lightly used,
# and these two are known to build together.
set -euo pipefail

BINUTILS=binutils-2.42
GCC=gcc-13.2.0
PREFIX=${PREFIX:-$HOME/opt/pdp11-aout}
WORK=${1:-${TMPDIR:-/tmp}/pdp11-toolchain}

# A modern host compiler defaults to C23 and C++20, both newer than these
# releases: C23 breaks the C, and C++20 changes the type of u8"" literals,
# which libcody uses.  Pin the dialects -- in CC/CXX rather than the FLAGS,
# because libcody insists on exactly C++11 and appends -std=c++11 itself,
# which has to come after ours to win.
export CC="gcc -std=gnu17" CXX="g++ -std=gnu++14"
export CFLAGS="-O2" CXXFLAGS="-O2"
export PATH=$PREFIX/bin:$PATH

mkdir -p "$WORK"
cd "$WORK"
[ -f $BINUTILS.tar.xz ] || curl -fSLO https://ftp.gnu.org/gnu/binutils/$BINUTILS.tar.xz
[ -f $GCC.tar.xz ]      || curl -fSLO https://ftp.gnu.org/gnu/gcc/$GCC/$GCC.tar.xz
[ -d $BINUTILS ] || tar xf $BINUTILS.tar.xz
[ -d $GCC ]      || tar xf $GCC.tar.xz

mkdir -p b-binutils b-gcc

if [ ! -x "$PREFIX/bin/pdp11-aout-ld" ]; then
echo "== binutils"
cd b-binutils
../$BINUTILS/configure --target=pdp11-aout --prefix="$PREFIX" \
    --disable-nls --disable-werror --disable-gdb --disable-sim > configure.log 2>&1
make -j"$(nproc)" > make.log 2>&1
make install > install.log 2>&1
cd ..
fi

echo "== gcc"
rm -rf b-gcc && mkdir b-gcc && cd b-gcc
../$GCC/configure --target=pdp11-aout --prefix="$PREFIX" --enable-languages=c \
    --without-headers --with-newlib --disable-nls --disable-libssp \
    --disable-libquadmath --disable-threads --disable-shared --disable-libgomp \
    --disable-libatomic --disable-multilib --disable-werror > configure.log 2>&1
make -j"$(nproc)" all-gcc > make.log 2>&1
make install-gcc > install.log 2>&1

echo "== libgcc"
make -j"$(nproc)" all-target-libgcc > libgcc.log 2>&1
make install-target-libgcc >> install.log 2>&1

echo "Installed: $PREFIX/bin/pdp11-aout-gcc"
"$PREFIX/bin/pdp11-aout-gcc" --version | head -1
