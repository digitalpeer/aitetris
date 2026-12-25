# Training schema decisions (PM, 2026-12-25)

Deep-dive of the legacy AITetris 1.0 training pipeline and the planned modern
schema. Decisions below are binding for WP3/WP4 unless the user overrides.

## Legacy bugs confirmed at the source

1. **The 0-14 horizontal bug.** `legacy/src/main.cpp` watchMode prompts
   `Enter horizontal alignment (0-14):` but `tBoard::BOARD_WIDTH == 10`.
   `executeMoves()` presses `moveRight()` that many times, so counts >= 10 are
   wall-clamped: the same physical placement gets recorded under phantom label
   values 10-14. Worse, `makeDateLine()` concatenates `itos(orientation) +
   itos(horizontal)` with no separator, so a 2-digit horizontal produces a
   3-char class string ("014") and `grabDecision()`'s char-by-char parse
   (`ClassName[Predict][0..1]`) decodes it wrong. Modern fix: the label's
   horizontal component is the **final left-edge column, 0-9** (a physical
   position, not a key-press count); legacy ingest clamps to 0-9.
2. **Rotation redundancy.** Legacy labels orientation as the raw 0-3 rotation
   count. For pieces with fewer distinct rotations (O: 1, I/S/Z: 2, L/J/T: 4)
   the same physical placement gets different labels depending on final rotation
   state — the tree burns data learning a distinction that does not exist on the
   board. Modern fix: **canonical orientation per piece** = equivalence class of
   `pieceCells(piece, rotation)` under translation. Unit-test class counts:
   O=1, I/S/Z=2, L/J/T=4.
3. **Hole blindness.** The legacy feature set is 10 column heights only.
   Heights cannot distinguish boards differing solely in covered holes, so a
   height-only tree *cannot learn* hole avoidance or hole digging. Modern fix:
   add hole and bumpiness features (below).
4. **Height domain.** Legacy `.names` caps columns at 0-15 because the legacy
   board is 15 tall. The modern board is `kBoardHeight == 18`; heights must be
   0-18 (ceiling resolution matters most for survival). Legacy `.data` files
   (values 0-15) remain loadable as a subset — no bucketing down needed.

## Recorded row (session CSV, one per locked piece)

Snapshot timing is a correctness invariant: **features are captured at piece
spawn (before any player input); the label is recorded at lock.** All feature
computation lives in `src/features.{h,cpp}` and is the *single* code path used
by both the recorder (train mode) and autoplay inference. Divergence between
the two = the tree learns a function that is never evaluated the same way at
play time.

CSV columns (superset — record more than the model consumes):

| column | domain | notes |
|---|---|---|
| `piece` | 0-6 | PieceI..PieceL |
| `next` | 0-6 | next piece at spawn; enables saving a column for I |
| `h0..h9` | 0-18 | per-column top-reach: `kBoardHeight - topmost occupied row` (0 if empty), legacy semantics |
| `holes` | >=0 | total covered empty cells (empty cell with an occupied cell above it, same column) |
| `bump` | >=0 | sum \|h[i]-h[i+1]\|, i=0..8 |
| `level` | 0-9+ | recorded for outcome analysis only — **not** a model feature (optimal placement is level-independent; level changes speed, not board logic) |
| `orient` | per-piece canonical | equivalence class of rotation (O->0 always; I/S/Z->0-1; L/J/T->0-3) |
| `hcol` | 0-9 | final left-edge column of the locked piece |
| `lines` | 0-4 | lines cleared by this piece — outcome column for future filtering/weighting, **not** a feature (unavailable at inference) |

## Model schema (C5.0 `.data`/`.names`)

- Features: `piece`, `next`, `h0..h9`, `holes`, `bump` (20 attributes).
  Piece/next enumerated; heights enumerated 0-18; holes/bump continuous
  (C5.0 bins numerics itself).
- Class: two-digit `OH` string (orient first, hcol second) — legacy-compatible
  format; `.names` answer enumeration 00-39 covers all, canonical orient uses a
  per-piece subset (O rows only ever use 00-09, etc.).
- Single tree with piece as a feature (C5.0 splits on it first anyway). This is
  already an improvement over legacy's 5 separate per-piece trees, which
  fragmented data and prevented cross-piece generalization ("flat is good").
- The rich CSV superset means the model schema can iterate (outcome filtering,
  case weighting, new features) without re-recording sessions.

## Legacy ingest

- Clamp hcol label digit 0-14 -> 0-9. Orient digit passes through as-is
  (legacy seed `.data` files are 1-row placeholders; not worth canonicalizing).
- Piece feature for legacy rows: best-effort stem map (stick->I, block->O,
  middle->T, lslant/rslant->S/Z or L/J is ambiguous) else C5.0 missing (`?`).
- Format-compat test stays: one legacy `middle.data` trains + classifies.

## Open questions for the user

1. Confirm the training target is imitation of human placement (the tree learns
   *your* moves — the educational point), not heuristic-optimal play.
2. Backstory on the legacy "(0-14)" prompt: was there ever a 15-wide board
   variant, or is it just a bug? (Affects how much to trust legacy `.data`
   beyond format.)
3. Anything from the original AITetris the user remembers about inputs/outputs
   worth mirroring (e.g. did it ever use the next piece)?
