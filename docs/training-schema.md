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
computation lives in `src/feature_rows.{h,cpp}` and is the *single* code path used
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

## Model schema (`.data`/`.names`)

- Features: `piece`, `next`, `h0..h9`, `holes`, `bump` (14 attributes;
  constant-valued columns are dropped by the trainer, so a model may declare
  fewer). Piece/next enumerated; heights enumerated 0-18; holes/bump
  continuous (the trainer bins numerics itself). Plain-language reference: see
  `docs/DECISION-TREE.md`.
- Class: two-digit `OH` string (orient first, hcol second) — legacy-compatible
  format; `.names` answer enumeration 00-39 covers all, canonical orient uses a
  per-piece subset (O rows only ever use 00-09, etc.).
- Single tree with piece as a feature (the tree splits on it first anyway). This is
  already an improvement over legacy's 5 separate per-piece trees, which
  fragmented data and prevented cross-piece generalization ("flat is good").
- The rich CSV superset means the model schema can iterate (outcome filtering,
  case weighting, new features) without re-recording sessions.

## Legacy ingest

- Clamp hcol label digit 0-14 -> 0-9. Orient digit passes through as-is
  (legacy seed `.data` files are 1-row placeholders; not worth canonicalizing).
- Piece feature for legacy rows: best-effort stem map (stick->I, block->O,
  middle->T, lslant/rslant->S/Z or L/J is ambiguous) else missing (`?`).
- Format-compat test stays: one legacy `middle.data` trains + classifies.

## Resolved (user, 2026-12-25)

1. **Training target: imitation — confirmed.** The tree learns the
   player's placement choices (the educational point), not
   heuristic-optimal play.
2. **Legacy "(0-14)" prompt: bug — confirmed.** Not a 15-wide variant.
   The 0-9 clamp (UI side) and the label-side clamp (WP4) are final.
   Legacy `.data` beyond format stays low-trust (seed files are
   one-line placeholders).
3. **Next-piece awareness: include it.** Legacy did not use the next
   piece; the user agrees it should have. `next_piece` is a schema
   feature (enables I-piece column reservation and better-informed
   labels).

## Schema v2 engineered features (MEASURED 2026-12-26, rejected)

Option B experiment (user directive: keep C4.5 as the brains and try to
improve it with engineered features): added position-aware derived
columns — `minH`, `gap`, `argmin`, `argmax` — alongside the existing
derived set (`maxH`, `sumH20`, `wells`, `wellDepth2`, `danger12`), and
two new selector schemas in src/c50.cpp: `s10` (raw 14 + engineered)
and `s11` (coarse + engineered, no h0..h9 block).

splithalf on the 100k golden teacher CSV, same split seed:

| schema | heldout agreement | insample |
|---|---|---|
| s0 (raw 14) | 40.42% | 75.51% |
| s10 | 36.87% | 65.17% |
| s11 | 36.77% | 60.01% |

The engineered columns make the tree fit LESS everywhere, including
train: with more attributes the C4.5 split gain spreads thinner and the
axis-aligned inductive bias — the real ceiling for imitation of the
2-ply teacher — is untouched. This matches the earlier plateau finding
(31–40% across every schema tried). Decision: default schema stays s0;
s10/s11 remain selectable via `AITETRIS_SCHEMA` for the record.

## Rotation-enumeration bug fix + two-tree target (MEASURED 2026-12-26)

An external review caught a real bug: `rotationStates()` re-copied the
spawn state on every loop iteration (`tetris::Game r = spawn;` inside
the presses loop), so the enumeration collapsed to rotations {0,1}. Every
consumer of it — gen_golden, gen_search, gen_dagger, probe_play, the
bench oracle and the `--actor search` perfect player — never saw orient
classes 2/3, and the pre-fix golden CSV contained orient ∈ {0,1} only.
Fixed by accumulating the rotation across iterations. Golden regenerated:
100,090 rows, orient distribution 40071/36082/10407+13530 (all four
classes); later promoted to 400,747 rows (see learning curve below).

Two-tree target (user directive: split the joint 40-class OH label into
two independent C4.5 trees, one per digit; `AITETRIS_TARGET=split`):

| target | heldout agreement | insample |
|---|---|---|
| joint (pre-fix data)  | 40.42% | 75.51% |
| split (pre-fix data)  | 33.49% | 66.79% |
| joint (fixed data)    | 43.28% | 75.46% |
| split (fixed data)    | 30.07% | 66.31% |

