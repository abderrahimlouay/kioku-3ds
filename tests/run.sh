#!/bin/sh
# Tests on this computer everything that does not need a 3DS. PYTHON must have the packages anki, fsrs and pillow.
set -e
cd "$(dirname "$0")/.."
PYTHON=${PYTHON:-python3}; B=build-pc; mkdir -p $B/include $B/work
[ -f $B/include/zstd.h ] || docker run --rm devkitpro/devkitarm:latest sh -c 'cd /opt/devkitpro/portlibs/3ds/include && tar c zstd.h zstd_errors.h' | tar x -C $B/include
[ -f $B/sqlite3-own.o ] || gcc -O2 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OS_OTHER=1 -DSQLITE_OMIT_WAL -c third_party/sqlite/sqlite3.c -o $B/sqlite3-own.o
[ -f $B/decks/big.apkg ] || $PYTHON tests/make_decks.py $B/decks 2>/dev/null
C="gcc -std=gnu11 -g -O1 -Wall -Wextra -fsanitize=address,undefined -I$B/include -Ithird_party/sqlite"; CORE="src/core/*.c src/ui/sd.c tests/strict_read.c -Wl,--wrap=read $B/sqlite3-own.o -l:libzstd.so.1 -lz -lm"
$C tests/core_test.c $CORE -o $B/core_test & a=$!
$C tests/console.c $CORE -o $B/console & b=$!
$C tests/schedule_dump.c src/core/schedule.c src/core/words.c -lm -o $B/schedule_dump & c=$!
$C tests/web_server.c $CORE -o $B/web_server & d=$!
for p in $a $b $c $d; do wait $p; done
$B/core_test $B/decks $B/work "$(stat -c %Y $B/decks/progress.apkg)" & a=$!
$B/schedule_dump | $PYTHON tests/check_schedule.py & b=$!
# The 3DS knows only its local time, so the way to Anki and back is tried on three sides of the world.
TZ=Africa/Algiers $PYTHON tests/check_export.py $B/console $B/decks $B/work & c=$!
TZ=America/Los_Angeles $PYTHON tests/check_export.py $B/console $B/decks $B/work & d=$!
TZ=Asia/Tokyo $PYTHON tests/check_export.py $B/console $B/decks $B/work & e=$!
$PYTHON tests/check_web.py $B/web_server $B/work & f=$!
$PYTHON tests/check_words.py
for p in $a $b $c $d $e $f; do wait $p; done
