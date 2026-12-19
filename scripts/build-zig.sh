#!/bin/sh
# Cross-compile MORC (statis) dengan zig: satu mesin Linux dapat menghasilkan binary Linux/Windows.
# Pemakaian: scripts/build-zig.sh <target-zig> <berkas-keluaran>
#   mis.  scripts/build-zig.sh x86_64-linux-musl  dist/morc-linux-x86_64
#         scripts/build-zig.sh aarch64-linux-musl dist/morc-linux-aarch64
#         scripts/build-zig.sh x86_64-windows-gnu dist/morc-windows-x86_64.exe
# Butuh: python3 -m pip install ziglang
set -eu
TARGET="${1:?target zig, mis. x86_64-linux-musl}"
OUT="${2:?berkas keluaran}"
cd "$(dirname "$0")/.."
ZIG="${ZIG:-python3 -m ziglang}"
W="build/zig-$TARGET"
mkdir -p "$W" "$(dirname "$OUT")"
$ZIG cc -target "$TARGET" -O2 -c third_party/sqlite/sqlite3.c -o "$W/sqlite3.o" \
    -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_SHARED_CACHE \
    -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_DQS=0 -DSQLITE_OMIT_DEPRECATED -DSQLITE_TEMP_STORE=2 \
    -DSQLITE_OMIT_PROGRESS_CALLBACK
LIBM="-lm"
case "$TARGET" in *windows*) LIBM="" ;; esac
$ZIG cc -target "$TARGET" -static -O2 -s -std=c11 -Iinclude -Ithird_party/sqlite \
    src/main.c src/diag/*.c src/lexer/*.c src/ast/*.c src/parser/*.c src/sema/*.c \
    src/frontend/*.c src/runtime/*.c src/interp/*.c src/vm/*.c "$W/sqlite3.o" $LIBM -o "$OUT"
echo "OK: $OUT"
