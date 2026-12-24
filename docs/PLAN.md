# AITetris Modernization — PLAN

Ordered work packages. Each WP is independently gateable: it builds, passes its
tests, and has a human-checkable done state. Dependencies are listed per WP.
Milestone M1 = WP1+WP2 (playable ncurses interface — user play-test goal).

Conventions:
- "Coder done" = mechanical acceptance criteria met; "Tester done" = test
  criteria met; reviewer verifies both plus style rules from SPEC §2
  (no `system()`, no `using namespace std` in headers, files readable).
- All new code: C++17, `-Wall -Wextra` clean.

---

## WP1 — `wp-cmake-playable` (M1, first priority)

**Scope.** New CMake build + minimal playable ncurses loop. This WP alone gets
the user a game to play-test: 10×20 board, 7 pieces, gravity, move/rotate/soft
drop, line clears, game over, score/level/lines/NEXT display. GB-exact scoring
and the speed curve are WP2; here any reasonable fixed gravity is fine.

**Files touched (new):** `CMakeLists.txt`, `src/main.cpp`, `src/game.{h,cpp}`,
`src/ui.{h,cpp}`, `tests/test_game.cpp`, `.gitignore`.
**Files touched (moved):** none yet (legacy stays in place until WP6).

**Acceptance criteria (coder):**
- `cmake -B build && cmake --build build` succeeds with gcc and clang, no
  warnings from new code; links ncurses.
- `./build/aitetris play` runs: bordered 10×20 playfield, current piece, NEXT
  box, score/level/lines panel.
- Controls per SPEC §3: Left/Right move, Down soft-drops (+1 pt/row),
  a/Up rotate CW, b/z rotate CCW, p pause, q quit.
- Gravity ticks on a timer; piece locks on landing; full rows clear and shift
  down; game over when a spawn collides; restart on keypress.
- No `system()` calls; no `using namespace std` in headers.

**Acceptance criteria (tester):**
- `tests/test_game.cpp` (CTest) covers: move left/right at walls, rotation
  blocked on collision, soft drop, line clear (1 and 4 rows) shifts correctly,
  game-over detection. `ctest` green.
- Manual script: play 2 minutes, verify no crash on quit/pause/resize.

**Dependencies:** none. **Blocks:** WP2–WP6.

---

## WP2 — `wp-gb-rules` (M1)

**Scope.** Game Boy fidelity pass on the WP1 engine: GB scoring table, level
speed curve, level-up every 10 lines, spawn position, lock behavior, and the
final keymap. Pure gameplay tuning; no new subsystems.

**Files touched:** `src/game.{h,cpp}`, `src/ui.{h,cpp}`, `tests/test_game.cpp`.

**Acceptance criteria (coder):**
- Scoring exactly per SPEC §3: 40/100/300/1200 × (level+1); soft drop 1 pt/row.
- Level = lines/10 (cap per SPEC Q5 answer); gravity interval follows the
  agreed curve; level displayed 2-digit GB-style.
- Pieces spawn top-center; game over iff spawn collides.
- Keymap matches SPEC §3 including aliases.

**Acceptance criteria (tester):**
- Unit tests: score table for 1–4 lines at levels 0 and 9; level-up at 10 lines;
  gravity interval monotonic in level.
- Manual: play-test feels GB-like (user confirms — this is the M1 gate).

**Dependencies:** WP1. **Blocks:** WP4.

---

## WP3 — `wp-dtree` (M2)

**Scope.** The educational core: self-contained ID3-style decision tree in
`src/dtree.{h,cpp}`. Train from CSV (SPEC §5 schema: piece + 10 bucketed column
heights → class `OH`), classify, dump human-readable tree. Replaces the C5.0
shell-out. No UI wiring yet.

**Files touched (new):** `src/dtree.{h,cpp}`, `tests/test_dtree.cpp`;
`CMakeLists.txt` (add lib sources + test).

**Acceptance criteria (coder):**
- API: `train(rows)`, `classify(features) -> label`, `printTree(ostream&)`.
- Loads legacy-format CSV rows (compatible with existing `src/*.data` files
  after column mapping); ignores/handles unknown piece types gracefully.
- Tree dump is indented text a student can read; committed example in
  `docs/example-tree.txt` produced from `src/middle.data`.
- No dynamic polymorphism, no templates; target ≤ 300 LOC.

