# AITetris Modernization — SPEC

Status: draft v1 (Spec & Planner). Requirements source: user delegation prompt,
2024. Educational goal preserved: this project demonstrates how a decision tree
is trained from gameplay data and then used to play Tetris.

---

## 1. Current state (audit)

### 1.1 What the project is

"AITetris 1.0" (c. 2002, Josh Henderson / digitalpeer), GPL v2 (`COPYING`,
per-file headers). A C++ program that plays Tetris and learns which moves to
make by training a decision tree — but the tree training itself is delegated to
an **external proprietary binary** (C5.0/See5 from RuleQuest), shipped only as
tarballs in `contrib/`. The program itself contains no decision-tree code.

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
  - `contrib/` — tarballs of C5.0 demo, C4.5, See5 (proprietary binaries).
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

### 1.4 Gameplay as it exists (vs. Game Boy Tetris)

| Aspect | Current | Game Boy Tetris (1989) |
|---|---|---|
| Playfield | 10×15 (`tboard.h:39`) | 10×20 |
| Pieces | 5 (O, J, L, I, T) | 7 (all tetrominoes) |
| Gravity | none — piece slams to bottom every turn (`settleBoard`) | timed gravity, speed curve by level |
| Input | typed numbers ("orientation 0-3", "horizontal 0-14") | D-pad + A/B buttons |
| Scoring | none (line count only) | 40/100/300/1200 × (level+1) |
| Levels/speed | none | level up every 10 lines |
| Next piece | none shown | shown in side box |
| Hold | none | none in original GB (hold is a later addition) |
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
The educational payload is the decision tree — it must be visible, simple, and
in *this* repo, not hidden behind a proprietary binary.

```
CMakeLists.txt
src/
  main.cpp            — arg parsing, mode dispatch (play | train | autoplay | session …)
  game.h/.cpp         — board, pieces, gravity, scoring, levels (no I/O)
  ui.h/.cpp           — ncurses rendering + input mapping (only file that includes ncurses)
  dtree.h/.cpp        — the decision tree: train, classify, print-as-text (the teaching artifact)
  session.h/.cpp      — training-session management on disk
  features.h/.cpp     — board → feature vector (column heights)
tests/
  test_game.cpp        — CTest: movement, rotation, line clears, scoring, gravity timing
  test_dtree.cpp       — CTest: train on toy data, classify, dump tree
  test_session.cpp     — CTest: new/switch/delete sessions
docs/
  SPEC.md, PLAN.md, README.md (root README rewritten)
sessions/              — created at runtime; one directory per training set (see §6)
legacy/                — original 2002 sources moved here for reference, not built
```

- Language: **C++17** (keeps existing engine concepts, CMake-friendly, no new
  language to learn). See Open Questions Q1.
- One static library `tetris_core` (game, dtree, session, features) + one
  executable `aitetris` (main, ui) + CTest tests. No other targets.
- No exceptions-as-control-flow, no templates, no `using namespace std` in
  headers, no `system()` anywhere.

## 3. Gameplay spec (Game Boy fidelity)

- **Playfield:** 10 wide × 20 tall. Pieces spawn at top center; game over when a
  new piece cannot be placed.
- **Pieces:** all 7 tetrominoes (I, O, T, S, Z, J, L), random uniform choice
  (GB used a simple PRNG, not 7-bag; uniform random is fine and simpler).
- **Controls (ncurses keymap, GB mapping):**
  - Left / Right arrows (also `h`/`l`): move piece one column.
  - Down arrow (also `j`): soft drop one row (+1 point per row, GB rule).
  - `a` or Up arrow: rotate clockwise (GB **A** button).
  - `b` or `z`: rotate counter-clockwise (GB **B** button). *See Q4.*
  - `p`: pause. `q` / Esc: quit (confirm in play mode).
  - No wall kicks (GB had none); rotation fails if it would overlap.
- **Gravity:** piece falls one row per gravity tick; tick interval from the GB
  speed curve, level = lines_cleared / 10 (capped, see Q5). Soft drop is
  instant-per-keypress, not a separate timer.
- **Scoring (GB table):** 1 line = 40×(level+1), 2 = 100×(level+1),
  3 = 300×(level+1), 4 = 1200×(level+1); soft drop = 1 point/row.
- **Display:** left panel: score, level, lines; right panel: NEXT piece box;
  playfield bordered. Text UI only, ncurses, no color required (color optional).
- **Non-goal:** hold piece (original GB Tetris has none), ghost piece, DAS/ARR,
  music, networked play.

## 4. Run modes

Single binary, subcommand as first argument:

1. `aitetris play` — human play, GB rules above. Uses the **active training
   session** for data collection only when in `train` mode; `play` never writes
   training data.
2. `aitetris train [--session NAME]` — human plays (same UI/rules); after each
   piece locks, one row is appended to the active session's data file:
   `piece, col0..col9, orientation, horizontal` (see §5). This is the
   "learn by watching" mode (legacy `watchMode`).
3. `aitetris autoplay [--session NAME]` — the decision tree plays. Per piece:
   compute features → classify → apply rotation+shift → lock. Display the tree's
   predicted move and (optionally, `-v`) the path through the tree so the
   educational value is visible.

