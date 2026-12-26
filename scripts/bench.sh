#!/usr/bin/env bash
# bench.sh — headless autoplay benchmark (fixed seeds/level).
#
# usage: scripts/bench.sh [session] [games] [level] [seed]
# Defaults: session=golden games=12 level=0 seed=20261225
#
# Reports lines/piece, pieces survived and score per game + aggregates.
# Compare datasets/schemas only under identical seed+level (docs/TODO.md).
set -euo pipefail
cd "$(dirname "$0")/.."

SESSION="${1:-golden}"
GAMES="${2:-12}"
LEVEL="${3:-0}"
SEED="${4:-20261225}"

if [[ ! -x build/bench_autoplay ]]; then
  echo "bench: build/bench_autoplay missing — run ./build.sh first" >&2
  exit 1
fi

exec ./build/bench_autoplay --session "$SESSION" --games "$GAMES" \
  --level "$LEVEL" --seed "$SEED"