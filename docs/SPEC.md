# AITetris Modernization — SPEC

Status: draft v1 (Spec & Planner). Requirements source: user delegation prompt,
2024. Educational goal preserved: this project demonstrates how a decision tree
is trained from gameplay data and then used to play Tetris.

---

## 1. Current state (audit)

### 1.1 What the project is

"AITetris 1.0" (c. 2002, Josh Henderson / digitalpeer), GPL v2 (`COPYING`,
per-file headers). A C++ program that plays Tetris and learns which moves to
make by training a decision tree — but the tree training itself is delegated
to an external trainer (C5.0/See5 from RuleQuest in the 2002 original;
C4.5 R8 today), kept in `contrib/`. The 2002 program contained no
in-process decision-tree code.

### 1.2 Languages & layout

- Language: C++ (pre-standard, `-fpermissive`, `using namespace std` in headers).
- Build: hand-written `src/Makefile` (g++, no warnings flags, no install, no tests).
- No CMake, no tests, no CI. Compiled `.o` files are committed. No `.gitignore`
  at repo root (`src/.gitignore` exists).
- Layout:
  - `src/main.cpp` (527 LOC) — driver: `watchMode()` (human plays, data recorded),
    `criticMode()` (AI plays), feature extraction (`generateDistribution`,
    `critic`), move execution.
  - `src/tetris/` — game engine: `tgame.{h,cpp}` (378 LOC), `tboard.{h,cpp}`
    (257 LOC), `tobject.{h,cpp}`, `tpoint.{h,cpp}`.
  - `src/io/` — `c45io.*` (unused stub), `c50io.*` (shells out to `c5.0` binary
    via `system()`), plus vendored RuleQuest C sample code: `defns.h`,
    `global.cpp`, `hooks.cpp`, `sample.c` (large, C, different style).
  - `src/util/util.{h,cpp}` — `itos`, `seedGen`, `getIndexOfSmallest`.
  - Data files at `src/` root: `{block,lslant,rslant,stick,middle}.{data,names,tree}`,
    `board.dat`, `startingdata/*.data`, `stats.tmp`, `treeresults.tmp`,
    `resetdata.sh`.
  - `contrib/` — external trainer material: C5.0 demo, C4.5, See5.
  - `README` (no extension), `COPYING` (GPL v2).

### 1.3 How the decision tree works today

- Per piece type there are 5 file stems (`block`, `lslant`, `rslant`, `stick`,
  `middle`), each with:
  - `.data` — C5.0/C4.5 CSV format: 10 comma-separated column-height attributes
    + a 2-char class label `OH` (orientation 0–3, horizontal 0–9). ~200+ rows each.
  - `.names` — attribute definitions (col1..col10 discrete 0–15; answer 00–39).
  - `.tree` — binary tree produced by the external `c5.0` binary.
- `c50io::grabDecision()` (`src/io/c50io.cpp`) runs `system("c5.0 -f ...")` to
  retrain, writes a `.cases` file, then links RuleQuest's sample C code to
  classify. `addDataLine()` appends via `system("echo ... >> file")`.
- Features: per-column stack height, normalized so the minimum column is 0
  (`generateDistribution`, `src/main.cpp:110`).
- `criticMode` adds a brute-force fallback over all 40 moves scored by two
  hand-rolled heuristics ("critic" functions).

### 1.4 Gameplay as it exists (vs. classic Tetris)

| Aspect | Current | the 1989 classic |
|---|---|---|
| Playfield | 10×15 (`tboard.h:39`) | 10×18 (classic, per tetris.wiki + reference screenshot) |
| Pieces | 5 (O, J, L, I, T) | 7 (all tetrominoes) |
| Gravity | none — piece slams to bottom every turn (`settleBoard`) | timed gravity, speed curve by level |
| Input | typed numbers ("orientation 0-3", "horizontal 0-14") | D-pad + A/B buttons |
| Scoring | none (line count only) | 40/100/300/1200 × (level+1) |
| Levels/speed | none | level up every 10 lines |
| Next piece | none shown | shown in side box |
| Hold | none | none in the original (hold is a later addition) |
| Rotation | right-only, no wall kicks | A/B buttons |

### 1.5 Defects / smells found

- `system()` used for file I/O and command execution throughout (`c50io.cpp`,
  `main.cpp`, `tgame.cpp`) — slow, shell-injection-prone, POSIX-only.
- Legacy class-label bug: `.names` defines answer 00–39 (horizontal 0–9) but
  `watchMode` prompts for horizontal 0–14 (`main.cpp:458`) — data can contain
  labels the tree schema rejects.
