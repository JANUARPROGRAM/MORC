#!/bin/sh
# Build tanpa CMake. Butuh compiler C11 (gcc/clang; di Termux: pkg install clang).
# Pemakaian: ./build.sh            -> hasil: build/morc
#            ./build.sh test       -> build lalu jalankan spec tests
#            MORC_NO_SQLITE=1 ./build.sh   -> tanpa database (lebih cepat dibangun)
# SQLite (third_party/sqlite, domain publik) dikompilasi sekali ke build/sqlite3.o:
# butuh sekitar 20-30 detik di PC, beberapa menit di HP.
# Variabel opsional: CC, BUILD_DIR (default build), MORC_CFLAGS (untuk sumber MORC), MORC_SQLITE_CFLAGS (untuk SQLite),
# MORC_LDFLAGS (mis. -static), MORC_NO_SQLITE.
set -e
cd "$(dirname "$0")"
BUILD_DIR="${BUILD_DIR:-build}"
mkdir -p "$BUILD_DIR"
CC="${CC:-cc}"
EXE=""
case "$(uname -s 2>/dev/null)" in MINGW*|MSYS*|CYGWIN*) EXE=".exe" ;; esac
DB_OBJ=""
DB_DEF=""
if [ -n "$MORC_NO_SQLITE" ]; then
    DB_DEF="-DMORC_NO_SQLITE"
else
    DB_OBJ="$BUILD_DIR/sqlite3.o"
    if [ ! -f "$DB_OBJ" ]; then
        echo "mengompilasi SQLite (sekali saja)..."
        $CC $MORC_SQLITE_CFLAGS -O2 -c third_party/sqlite/sqlite3.c -o "$DB_OBJ" \
            -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_SHARED_CACHE \
            -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_DQS=0 -DSQLITE_OMIT_DEPRECATED -DSQLITE_TEMP_STORE=2 \
            -DSQLITE_OMIT_PROGRESS_CALLBACK
    fi
fi
$CC $MORC_CFLAGS -std=c11 -O2 -Wall -Wextra -Wpedantic -Iinclude -Ithird_party/sqlite $DB_DEF \
    src/main.c src/diag/*.c src/lexer/*.c src/ast/*.c src/parser/*.c src/sema/*.c src/frontend/*.c src/runtime/*.c src/interp/*.c src/vm/*.c \
    $DB_OBJ $MORC_LDFLAGS -lm -o "$BUILD_DIR/morc$EXE"
echo "OK: $BUILD_DIR/morc$EXE"
[ "$1" = "test" ] && sh tests/run_spec.sh "$BUILD_DIR/morc$EXE"
exit 0