**Acceptance criteria (tester):**
- Unit tests: learns AND-of-two-thresholds from toy data (100% train accuracy);
  majority-class prediction on empty training set; classify matches manual
  tree walk; dump round-trips (re-parse dump → same predictions).
- Loads one legacy `src/*.data` file without error.

**Dependencies:** none (can run parallel to WP1/WP2). **Blocks:** WP4, WP5.

---

## WP4 — `wp-training-sessions` (M2)

**Scope.** Training mode + on-disk session management (SPEC §4.2, §6):
`aitetris train` records one row per locked piece into the active session;
`aitetris session new|use|list|delete|retrain`.

**Files touched (new):** `src/session.{h,cpp}`, `src/features.{h,cpp}`,
`tests/test_session.cpp`; `src/main.cpp` (subcommand dispatch);
`CMakeLists.txt`.

**Acceptance criteria (coder):**
- `aitetris train` plays the WP1/WP2 game; each lock appends
  `piece,col0..col9,orientation,horizontal` to `sessions/<active>/training.csv`.
- Session commands behave per SPEC §6, including delete-of-active handling and
  clear error when no active session exists.
- `session list` shows row counts and active marker.
- Horizontal feature clamped to 0–9 (fixes legacy bug, SPEC §5).

**Acceptance criteria (tester):**
- Unit tests: new/use/list/delete round-trip; CSV append is atomic-enough
  (no corruption on interrupted write); features match a hand-computed board.
- Manual: train 20 pieces → CSV has 20 well-formed rows; delete set → gone.

**Dependencies:** WP1 (game loop), WP2 (final rules), WP3 (schema defined).
**Blocks:** WP5.

---## WP5 — `wp-autoplay` (M2)

**Scope.** `aitetris autoplay [--session NAME]`: train the tree from the
session CSV at startup, then let it play. `-v` prints the tree path per move
(educational). Handles empty/short training sets gracefully.

**Files touched:** `src/main.cpp`, `src/dtree.{h,cpp}` (if dump/verbose needs
it), `src/ui.{h,cpp}` (display predicted move).

**Acceptance criteria (coder):**
- Autoplay runs indefinitely without user input; score/level update; game over
  restarts and re-queries the tree.
- With a session containing ≥ 200 diverse rows, autoplay survives visibly
  longer than random play (sanity check, not a hard benchmark).
- `-v` prints one tree path per piece in readable form.
- Empty session ⇒ majority-class fallback, no crash, clear message.

**Acceptance criteria (tester):**
- Integration test (scripted, piped input or headless mode flag): autoplay 500
  pieces, exits cleanly, CSV/tree files consistent.
- Manual: user watches autoplay improve after retraining on a fresh session.

**Dependencies:** WP3, WP4. **Blocks:** WP6.

---

## WP6 — `wp-polish` (M3)

**Scope.** Project hygiene and docs: move 2002 sources to `legacy/` (not
built), delete committed `.o`/`.tmp`/`.tree` artifacts, rewrite root
`README.md` (build, run modes, session management, how the tree works,
controls), keep `COPYING` (GPL v2) + add `docs/` notes, final `.gitignore`,
remove `src/Makefile`, `src/resetdata.sh` (superseded by session commands).

**Files touched:** repo layout; `README.md` (new), `docs/*`; deletions per
scope.

**Acceptance criteria (coder):**
- Fresh clone: `cmake -B build && cmake --build build && ctest` green;
  `legacy/` excluded from build.
- README documents all three modes, session commands, controls, and a
  5-minute "watch the tree learn" walkthrough.
- No committed build artifacts; `git status` clean after a build.

**Acceptance criteria (tester):**
- Clean-clone build + test pass on a fresh directory.
- README walkthrough executed end-to-end by reviewer.

**Dependencies:** WP1–WP5.

---

## Milestones

- **M1 (play-test gate):** WP1, WP2 — user plays Game-Boy-style Tetris.
- **M2:** WP3, WP4, WP5 — train a session, watch the tree autoplay.
- **M3:** WP6 — professional layout and docs.

## Risks / notes

- WP3 is dependency-free and can start immediately in parallel with WP1.
- Q4/Q5 in SPEC (rotation mapping, speed curve) must be answered before WP2
  closes; WP1 can proceed with placeholders.
- Legacy `.data` compatibility (Q2/Q3) is best-effort: schema is loadable, but
  legacy data used a 0–14 horizontal bug; we clamp, not migrate.