# The decision tree: exact inputs, exact outputs

Educational reference for the learned model in AITetris. Schema *decisions*
and their rationale live in `docs/training-schema.md`; this file states
precisely what the model consumes and produces, so the machine-learning
aspect of the project is documented for anyone reading the code.

## 1. What the model is

One C4.5 decision tree (Quinlan R8, native trainer in `contrib/c4.5r8`),
trained in batch from the session CSV and consulted **once per falling
piece**. A second learner — a hand-written MLP (§8) — consumes the exact
same rows behind the same seam. It is a *policy*:
a function from an observed game state to a move.

It is a **1-ply policy**: at inference it performs a single forward pass
(root-to-leaf) and outputs a move. There is no search, no simulation, no
lookahead beyond the one-piece preview that is part of the input features.
Everything the tree knows about "what happens after this move" is baked into
the tree structure by the training data — it cannot re-derive it at play time.

```
inputs (14 features, captured at piece spawn)
        |
        v
  +----------+
  |  C4.5    |  one forward pass, root-to-leaf
  |  tree    |
  +----------+
        |
        v
output (2-digit class "OH" -> orientation class + column)
```

## 2. Inputs (the feature vector)

Exactly **14 attributes**, in this order (canonical column order in
`src/c50.cpp: kFeatureColNames`). All *observed* features are captured at
**piece spawn, before any player input** (`src/feature_rows.cpp:
extractSpawnFeatures`) — the same code path records training rows and serves
autoplay, so the tree is never asked to classify a state it was not trained
on the same way.

| # | feature | domain | meaning |
|---|---------|--------|---------|
| 1 | `piece` | 0-6 | the falling piece: I=0, O=1, T=2, S=3, Z=4, J=5, L=6 (nominal) |
| 2 | `next` | 0-6 | the preview piece (nominal) — gives the tree one piece of lookahead signal |
| 3-12 | `h0..h9` | 0-18 | per-column **top reach**: `kBoardHeight - topmost occupied row`; 0 if the column is empty. Ordered/ordinal — this is the "board surface" profile |
| 13 | `holes` | >=0 | total **covered empties**: empty cells with an occupied cell above them in the same column (continuous; the trainer bins it) |
| 14 | `bump` | >=0 | **bumpiness**: sum of \|h[i]-h[i+1]\| over adjacent column pairs (continuous) |

Notes:

- Columns that are constant across the whole training set are **dropped**
  from the generated `.names`/`.data` (the trainer rejects single-valued
  attributes), so a given model may declare fewer than 14 attributes.
- The CSV records two more columns that are deliberately **not model
  features**: `level` (outcome analysis only — level changes speed, not
  board logic) and `lines` (lines cleared by this piece — an *outcome*,
  unavailable at inference time). Recording them keeps the door open for
  sample weighting / outcome filtering without re-recording sessions.
- Why these 14: heights alone cannot distinguish boards differing only in
  covered holes (the legacy 1.0 feature set was height-only and therefore
  *could not learn* hole avoidance); `holes` fixes that, `bump` captures
  surface roughness, `next` enables saving a column for the I piece. See
  `docs/training-schema.md` §"Legacy bugs confirmed at the source".

## 3. Output (the label / class)

The tree predicts a **2-digit class string `OH`**, decoded at inference into
two numbers (`src/ui.cpp`, autoplay `applyGoal`):

| digit | name | domain | meaning |
|-------|------|--------|---------|
| `O` | canonical orientation class | O: always 0; I/S/Z: 0-1; L/J/T: 0-3 | which **rotation state** to put the piece in. Canonical = equivalence class of `pieceCells(piece, rotation)` under translation (`src/feature_rows.cpp: orientClass`, table built once). Two rotations that produce the same board footprint are the *same* class — unlike the legacy raw 0-3 rotation count, which labeled identical physical placements differently and burned data |
| `H` | `hcol` | 0-9 | the piece's **final left-edge column** after placement (`src/feature_rows.cpp: leftEdgeColumn`) — a physical board position, not a key-press count (the legacy 0-14 prompt bug created phantom labels; modern ingest clamps to 0-9) |

The class space is **not uniform across pieces**: O rows only ever use `O=0`
(1 orientation class), I/S/Z use `O` in {0,1}, L/J/T use `O` in {0,1,2,3}.
Autoplay clamps the predicted `O` to the current piece's class count, so an
out-of-range prediction degrades to a legal move rather than crashing.

## 4. How the label becomes a move (inference)

Per piece, in autoplay (`src/ui.cpp: runAutoplayLoop`):

1. **Spawn hook** fires -> `extractSpawnFeatures(g, row)` computes the 14
   inputs from the live board.
2. `predictor->classify(row)` runs the tree **in-process** (vendored
   RuleQuest See5 source, `src/c50_inproc.cpp`) -> `OH` string.
3. Decode: `O` -> `goalOrient` (clamped to the piece's orientation-class
   count), `H` -> `goalHcol`. Fallbacks: invalid/missing prediction ->
   majority class of the training data -> drop at spawn column.
4. The game loop applies the goal: rotate to `goalOrient`, slide to
   `goalHcol`, hard drop. `AITETRIS_AUTOPLAY_TRACE=1` logs each
   predicted-vs-actual placement to stderr.

## 5. Training pipeline

