#!/usr/bin/env bash
# build.sh — direct g++ build for machines without cmake (e.g. the laptop).
# Uses ncurses headers/libs from ~/ncurses-sysroot if system ncurses-dev
# is not installed.
set -euo pipefail
cd "$(dirname "$0")"

SYSROOT="$HOME/ncurses-sysroot"
INCLUDES=(-I src)
LIBS=(-lncursesw -ltinfo)
if [ -d "$SYSROOT/usr/include" ]; then
  INCLUDES+=(-I"$SYSROOT/usr/include")
  LIBS=(-L"$SYSROOT/usr/lib/x86_64-linux-gnu" "${LIBS[@]}")
fi

mkdir -p build
g++ -std=c++17 -O2 -Wall -Wextra "${INCLUDES[@]}" \
  src/main.cpp src/game.cpp src/score_history.cpp src/feature_rows.cpp \
  src/session.cpp src/c50.cpp src/ui.cpp \
  "${LIBS[@]}" -lutil -o build/aitetris
echo "built build/aitetris"