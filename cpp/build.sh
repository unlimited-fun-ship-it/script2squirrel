#!/usr/bin/env bash
# Build the dependency-free script2squirrel binaries (Linux native + Windows cross).
# Requirements: g++ with C++17; optional: x86_64-w64-mingw32-g++ for the .exe.
set -eu
cd "$(dirname "$0")"
CXX="${CXX:-g++}"
CC_WIN="${CC_WIN:-x86_64-w64-mingw32-g++}"
SRC=script2squirrel.cpp

echo "building linux binary with $CXX"
"$CXX" -O2 -std=c++17 -static -static-libgcc -static-libstdc++ "$SRC" -o script2squirrel-linux-x86_64

if command -v "$CC_WIN" >/dev/null 2>&1; then
    echo "building windows binary with $CC_WIN"
    "$CC_WIN" -O2 -std=c++17 -static -static-libgcc -static-libstdc++ "$SRC" -o script2squirrel-windows-x86_64.exe
else
    echo "note: $CC_WIN not found, skipping windows binary"
fi
