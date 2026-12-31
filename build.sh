#!/usr/bin/env bash
# build.sh — direct g++ build for machines without cmake (e.g. the laptop).
# Uses ncurses headers/libs from ~/ncurses-sysroot if system ncurses-dev
# is not installed.
set -euo pipefail
cd "$(dirname "$0")"

SYSROOT="$HOME/ncurses-sysroot"
INCLUDES=(-I src)
LIBS=(-lncursesw -ltinfo -pthread)
if [ -d "$SYSROOT/usr/include" ]; then
  INCLUDES+=(-I"$SYSROOT/usr/include")
  LIBS=(-L"$SYSROOT/usr/lib/x86_64-linux-gnu" "${LIBS[@]}")
fi

mkdir -p build
# -fopenmp: trainNet() parallelises the per-sample gradient loop over
# OpenMP worker threads (4 cores on the laptop ~= 3.5x). Weight files are
# reproducible for a fixed OMP_NUM_THREADS (fixed summation order).
g++ -std=c++17 -O2 -Wall -Wextra -fopenmp "${INCLUDES[@]}" \
  src/main.cpp src/game.cpp src/score_history.cpp src/feature_rows.cpp \
  src/session.cpp src/runlog.cpp src/c45.cpp \
  src/c45_model.cpp src/net.cpp src/net_model.cpp src/train_history.cpp \
  src/ui.cpp "${LIBS[@]}" -o build/aitetris
echo "built build/aitetris"

# Headless golden-dataset generator (greedy heuristic bot -> session CSV).
g++ -std=c++17 -O2 -Wall -Wextra "${INCLUDES[@]}" \
  tools/gen_golden.cpp src/game.cpp src/feature_rows.cpp src/session.cpp \
  src/runlog.cpp \
  -o build/gen_golden
echo "built build/gen_golden"

# Headless search-based labeler (1-piece lookahead -> session CSV).
g++ -std=c++17 -O2 -Wall -Wextra "${INCLUDES[@]}" \
  tools/gen_search.cpp src/game.cpp src/feature_rows.cpp src/session.cpp \
  src/runlog.cpp \
  -o build/gen_search
echo "built build/gen_search"

# Evaluator-tree dataset generator (board -> decile grade, feedback §2).
g++ -std=c++17 -O2 -Wall -Wextra "${INCLUDES[@]}" \
  tools/gen_evaldata.cpp src/game.cpp src/feature_rows.cpp src/session.cpp \
  src/runlog.cpp \
  -o build/gen_evaldata
echo "built build/gen_evaldata"

# Mirror augmentation (doubles a training CSV with mirrored rows, §5).
g++ -std=c++17 -O2 -Wall -Wextra "${INCLUDES[@]}" \
  tools/mirror_augment.cpp src/game.cpp src/feature_rows.cpp src/session.cpp \
  src/runlog.cpp \
  -o build/mirror_augment
echo "built build/mirror_augment"

# Headless autoplay evaluation harness (fixed-seed benchmark; no ncurses).
g++ -std=c++17 -O2 -Wall -Wextra -fopenmp -I src \
  tools/bench_autoplay.cpp src/game.cpp src/feature_rows.cpp src/session.cpp \
  src/c45.cpp src/c45_model.cpp src/net.cpp src/net_model.cpp src/runlog.cpp \
  -o build/bench_autoplay
echo "built build/bench_autoplay"

# Learning-experiment harnesses (headless; same core sources).
for tool in learnability synth_control probe_play gen_dagger; do
  g++ -std=c++17 -O2 -Wall -Wextra -I src -I tools \
    tools/$tool.cpp src/game.cpp src/feature_rows.cpp src/session.cpp \
    src/c45.cpp src/c45_model.cpp src/runlog.cpp \
    -o build/$tool
  echo "built build/$tool"
done