- `tBoard::addObject` returns uninitialized `answer` (`tboard.cpp:143`).
- `-lowestLevel;` no-op statement (`main.cpp:235`).
- `c45io` compiled but unused; vendored RuleQuest C code mixed into C++ build.
- Committed build artifacts (`.o`, `.tmp`, `.tree`).
- No tests of any kind.

### 1.6 Environment facts

- Git repo present (branch `master`). No AGENTS.md files in repo.
- Only dependency to add: **ncurses** (required by requirements).

---

## 2. Target architecture

Principle: **few, clear files; boring code; every file readable in one sitting.**
The educational payload is the decision-tree pipeline (training data → C5.0 →
rules). User decision 2026-12-24: **C5.0 stays a hard dependency.** (Superseded
2026-12-28: the C5.0 demo trainer was removed; the native C4.5 R8 trainer is
now the sole training path.) The teaching
value then lives in the session data files, the `.names` schema, and the
human-readable rule dump the pipeline produces; the wrapper stays small,
readable, and free of shell tricks.

```
CMakeLists.txt
src/
  main.cpp            — arg parsing, mode dispatch (play | train | autoplay | session …)
  game.h/.cpp         — board, pieces, gravity, scoring, levels (no I/O)
  ui.h/.cpp           — ncurses rendering + input mapping (only file that includes ncurses)
  c50.h/.cpp           — C5.0 subprocess wrapper: train, classify, dump rules (hard dep, user decision)
  session.h/.cpp      — training-session management on disk
  feature_rows.h/.cpp   — board → feature vector (column heights)
tests/
  test_game.cpp        — CTest: movement, rotation, line clears, scoring, gravity timing
  test_c50.cpp         — CTest: train on toy data, classify, dump rules
  test_session.cpp     — CTest: new/switch/delete sessions
docs/
  SPEC.md, PLAN.md, README.md (root README rewritten)
sessions/              — created at runtime; one directory per training set (see §6)
legacy/                — original 2002 sources moved here for reference, not built
```

- Language: **C++17** (keeps existing engine concepts, CMake-friendly, no new
  language to learn). See Open Questions Q1.
- One static library `tetris_core` (game, c50, session, feature_rows) + one
  executable `aitetris` (main, ui) + CTest tests. No other targets.
- No exceptions-as-control-flow, no templates, no `using namespace std` in
  headers. No `system()`/shell strings anywhere: subprocesses (the C5.0
  binaries) are spawned with `execvp`/`posix_spawn` using argv arrays.

## 3. Gameplay spec (classic fidelity)

- **Playfield:** 10 wide × 18 tall — classic (the classic screen shows 18 rows;
  verified against a reference screenshot). Pieces spawn at top center; game
  over when a new piece cannot be placed.
- **Pieces:** all 7 tetrominoes (I, O, T, S, Z, J, L), random uniform choice
  (the classic used a simple PRNG, not 7-bag; uniform random is fine and simpler).
- **Controls (ncurses keymap, classic mapping):**
  - Left / Right arrows (also `h`/`l`): move piece one column.
  - Down arrow (also `j`): soft drop one row (+1 point per row, classic rule).
  - `a` or Up arrow: rotate clockwise (**A** button).
  - `b` or `z`: rotate counter-clockwise (**B** button). *See Q4.*
  - `p`: pause. `q`: quit (confirmation prompt in play mode).
  - `s`: toggle sound on/off (sound is off by default; opt in at launch
    with `--sound`/`-s` or `AITETRIS_SOUND=1`).
  - No wall kicks (classic had none); rotation fails if it would overlap.
- **Gravity:** piece falls one row per gravity tick; tick interval from the
  **exact frame table** (frames/row at 59.73 fps, level 0→20:
  53,49,45,41,37,33,28,22,17,11,10,9,8,7,6,6,5,5,4,4,3; source: tetris.wiki
  ROM table). Player picks start level 0–9; max level 20; level up
  every 10 lines. Soft drop is instant-per-keypress, not a separate timer.
- **Scoring (classic table):** 1 line = 40×(level+1), 2 = 100×(level+1),
  3 = 300×(level+1), 4 = 1200×(level+1); soft drop = 1 point/row. Score display
  clamped at 999,999 (classic max).
- **Line-clear flash:** completed rows blink for 12 engine frames
  (~0.2 s) before they clear; input is ignored during the flash (user
  confirmed 2026-12-25 that this matches the real game).
