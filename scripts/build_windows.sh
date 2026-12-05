#!/bin/sh
# ==========================================================================
# PriorityLink - build_windows.sh
# Cross-compile the Windows build from Linux (or run the same commands with
# any MinGW-w64 gcc on Windows itself, replacing "zig cc -target ..." by
# "gcc").
#
# Produces build-win/prioritylink.exe and build-win/test_security.exe.
# These are real Windows binaries (x86_64-windows-gnu, MinGW runtime).
#
# On a real Windows machine, the recommended route is CMake instead:
#   cmake -S . -B build -G "MinGW Makefiles"     (MinGW-w64)
#   cmake --build build && ctest --test-dir build
# or open the folder in Visual Studio 2022 (cmake -S . -B build).
# ==========================================================================
set -e
cd "$(dirname "$0")/.."

ZIG=${ZIG:-zig}          # or /path/to/zig
OUT=build-win
CFLAGS="-target x86_64-windows-gnu -std=c99 -Wall -Wextra -O2 -D_CRT_SECURE_NO_WARNINGS"
KERNEL=freertos-kernel
PORT=$KERNEL/portable/MSVC-MingW

mkdir -p $OUT

$ZIG cc $CFLAGS \
    -Iinclude -Isrc -I$KERNEL/include -I$PORT \
    src/main.c src/queues.c src/security.c src/senders.c src/receiver.c \
    src/retry.c src/logger.c src/msg.c src/hooks.c \
    $KERNEL/tasks.c $KERNEL/queue.c $KERNEL/list.c \
    $KERNEL/portable/MemMang/heap_4.c $PORT/port.c \
    -lwinmm -lws2_32 -o $OUT/prioritylink.exe

$ZIG cc $CFLAGS \
    -Iinclude -Isrc \
    test/test_security.c src/security.c src/msg.c \
    -o $OUT/test_security.exe

echo "Windows binaries written to $OUT/"
