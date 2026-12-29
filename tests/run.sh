#!/bin/sh
# Tests on this computer everything that does not need a 3DS. PYTHON must have the packages anki, fsrs and pillow.
set -e
cd "$(dirname "$0")/.."
PYTHON=${PYTHON:-python3}; B=build-pc; mkdir -p $B/include $B/work
[ -f $B/include/zstd.h ] || docker run --rm devkitpro/devkitarm:latest sh -c 'cd /opt/devkitpro/portlibs/3ds/include && tar c zstd.h zstd_errors.h' | tar x -C $B/include
[ -f $B/sqlite3-own.o ] || gcc -O2 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OS_OTHER=1 -DSQLITE_OMIT_WAL -c third_party/sqlite/sqlite3.c -o $B/sqlite3-own.o
[ -f $B/decks/big.apkg ] || $PYTHON tests/make_decks.py $B/decks 2>/dev/null
C="gcc -std=gnu11 -g -O1 -Wall -Wextra -fsanitize=address,undefined -I$B/include -Ithird_party/sqlite"
$C tests/core_test.c src/core/*.c src/ui/sd.c $B/sqlite3-own.o -l:libzstd.so.1 -lz -lm -o $B/core_test & a=$!
$C tests/schedule_dump.c src/core/schedule.c -lm -o $B/schedule_dump & b=$!
wait $a; wait $b
$B/core_test $B/decks $B/work "$(stat -c %Y $B/decks/progress.apkg)" & a=$!
$B/schedule_dump | $PYTHON tests/check_schedule.py & b=$!
wait $a; wait $b
