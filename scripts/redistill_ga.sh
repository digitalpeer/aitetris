#!/usr/bin/env bash
# Re-distill: regenerate golden-scale training data with GA-tuned teacher
# weights, train, and bench. Single variable vs the 400K baseline (57.0).
set -euo pipefail
cd "$(dirname "$0")/.."
W="${AITETRIS_GA_W:-13.8528,1.98706,0.529656,0.0701864,0.90393}"
SEED="${SEED:-20261225}"
ROWS="${ROWS:-400747}"
export AITETRIS_EVAL_W="$W"
rm -f sessions/ga400k/training.csv
./build/gen_search ga400k "$ROWS" "$SEED" 1000000
wc -l sessions/ga400k/training.csv
./build/bench_autoplay --session ga400k --games 60 --seed "$SEED"