Legacy modes `w`/`c` from the 2002 CLI map to `train` and (approximately)
`autoplay`; the critic-mode brute-force fallback is dropped (non-goal).

## 5. Decision tree spec (the educational core)

- **Implementation:** a single, self-contained ID3-style decision tree in
  `dtree.{h,cpp}` (~200–300 LOC target). Trains on CSV rows; classifies by
  walking the tree; prints the tree as indented text (`printTree`) so a student
  can read it. Replaces the C5.0 shell-out entirely. *See Q2.*
- **Features (attributes):** piece type (7 discrete values) + 10 column-height
  attributes, each bucketed to 0–15 (discrete), matching the legacy `.names`
  schema so old `.data` files remain loadable.
- **Class (label):** the move as two digits `OH` — orientation 0–3, horizontal
  0–9 (column of the piece's left edge). This fixes the legacy 0–14 bug by
  clamping/documenting horizontal to 0–9 (10 columns of spawn positions is
  enough for a 4-wide piece on a 10-wide board).
- **Training:** batch retrain from the session CSV on demand (autoplay start, or
  `aitetris session retrain`); no incremental learning (simplicity).
- **Tree dump:** human-readable text file `tree.txt` per session + stdout with
  `-v`.

## 6. Training-session management

- **Location:** `sessions/` directory in the project root (simple, visible,
  educational; see Q7). Layout:

```
sessions/
  active                     ← one line: name of the active session
  <name>/
    training.csv             ← rows: piece,col0,...,col9,orientation,horizontal
    tree.txt                 ← dumped after training (human-readable)
```

- **Commands:**
  - `aitetris session new <name>` — create empty set, make it active.
  - `aitetris session use <name>` — switch active set.
  - `aitetris session list` — show sets with row counts and active marker.
  - `aitetris session delete <name>` — remove a set (refuses if it is the
    active set unless `--force`, in which case active resets to none).
  - `aitetris session retrain <name>` — (re)build `tree.txt` from CSV.
- `train` and `autoplay` accept `--session NAME` to override the active set for
  one run. Missing/empty session ⇒ empty training set ⇒ tree predicts majority
  class (must be handled gracefully, not crash).

## 7. Build spec (CMake)

- `CMakeLists.txt` at repo root; C++17; finds ncurses (`find_package(Curses)`
  or `pkg-config` fallback).
- Targets: `tetris_core` (static lib), `aitetris` (exe), `test_game`,
  `test_dtree`, `test_session` (CTest via `add_test`).
- `cmake -B build && cmake --build build && ctest --test-dir build` must work
  on Linux with gcc/clang. Warnings: `-Wall -Wextra` clean for new code.
- Old `src/Makefile` deleted; original sources moved to `legacy/` (not built).
- `.gitignore` for `build/`, `sessions/`, editor files.

## 8. Non-goals

- No GUI/graphics, no sound, no network play.
- No hold piece, ghost piece, or modern mechanics (GB fidelity is the target).
- No reinforcement learning, no neural nets, no C4.5/C5.0 integration.
- No cross-platform (Windows) support requirement; Linux/macOS terminal is fine.
- Performance beyond "playable at level ~9" is irrelevant.

## 9. Open questions (need user/PM decision)

| # | Question | Options | Recommendation |
|---|---|---|---|
| Q1 | Language | C++17 (keep engine concepts) / C99 / Python | **C++17.** Existing engine is C++; CMake requirement implies a compiled language; Python fights CMake. |
| Q2 | Decision-tree engine | (a) implement simple ID3-style tree in-repo / (b) keep C5.0 external binary / (c) Python sklearn | **(a).** The project's stated purpose is demonstrating a decision tree; today the tree code doesn't exist in-repo at all and depends on a proprietary binary. An in-repo ~250-LOC tree is the educational payload. |
| Q3 | Piece set & board | 7 pieces, 10×20 (GB-accurate) / keep legacy 5 pieces, 10×15 | **7 pieces, 10×20** per requirement 3. Legacy `.data` files (5 piece types) remain loadable; S/Z simply have no history. |
| Q4 | GB rotation mapping | A=CW only / A=CW, B=CCW | **A=CW, B=CCW** (documented GB mapping); also accept Up/Z as aliases. Confirm with user if they want strict single-button rotation. |
| Q5 | Speed curve | exact documented GB frame table / smooth formula (e.g. gravity = (0.8 − level·0.007)/level s) | **Smooth formula, level = lines/10 capped at 15**, unless user wants frame-exact GB table (then we source the documented table and hard-code it). |
| Q6 | Legacy code fate | move to `legacy/` (not built) / delete / keep building | **Move to `legacy/`** for reference; delete committed `.o`/`.tmp` artifacts. |
| Q7 | Session storage | project-local `sessions/` / XDG data dir (`~/.local/share/aitetris`) | **Project-local `sessions/`** — visible, simple, easy to inspect for teaching. |
| Q8 | ncurses availability | assume present / vendor fallback | Assume ncurses is installed (standard on Linux/macOS dev boxes); CMake errors clearly if missing. |

## 10. First milestone

**M1 = WP1 + WP2 complete:** user can run `./build/aitetris play` and play
Game-Boy-style Tetris (7 pieces, 10×20, gravity, scoring, next-piece box) with
an ncurses UI. Training/autoplay arrive in M2 (WP3–WP5).