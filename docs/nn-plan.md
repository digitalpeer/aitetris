# Neural-network plan (educational, beside the C4.5 tree)

Status: **implemented 2026-12-27/28** — behind the `RowClassifier` seam,
selectable with `--policy net` (aliases `--model`/`--actor`). As built the
defaults are hidden 32, epochs 20, batch 256, lr 3e-3, seed 20261227;
training is OpenMP-parallel (2d6ac34); session top scores are kept per
policy (6cdf7f1). The proven golden config (hidden 128, lr 0.01, epochs
300) lives in `sessions/golden/model.opts`. The design notes below are
what was built unless marked otherwise.

## Guiding principle

The NN is a drop-in replacement for the tree at exactly one seam:
`Predictor::classify()` (src/c45.h) — same `FeatureRow` in, same OH class
string out. Game, autoplay, session recording and bench code never know
which backend produced a prediction. Everything stays hand-written C++,
no new dependencies (same ethos as the vendored R8 trainer and audio.h).

Reference: https://echo.ls/smb1-ace/ puts a 4-input perceptron *inside*
SMB1's 2 KB RAM. The lesson is not scale, it is that a tiny readable net
in a game loop is enough to be interesting — which is exactly what this
project wants for teaching.

## Model (deliberately tiny)

- Input: one-hot piece (7) + one-hot next (7) + heights[10]/20 + holes +
  bumpiness = 26 dims. One-hot is the textbook treatment of the two
  categorical inputs and costs three lines.
- Hidden: 32 tanh units by default; per-session `model.opts` (keys:
  hidden, epochs, batch, lr, seed) or `AITETRIS_NET_*` env vars (env wins).
  Editing `model.opts` marks the session's net stale -> next run retrains.
- Outputs: two softmax heads — orientation class (4 logits, masked per
  piece to the legal class count: O=1, I/S/Z=2, L/J/T=4) and final
  left-edge column (10 logits). Loss = sum of the two cross-entropies.
- Optimizer: hand-written Adam (~40 lines), batch 256, lr 3e-3 default.
- 10% row holdout for validation; loss curve appended to
  `sessions/<name>/model.train.log` (same spirit as the tree's log).

Expected cost on dp9x CPU: ~10–30 s/epoch over the 801 K-row golden CSV;
a full training run lands in minutes, comparable to one R8 config.

## Files

- `src/net.h` / `src/net.cpp`: `Mlp` — forward, backward, Adam step,
  save/load as **plain text weights** (students can read the file, like
  `rules.txt` for the tree).
- `src/classify.h`: abstract `RowClassifier { std::string
  classify(const FeatureRow&); }`. `Predictor` (tree) and new
  `NetPredictor` (net) implement it; ui.cpp/bench hold the interface.
- `src/net_model.h/.cpp`: `trainNet(rows, dir)` mirroring `trainC45`.
- `tests/test_net.cpp` (Catch2): overfit 64 synthetic rows → loss ≈ 0;
  save/load round-trip bit-identical predictions; orientation masking
  respects legal class counts; determinism.

## Session type ("once trained, keep both")

- On-disk: tree writes `model.tree` + `rules.txt`, net writes `model.net`;
  both may coexist in one session — `--model tree|net` picks the backend.
  `rules.txt` stays tree-only; net writes `net.stats` (loss curve).
- `SessionInfo` gains `modelType` ("tree"/"net"/"tree+net"), derived from
  which model files exist (cannot go stale).
- `aitetris session list` prints the type column; in-game session list
  (if present) likewise.

## Display indicator

`g_modeLabel` becomes `TRAINING: <name> [net]` / `AUTOPLAY: <name> [tree]`
(ui.cpp) in both train and autoplay modes, for both backends.

## CLI

- `aitetris autoplay -s NAME --model net|tree` (default tree), same flag
  accepted by the train loop; `bench_autoplay --model net`.
- `--policy search|tree|net` (autoplay) / `--policy search|tree|evaltree|net`
  (bench_autoplay) is the unified one-flag actor selector; `--actor`/`--model`
  remain accepted aliases (last flag wins).
- Mirror-augmented CSVs are shared by both backends (same rows in, model
  type is the only difference).

## Work packages (subharness pipeline)

1. **wp-net-core**: net.h/cpp + test_net + build wiring. Gate: tests.
2. **wp-net-seam**: classify.h, Predictor/NetPredictor behind it,
   train path, session-list column, mode-label indicator, CLI flags.
   Gate: review + tests.
3. **wp-net-bench**: bench net vs tree on golden (30 games, seed
   20261225, same as the pruning sweep), docs/TODO.md + README numbers.

## Deferred / out of scope

- int8/quantized weights demo (echo.ls flavour) — later, optional.
- Search-hybrid (2-ply) combined with net actor — later.
- Bigger nets, dropout, regularization sweeps — later; the point is
  simplicity, not SOTA.