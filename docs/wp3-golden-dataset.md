# WP3 spec: Golden dataset + pre-trained decision-tree demo

Status: drafted 2026-12-24, not started. Prereq: user confirms WP1/WP2
build is playable (bigger board, Allman style).

## Goal

Record human play sessions as a golden dataset of (board state -> move)
pairs, train a C5.0 decision tree on it, and ship a `--demo` mode where
the AI plays Tetris using the trained tree while the user watches.

## Deliverables

1. **Recorder** — `aitetris record <file> [startLevel]`: plays with the
   human's input and appends one record per settled piece:
   - board occupancy before the piece locks (10x18 bits, hex-encoded)
   - piece type, next piece, level, lines cleared so far
   - the action that locked the piece (move sequence or final action:
     left/right/rotate-cw/rotate-ccw/soft-drop/hard-drop)
2. **Feature extraction** — `tools/features.py`: dataset file -> training
   matrix. Starting feature set (iterate later):
   - landing height per column (10), aggregated: max, min, sum
   - rows completed by the landing piece; rows with holes after landing
   - board density; bumpiness (sum of |height[c] - height[c+1]|)
   - landing column (one-hot or index); piece type; next piece; level bucket
   - label: the action taken (or reward: lines cleared)
3. **Training** — C5.0 decision tree (R C50 package if available on dp9;
   otherwise a small Python C5.0-style implementation — check environment
   first, decide in the WP brief). Output: model file + human-readable
   rule dump (`tools/tree_rules.py` or export from trainer).
4. **`--demo` mode** — `aitetris play --demo <model>`: at each piece
   spawn, query the model with the current board; execute the predicted
   action with a visible delay (~150ms/action) so a human can follow.
   Game plays until game over; overlay shows "AI DEMO".
5. **Tests** — recording format round-trip unit test; E2E check that
   `--demo` survives N pieces and exits cleanly.

## Acceptance

- Record -> extract -> train -> demo loop works end to end on dp9.
- Tree rule dump is human-readable (indented rules, not raw weights).
- Builds clean with g++ and clang++-18, 0 warnings; ctest + E2E green.
- Allman brace style (repo convention, see legacy/).

## Out of scope

- Neural nets, reinforcement learning, GUI/SDL, networked play.