#!/usr/bin/env bash
# run-tests.sh — build & run the Catch2 test binaries without cmake.
#
# The laptop has no cmake; tests use the vendored Catch2 v2 shim in
# ~/catch2-v2 (CATCH2_DIR overrides). Each test TU defines
# CATCH_CONFIG_MAIN via the shim, so every binary is self-contained.
# CMake (dp9x) builds the same tests against Catch2 v3 via FetchContent.
set -euo pipefail
cd "$(dirname "$0")/.."

CATCH_INC="${CATCH2_DIR:-$HOME/catch2-v2}"
SYSROOT="$HOME/ncurses-sysroot"
EXTRA_INC=()
EXTRA_LIBS=()
if [ -d "$SYSROOT/usr/include" ]; then
  EXTRA_INC+=(-I"$SYSROOT/usr/include")
  EXTRA_LIBS+=(-L"$SYSROOT/usr/lib/x86_64-linux-gnu")
fi

mkdir -p build
# Vendored RuleQuest sample source: one C TU (see
# src/thirdparty/rulequest/README.md for the warning suppressions).
RQ_WARN=(-Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Wno-parentheses
          -Wno-return-type -Wno-unused-parameter -Wno-maybe-uninitialized \
          -Wno-format-overflow)
gcc -O2 -Wall -Wextra "${RQ_WARN[@]}" -I src/thirdparty/rulequest \
  -c src/thirdparty/rulequest/rulequest.c -o build/rulequest.o
COMMON=(-std=c++17 -O2 -Wall -Wextra -I src -I "$CATCH_INC" "${EXTRA_INC[@]}")
CORE_SRC=(src/game.cpp src/score_history.cpp src/feature_rows.cpp
          src/session.cpp src/runlog.cpp src/c50.cpp src/c50_inproc.cpp
          src/c45_model.cpp)

build_run() {
  local name="$1"
  shift
  g++ "${COMMON[@]}" "$@" "${CORE_SRC[@]}" build/rulequest.o "${EXTRA_LIBS[@]}" -lutil \
    -o "build/test_$name"
  "./build/test_$name"
}

build_run game tests/test_game.cpp
build_run score_history tests/test_score_history.cpp
build_run session tests/test_session.cpp
build_run c50 tests/test_c50.cpp
build_run c45_model tests/test_c45_model.cpp
echo "all tests passed"