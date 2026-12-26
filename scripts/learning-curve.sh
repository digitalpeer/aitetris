#!/bin/bash
# Learning curve: how does heldout agreement scale with training rows?
# Generates a 400k-row golden set, then splithalf-trains on 2N-row
# subsamples (splithalf shuffles and splits 50/50, so a 2N file trains
# on N) for N in a ladder, and re-verifies the engineered-feature
# schemas (s10/s11) on the fixed golden CSV.
set -u
cd "$(dirname "$0")/.."
BIG=golden_big
./build/gen_golden "$BIG" 400000 20261225 4000 || exit 1
for n in 5000 10000 25000 50000 100000 200000; do
  total=$((n * 2))
  stride=$((400000 / total))
  [ "$stride" -lt 1 ] && stride=1
  awk -v s="$stride" 'NR % s == 0' "sessions/$BIG/training.csv" > "/tmp/lc_$n.csv"
  echo "== train N=$n"
  ./build/learnability splithalf "/tmp/lc_$n.csv"
done
echo "== schema s10 (fixed golden)"
AITETRIS_SCHEMA=s10 ./build/learnability splithalf sessions/golden/training.csv
echo "== schema s11 (fixed golden)"
AITETRIS_SCHEMA=s11 ./build/learnability splithalf sessions/golden/training.csv