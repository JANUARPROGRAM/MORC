#!/bin/sh
# Uji unit ketahanan verifier/VM (operan ekstrem). Pemakaian: tests/run_unit.sh <morc> ; variabel: CC, BUILD_DIR, MORC_CFLAGS, MORC_LDFLAGS
set -eu
MORC="${1:?path ke binary morc}"
cd "$(dirname "$0")/.."
case "$MORC" in /*) ;; *) MORC="$PWD/$MORC" ;; esac
BUILD_DIR="${BUILD_DIR:-build}"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
SEEDS=""
for n in t06-function t10-reactive t12-contract-fail t25-recursion t26-arrays-values t35-values-format t36-typed-params t55-gradual \
         t70-enum-basic t71-enum-recursive t72-enum-patterns t90-sql-basic t93-sql-transaction t99-sql-function-param t100-sql-script t60-import-basic t38-match t09-stop-skip; do
    "$MORC" build -c "tests/spec/$n.morc" -o "$T/$n.morcb" >/dev/null 2>&1 && SEEDS="$SEEDS $T/$n.morcb"
done
DB_OBJ="$BUILD_DIR/sqlite3.o"
${CC:-cc} ${MORC_CFLAGS:-} -std=c11 -g -O1 -Iinclude -Ithird_party/sqlite \
    tests/unit/verify_extremes.c src/diag/*.c src/lexer/*.c src/ast/*.c src/parser/*.c src/sema/*.c src/frontend/*.c src/runtime/*.c src/interp/*.c src/vm/*.c \
    "$DB_OBJ" ${MORC_LDFLAGS:-} -lm -o "$T/verify_extremes"
# shellcheck disable=SC2086
"$T/verify_extremes" $SEEDS