- **Display (matches the classic screen, verified from a reference screenshot):**
  left: bordered 10-wide playfield; right panel top→bottom: **SCORE** box,
  **LEVEL** box, **LINES** box, **NEXT** box (1-piece preview; the original hardware lets the
  player toggle it — map an optional key). Text UI only, ncurses, no color
  required (color optional). Each piece type renders with its own dithered
  shade pattern (░▒▓ mixes) — the retro per-type "rock" texture, not plain
  solid fill (user feedback 2026-12-25). The whole play layout (board +
  panel) is centred in the terminal, like the menus.
- **Non-goal:** hold piece (original classic Tetris has none), ghost piece, DAS/ARR,
  music, networked play.

## 4. Run modes

Single binary, subcommand as first argument:

1. `aitetris play` — human play, classic rules above. Uses the **active training
   session** for data collection only when in `train` mode; `play` never writes
   training data.
2. `aitetris train [--session NAME]` — human plays (same UI/rules); after each
   piece locks, one row is appended to the active session's data file:
   `piece, col0..col9, orientation, horizontal` (see §5). This is the
   "learn by watching" mode (legacy `watchMode`). Train mode also binds
   `u`: it undoes the last locked piece (board, piece and counters roll
   back via `Game::popUndo()` and the matching training row is removed via
   `truncateLastTrainingRow()`), so a misplaced piece never enters the
   dataset. Undo stack depth: unbounded (one snapshot per locked piece;
   user request 2026-12-27). At game over, `u` rewinds into the lost
   game instead of restarting (train mode).
3. `aitetris autoplay [--session NAME] [--policy tree|net]` — the learned
   policy plays (default: the C4.5 R8 decision tree, §5; `--policy net`:
   the hand-written MLP, §11). Per piece: compute features → classify
   (in-process) → apply rotation+shift → lock.
   Display the predicted move; `-v` additionally dumps the trained model's
   rules so the educational value is visible.

Legacy modes `w`/`c` from the 2002 CLI map to `train` and (approximately)
`autoplay`; the critic-mode brute-force fallback is dropped (non-goal).

## 5. Decision-tree pipeline spec (history: C5.0 → C4.5 R8)

> **Update 2026-12-26 — C5.0 demo removed.** The C5.0 demo trainer, its
> 400-case cap, the See5 text-tree format, the in-proc RuleQuest reader and the
> pty backend are gone (`src/c50_inproc.*`, `src/thirdparty/rulequest/`,
> `contrib/*.tgz`, `tools/c50_probe.py`, `tools/convert_c45_tree.py`).
> Training uses the native C4.5 R8 trainer (contrib/c4.5r8, uncapped);
> classification is in-process via the native R8 binary-tree reader
> (`src/c45_model.cpp`). The paragraphs below describe the pre-removal state
> and are kept for history.

- **Engine:** C5.0 demo (RuleQuest). User decision 2026-12-24: keep C5.0 as a
  hard dependency. The `contrib/C50Demo_linux.tgz` archive (already in-repo) is
  extracted by CMake at configure time into the build tree (`build/c50/bin/`);
  extracted binaries are NOT committed.
  `c5.0demo` (train) and `report` (rules dump) are run as one-shot
  subprocesses; verified working on dp9 (32-bit static ELF runs on x86_64).
  **Classification is in-process** (user decision 2026-12-25): the RuleQuest
  sample source from `contrib/see5-public.tgz` (See5/C5.0 Release 1.17,
  vendored verbatim in `src/thirdparty/rulequest/`) is compiled into the
  binary and `InProcModel` (src/c50_inproc.{h,cpp}) calls its documented
  API (GetNames/GetTree/Classify) directly — the `predict` binary
  segfaulted under some gameplay inputs. The legacy pty-driven `predict`
  path survives behind `AITETRIS_C50_BACKEND=pty`.
- **Wrapper:** `c50.{h,cpp}` — the only file that spawns processes
  (training only, since classification moved in-process); argv-array exec
  only (no shell, no `system()`). API: `train(rows)`,
  `classify(features) -> OH label`, `dumpRules(ostream&)`. Out-of-domain
  discrete feature values are clamped to the model's declared domain before
  classification (the vendored `Error()` exits the process after 10 errors).
- **Features (attributes):** piece, next piece, 10 column-height attributes
  (0–18), total holes, bumpiness — 14 inputs total; exact input/output
  reference for the educational side of the project: `docs/DECISION-TREE.md`;
  full schema and rationale in
  `docs/training-schema.md`. Legacy `.data` files remain loadable (their
  0–15 heights are a subset of 0–18).
