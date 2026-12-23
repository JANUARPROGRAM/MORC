#!/bin/sh
# Fuzzing bytecode dengan libFuzzer (butuh clang dengan runtime libFuzzer). Pemakaian: tests/run_fuzz.sh <morc> [detik-per-target]
set -eu
MORC="${1:?path ke binary morc}"; SECS="${2:-30}"
cd "$(dirname "$0")/.."
case "$MORC" in /*) ;; *) MORC="$PWD/$MORC" ;; esac
BUILD_DIR="${BUILD_DIR:-build}"
CLANG="${CLANG:-clang}"
T="${FUZZ_DIR:-$(mktemp -d)}"; mkdir -p "$T/corpus"
for n in t06-function t10-reactive t25-recursion t26-arrays-values t35-values-format t70-enum-basic t72-enum-patterns t90-sql-basic t93-sql-transaction t38-match; do
    "$MORC" build -c "tests/spec/$n.morc" -o "$T/corpus/$n.morcb" >/dev/null 2>&1 || true
done
SRC="src/diag/*.c src/lexer/*.c src/ast/*.c src/parser/*.c src/sema/*.c src/frontend/*.c src/runtime/*.c src/interp/*.c src/vm/*.c"
for target in load exec; do
    DEF=""; [ "$target" = exec ] && DEF="-DFUZZ_EXEC"
    $CLANG -g -O1 -std=gnu11 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined $DEF -Iinclude -Ithird_party/sqlite \
        tests/fuzz/fuzz_bytecode.c $SRC "$BUILD_DIR/sqlite3.o" -lm -o "$T/fuzz_$target" || { echo "libFuzzer indisponibel di clang ini"; exit 77; }
    mkdir -p "$T/crash_$target"
    echo "== fuzz $target ($SECS detik) =="
    "$T/fuzz_$target" -max_total_time="$SECS" -artifact_prefix="$T/crash_$target/" "$T/corpus" 2>&1 | tail -3
    if ls "$T/crash_$target"/* >/dev/null 2>&1; then echo "CRASH ditemukan: $T/crash_$target"; exit 1; fi
done
echo "fuzzing selesai tanpa crash"
