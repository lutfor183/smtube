#!/bin/sh
# Build and run the SMTube native-backend tests.
# Requires Qt 5 development tools (qmake, make, a C++ compiler).
# The CLI and GUI tests make live anonymous YouTube requests.

set -e

QMAKE="${QMAKE:-qmake}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/tests/.build"
rm -rf "$BUILD"
mkdir -p "$BUILD/parser" "$BUILD/cli" "$BUILD/gui" "$BUILD/profile"

echo "== profile tests =="
cd "$BUILD/profile"
"$QMAKE" "$ROOT/tests/profile_test.pro" >/dev/null
make -j"$(nproc 2>/dev/null || echo 2)" >/dev/null
./profile_test

echo "== parser tests =="
cd "$BUILD/parser"
"$QMAKE" "$ROOT/tests/parser_test.pro" >/dev/null
make -j"$(nproc 2>/dev/null || echo 2)" >/dev/null
./parser_test

echo "== network client tests =="
cd "$BUILD/cli"
"$QMAKE" "$ROOT/tests/youtube_cli.pro" >/dev/null
make -j"$(nproc 2>/dev/null || echo 2)" >/dev/null
./youtube_cli

echo "== network failure test =="
./youtube_cli --failure 9 network

echo "== GUI integration test (offscreen, stub player) =="
cd "$BUILD/gui"
"$QMAKE" "$ROOT/tests/gui_test.pro" >/dev/null
make -j"$(nproc 2>/dev/null || echo 2)" >/dev/null
PLAYER_LOG="$BUILD/player.log"
: > "$PLAYER_LOG"
QT_QPA_PLATFORM=offscreen \
PATH="$ROOT/tests/fake-player:$PATH" \
SMTUBE_PLAYER_LOG="$PLAYER_LOG" \
./gui_test

echo "All tests completed."