- **Class (label):** the move as two digits `OH` — canonical orientation
  (equivalence class per piece: O=1, I/S/Z=2, L/J/T=4 distinct states),
  horizontal = final left-edge column 0–9. Legacy 0–14 horizontal labels are
  clamped to 0–9 on ingest (see `docs/training-schema.md`).
- **Training:** batch retrain from the session CSV on demand (autoplay start, or
  `aitetris session retrain`); no incremental learning (simplicity).
- **Rule dump:** `report` produces a human-readable rules file `rules.txt` per
  session + stdout with `-v`.

## 6. Training-session management

- **Location:** `sessions/` directory in the project root (simple, visible,
  educational; see Q7). Layout:

```
sessions/
  active                     ← one line: name of the active session
  <name>/
    training.csv             ← rows: piece,next,h0..h9,holes,bump,level,orient,hcol,lines
    rules.txt                ← dumped after training (human-readable, via C5.0 `report`)
    top-score                ← historical top autoplay score (one integer)
```

- **Commands:**
  - `aitetris session new <name>` — create empty set, make it active.
  - `aitetris session use <name>` — switch active set.
  - `aitetris session list` — show sets with row counts, historical top
    autoplay score, lines/piece (efficiency), last-modified stamp and
    active marker.
  - `aitetris session delete <name>` — remove a set (refuses if it is the
    active set unless `--force`, in which case active resets to none).
  - `aitetris session retrain <name>` — (re)build `rules.txt` from CSV.
- `train` and `autoplay` accept `--session NAME` to override the active set for
  one run. Missing/empty session ⇒ empty training set ⇒ graceful fallback
  (C5.0 majority class / majority label), not a crash.
- **Golden dataset:** `tools/gen_golden.cpp` (built as `build/gen_golden` by
  both build.sh and CMake) plays complete games headlessly with a greedy
  heuristic (penalises holes/bumpiness/height, rewards line clears) using
  only the public Game API, and records one row per locked piece through the
  normal session mechanism — an instant training set with no human recording.
  Usage: `build/gen_golden [session-name] [target-rows] [seed] [max-games]`
  (defaults: `golden 450 20261225 24`; deterministic per seed, rewritten
  from scratch each run). A generated copy is committed as
  `data/golden-training.csv`; install it with
  `mkdir -p sessions/golden && cp data/golden-training.csv sessions/golden/training.csv`
  (or just run the generator).

## 7. Build spec (CMake)

- `CMakeLists.txt` at repo root; C++17; finds ncurses (`find_package(Curses)`
  or `pkg-config` fallback).
- Targets: `tetris_core` (static lib), `aitetris` (exe), `test_game`,
  `test_c50`, `test_session` (CTest via `add_test`).
- CMake extracts `contrib/C50Demo_linux.tgz` into the build tree at configure
  time and verifies the C5.0 binaries execute; clear error if not (C5.0 is a
  hard runtime dependency, user decision).
- `cmake -B build && cmake --build build && ctest --test-dir build` must work
  on Linux with gcc/clang. Warnings: `-Wall -Wextra` clean for new code.
- Old `src/Makefile` deleted; original sources moved to `legacy/` (not built).
- `.gitignore` for `build/`, `sessions/`, editor files.

## 8. Non-goals

- No GUI/graphics, no sound, no network play.
- No hold piece, ghost piece, or modern mechanics (classic fidelity is the target).
- No reinforcement learning, no neural nets. (C5.0 integration is now a goal,
  not a non-goal — user decision 2026-12-24.)
- No cross-platform (Windows) support requirement; Linux/macOS terminal is fine.
- Performance beyond "playable at level ~9" is irrelevant.

## 9. Open questions (need user/PM decision)

