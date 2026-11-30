#!/bin/sh
# Builds and runs extended_view_test against the gbarecomp engine headers.
#
# The engine is an external checkout (the `gbarecomp` submodule), never copied
# into this repository. Point GBARECOMP_ROOT at it, or keep it at ./gbarecomp
# as the CMake build expects. If it is missing this script says how to get it
# and exits non-zero rather than pretending the test passed.
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
engine=${GBARECOMP_ROOT:-$root/gbarecomp}
cxx=${CXX:-g++}
out="$root/build/extended-view-test"

if [ ! -f "$engine/src/gba/gba_ppu.h" ]; then
    echo "gba_ppu.h not found under $engine/src/gba" >&2
    echo "The engine is an external checkout; clone it outside the repo:" >&2
    echo "  git clone --depth 1 https://github.com/mstan/gbarecomp.git \"$root/gbarecomp\"" >&2
    echo "or set GBARECOMP_ROOT to an existing checkout." >&2
    exit 2
fi

mkdir -p "$out"
"$cxx" -std=c++20 -Isrc -I"$engine/src/gba" -I"$engine/src" \
    tests/extended_view_test.cpp \
    src/emerald_extended_view.cpp \
    src/emerald_object_view.cpp \
    src/emerald_ui_view.cpp \
    -o "$out/extended_view_test"
"$out/extended_view_test"