`src/c45.cpp: trainC45`: session CSV rows -> `.data` + `.names` -> native
C4.5 R8 trainer (`contrib/c4.5r8/R8/Src/c4.5`, uncapped) -> `.tree`;
classification is in-process (`src/c45_model.cpp`, R8 binary-tree reader);
rules are dumped to `rules.txt`. The net backend's twin is
`src/net_model.cpp: trainNet` (§8).

**History: the 400-case cap is gone.** The C5.0 *demo* trainer capped
training at 400 cases ("cannot process more than 400 cases"); it was
removed 2026-12-26 when the native, uncapped R8 trainer replaced it.
Sessions train in full today (golden: 801K rows).

## 6. What determines how well autoplay plays

The tree is only as good as three things, in this order of leverage:

1. **Label quality (the teacher).** Every row's `OH` label is a *demonstration*
   of what to do in that state. If the demonstrations come from a weak policy
   (greedy 1-ply heuristics), the tree learns exactly that policy — no better.
   More rows from a weak teacher plateau at the teacher's level.
2. **Feature expressiveness.** The 14 features must be able to distinguish
   states that call for different moves. Heights+holes+bump capture the
   "surface" but not, e.g., well depth or row-completion potential; with few
   features the tree memorizes specific board patterns instead of learning
   general principles.
3. **Data volume and coverage.** Bounded by dataset size (the old 400-case
   cap is gone — §5) and by
   how much of the label space the demonstrations cover (e.g. the golden
   dataset never exercises orientation classes 2/3 for T/J/L pieces).

A 1-ply tree cannot plan beyond the next-piece preview — that is an
architectural ceiling, and it is fine for this project's purpose: the
deliverable is a *decision-tree demonstration*, and a well-trained tree
plays solidly within that ceiling.

## 7. The search-based labeler: what changes and what doesn't

**What doesn't change:** the model. Same 14 inputs, same `OH` output, same
C4.5 trainer, same 1-ply forward pass. The decision-tree demonstration is
untouched.

**What changes:** only the *generator of the training CSV* — i.e. the
teacher. Instead of recording a greedy heuristic's move, the labeler would,
for each spawn state: enumerate all legal (orientation, column) placements,
simulate each on the (deterministic, seeded) board, score the resulting state
with a heuristic that looks 1-2 pieces ahead, and label the row with the
best move. The dataset then demonstrates *search-quality* play.

**Is this cheating?** No — and the distinction matters:

- The labeler may use **only information the tree itself has at inference
  time** (board surface, current piece, next preview). It uses *search* to
  choose which move to record; the tree then learns to **internalize that
  search in a single forward pass**. That is textbook **imitation learning /
  behavior cloning**, and specifically **policy distillation**: distill a
  slow, strong policy (search) into a fast, small policy (decision tree).
  It is the standard way to get a good game policy — the same technique
  behind AlphaGo/AlphaStar (MCTS distilled into a policy network) and
  decades of classical game AI.
- It *would* be cheating to feed the tree information it cannot have at play
  time (future pieces beyond the preview, the `lines` outcome as an input,
  etc.). That boundary is exactly why `lines`/`level` are recorded but kept
  out of the feature vector.

**Relation to the original 2002 design.** The original AITetris matched
pieces to the board surface with *hand-written* rules (height profile only,
5 per-piece trees) plus a brute-force `criticMode` fallback that scored all
40 moves with hand-rolled heuristics. The current system has the same
structure — board surface -> move — but the mapping is *learned* (C4.5 tree,
or the MLP of §8) instead of hand-coded, with richer inputs (`next`, `holes`, `bump`) and
canonicalized labels. The proposed search-based labeler is essentially the
legacy `criticMode` idea promoted from a runtime fallback to an offline
training-data generator: the search happens once, at dataset-production
time, and the tree is the distilled artifact that plays from it.
## 8. The MLP counterpart (same rows, different learner)

Since 2026-12-27 a hand-written multilayer perceptron is a second learner
beside the tree, behind the same seam: `RowClassifier::classify()`
(`src/classify.h`) — same `FeatureRow` in, same OH class string out. The
game, autoplay, session recording and bench code never know which backend
produced a prediction; `--policy tree|net` picks it.

- **Input:** the same spawn features the tree sees, packed as 26 doubles —
  one-hot piece (7) + one-hot next (7) + heights[10]/20 + holes/10 +
  bumpiness/20 (each clamped to [0,1]). The categorical piece/next inputs
  are one-hot instead of enumerated splits; that is the only difference in
  what the two learners consume.
- **Model:** 26 -> `hidden` tanh units -> two softmax heads: orientation
  (4 logits, masked per piece to the legal class count: O=1, I/S/Z=2,
  L/J/T=4) and final left-edge column (10 logits). Loss = sum of the two
  cross-entropies. Hand-written Adam, batch 256, lr 3e-3 default; training
  is OpenMP-parallel. Weights save as plain text (`model.net`) — readable
  like `rules.txt` is for the tree.
- **Why both:** the tree answers "which split did the data force?" and the
  net answers "what does gradient descent prefer?" — same labels, same
  holdout discipline (10% validation slice; loss curve appended to
  `model.train.log`). Comparing them is the lesson.

Design rationale and history: `docs/nn-plan.md`.