| # | Question | Options | Recommendation |
|---|---|---|---|
| Q1 | Language | C++17 (keep engine concepts) / C99 / Python | **C++17.** Existing engine is C++; CMake requirement implies a compiled language; Python fights CMake. |
| Q2 | Decision-tree engine | (a) implement simple ID3-style tree in-repo / (b) keep C5.0 external binary / (c) Python sklearn | **(a).** The project's stated purpose is demonstrating a decision tree; today the tree code doesn't exist in-repo at all and depends on an external binary. An in-repo ~250-LOC tree is the educational payload. |
| Q3 | Piece set & board | 7 pieces, 10×20 (classic) / keep legacy 5 pieces, 10×15 | **7 pieces, 10×20** per requirement 3. Legacy `.data` files (5 piece types) remain loadable; S/Z simply have no history. |
| Q4 | rotation mapping | A=CW only / A=CW, B=CCW | **A=CW, B=CCW** (documented classic mapping); also accept Up/Z as aliases. Confirm with user if they want strict single-button rotation. |
| Q5 | Speed curve | exact documented frame table / smooth formula (e.g. gravity = (0.8 − level·0.007)/level s) | **Smooth formula, level = lines/10 capped at 15**, unless user wants frame-exact classic table (then we source the documented table and hard-code it). |
| Q6 | Legacy code fate | move to `legacy/` (not built) / delete / keep building | **Move to `legacy/`** for reference; delete committed `.o`/`.tmp` artifacts. |
| Q7 | Session storage | project-local `sessions/` / XDG data dir (`~/.local/share/aitetris`) | **Project-local `sessions/`** — visible, simple, easy to inspect for teaching. |
| Q8 | ncurses availability | assume present / vendor fallback | Assume ncurses is installed (standard on Linux/macOS dev boxes); CMake errors clearly if missing. |

### Decisions (user, 2026-12-24)

Q1: **C++17.** Q2: **keep C5.0 as a hard dependency** (user override of the
recommendation; wrapper modernized, no shell). Q3: **7 pieces, 10×18 board**
(classic per tetris.wiki, not 10×20). Q4: **A=CW, B=CCW** (+ Up/Z aliases).
Q5: **exact frame table** (user wants original speed/fun). Q6: **move to
`legacy/`.** Q7: **project-local `sessions/`.** Q8: assume ncurses.

## 10. First milestone

**M1 = WP1 + WP2 complete:** user can run `./build/aitetris play` and play
Game-Boy-style Tetris (7 pieces, 10×18, gravity, scoring, HUD
SCORE/LEVEL/LINES/NEXT) with
an ncurses UI. Training/autoplay arrive in M2 (WP3–WP5).
## Score History (New Feature)

**User request 2026-12-25**: Track top scores to compare human play vs. autoplay AI training runs.

### Storage
- File: `~/.aitetris/scores.json` (user home directory)
- Format: JSON array of entries, each with score, level, timestamp, player_type, dataset

### When to Save
- Automatically on game-over (every play session)
- Controlled by env var `AITETRIS_NO_SAVE=1` to disable

### Player Type Detection
- **human**: default for interactive play
- **autoplay**: set by AI driver (WP5 future feature)
- **dataset**: optional label from env var `AITETRIS_DATASET=name`

### UI Integration (Future)
- Menu option to view top scores
- Display: rank | score | level | date | player type | dataset

## 11. The MLP autoplay backend (added 2026-12-27)

A hand-written multilayer perceptron sits beside the C4.5 tree as a second
learner, behind the same seam: `RowClassifier::classify()` (`src/classify.h`)
takes the same `FeatureRow` in and returns the same OH class string out.
Game, autoplay, session recording and bench code never know which backend
produced a prediction. Design rationale and history: `docs/nn-plan.md`.

- **Architecture** (`src/net.{h,cpp}`): 26 inputs (one-hot piece 7 +
  one-hot next 7 + heights[10]/20 + holes/10 + bumpiness/20, each clamped
  to [0,1]) → `hidden` tanh units → two softmax heads: orientation (4
  logits, masked per piece to the legal class count: O=1, I/S/Z=2, L/J/T=4)
  and final left-edge column (10 logits). Loss = sum of the two
  cross-entropies. Optimizer: hand-written Adam. No dependencies, no BLAS:
  plain doubles in flat vectors.
- **Defaults**: hidden 32, epochs 20, batch 256, lr 3e-3, seed 20261227,
  10% deterministic held-out validation slice. Overrides: `AITETRIS_NET_*`
  env vars, or the per-session `model.opts` file (env wins; editing
  `model.opts` marks the session's net stale → next run retrains).
- **Artifacts**: `model.net` (plain-text weights, readable like the tree's
  `rules.txt`), `model.train.log` (per-epoch loss curve), `model.opts`.
  A session may hold both models side by side; `--policy tree|net` picks
  the backend, and session top scores are kept per policy (`top-tree`,
  `top-net`, `top-search`). Training is OpenMP-parallel.
- **Measured** (golden, 801K mirrored rows, hidden=128, lr=0.01, 300
  epochs): val_loss 1.349, val orientation acc 71.6%, val hcol acc 75.3%
  — ~75% of tree-level play (session `model.opts` note, 2026-12-28).