REMOVED 2026-12-26 as a failed experiment (user directive): the joint
tree exploits the orient↔hcol correlation that independent trees cannot
express; split loses ~13 points heldout with no regime where it wins.
Joint is the only target.

The split loses on both axes, before and after the enumeration fix: the
joint tree exploits orient↔hcol correlation (e.g. a vertical I only fits
at particular hcol), which two independent trees cannot express.
Decision: joint stays the default; split remains selectable for the
record. The rotation fix itself is a strict improvement (heldout +2.9
points, bench tree 37.0 -> 41.2 pieces/game).

## Pruning sweep on fixed data (MEASURED 2026-12-26)

External review suggested the plateau was under-pruning (trainer defaults
are -c 25 -m 2). Swept via AITETRIS_C45_OPTS on the fixed golden CSV
(joint target, splithalf heldout / insample):

| C45_OPTS | heldout | insample |
|---|---|---|
| default (-c 25 -m 2) | 43.28% | 75.46% |
| -c 10 -m 10 | 40.18% | 49.71% |
| -c 5 -m 25 | 34.15% | 39.13% |
| -c 25 -m 50 | 28.73% | 32.60% |

Stronger pruning hurts monotonically: heldout tracks insample, i.e. the
model is not overfitting in the classic sense — it is underfitting the
teacher's argmax function. Default pruning stays.

## Perfect player after the rotation fix (MEASURED 2026-12-26)

`--actor search` (UI autoplay + bench_autoplay) with the fixed
enumeration, 20 games seed 20261225 level 0: mean 31032.5 pieces/game
(min 646; some games hit the bench's 100k-piece guard cap), 0.3996
lines/piece. Pre-fix the same actor topped out at ~168 pieces/game: with
only rotations {0,1} for L/J/T the evaluator could not avoid holes
indefinitely; with all four orientations it keeps the board hole-free at
level 0 essentially forever. Cost: the exhaustive 2-ply search is ~15x
slower per piece than the pre-fix enumeration (outer x inner product),
so the search actor stalls ~0.1s per spawn at level 0; optimization is
a backlog item.

## Learning curve: why 100K rows? (MEASURED 2026-12-26)

100K was a round target chosen when the golden set was first generated,
not an optimised value. Learning curve on fixed-data golden (splithalf,
stride-sampled from a 400K-row set, train N -> heldout/insample):

| train N | heldout | insample |
|---|---|---|
| 5,000 | 16.67% | 65.42% |
| 10,000 | 22.58% | 69.15% |
| 25,000 | 37.38% | 74.08% |
| 50,000 | 44.39% | 75.88% |
| 100,000 | 49.08% | 77.88% |
| 200,000 | 56.50% | 80.42% |

Less is worse and more is better: heldout agreement climbs monotonically
through 200K with no plateau in sight. The 100K golden set under-serves
the tree; dataset size is a live optimisation axis (training time grows
roughly linearly, C4.5 at 200K rows takes minutes). scripts/learning-curve.sh
reproduces the curve.

**Decision 2026-12-26: golden promoted to 400K.** `sessions/golden` is
now the 400,747-row set (the 100K set is archived at
`sessions/golden_100k`). Bench re-verified post-promotion: 57.0
pieces/game mean over 60 games, seed 20261225.

Schema re-verification on fixed data (50K train each): s0 43.28%,
s10 38.64%, s11 38.48% — the engineered-feature schemas remain
rejected on fixed data too.

End-to-end check (bench tree, 60 games, seed 20261225): 100K-row golden
-> 41.2 pieces/game; 400K-row set -> 57.0 pieces
/game. More data helps play as well as agreement; the cost is C4.5
training time (100K: minutes; 200K: ~6 min; 400K: ~15 min).

## Both learners consume the same rows

The tree (C4.5 R8) and the MLP (`--policy net`) train on the exact same
`sessions/<name>/training.csv`: the CSV's spawn columns are the shared
contract. The tree enumerates piece/next as categorical splits and bins
heights/holes/bump itself; the net packs the same spawn features into 26
normalized doubles (one-hot piece/next) — see `docs/DECISION-TREE.md` §8
and `src/net.h`. Mirror-augmented CSVs, seeds and holdout discipline are
shared; only the learner differs.
