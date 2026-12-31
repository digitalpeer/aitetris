#!/usr/bin/env bash
# run-tests.sh — build & run the Catch2 test binaries without cmake.
#
# The laptop has no cmake; tests use the vendored Catch2 v2 shim in
# ~/catch2-v2 (CATCH2_DIR overrides). Each test TU defines
# CATCH_CONFIG_MAIN via the shim, so every binary is self-contained.
# CMake (dp9x) builds the same tests against Catch2 v3 via FetchContent.
# Test binaries link -pthread: audio.h's std::call_once needs libpthread
# (without it __gthread_active_p() is false and call_once throws).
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
COMMON=(-std=c++17 -O2 -Wall -Wextra -pthread -I src -I "$CATCH_INC" "${EXTRA_INC[@]}")
CORE_SRC=(src/game.cpp src/score_history.cpp src/feature_rows.cpp
          src/session.cpp src/runlog.cpp src/c45.cpp
          src/c45_model.cpp src/train_history.cpp)

build_run() {
  local name="$1"
  shift
  g++ "${COMMON[@]}" "$@" "${CORE_SRC[@]}" "${EXTRA_LIBS[@]}" \
    -o "build/test_$name"
  "./build/test_$name"
}

build_run game tests/test_game.cpp
build_run mirror tests/test_mirror.cpp
build_run score_history tests/test_score_history.cpp
build_run session tests/test_session.cpp
build_run c45 tests/test_c45.cpp
build_run c45_model tests/test_c45_model.cpp
build_run train_history tests/test_train_history.cpp
build_run audio tests/test_audio.cpp
# The net test needs the OpenMP-parallel MLP sources (net.cpp/net_model.cpp),
# which are not part of CORE_SRC; build it with -fopenmp separately.
g++ "${COMMON[@]}" -fopenmp tests/test_net.cpp src/net.cpp src/net_model.cpp \
    "${CORE_SRC[@]}" "${EXTRA_LIBS[@]}" -lgomp -o build/test_net
./build/test_net
echo "all tests passed"