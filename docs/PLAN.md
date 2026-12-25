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
the user a game to play-test: 10×18 board, 7 pieces, gravity, move/rotate/soft
drop, line clears, game over, score/level/lines/NEXT display. GB-exact scoring
and the speed curve are WP2; here any reasonable fixed gravity is fine.

**Files touched (new):** `CMakeLists.txt`, `src/main.cpp`, `src/game.{h,cpp}`,
`src/ui.{h,cpp}`, `tests/test_game.cpp`, `.gitignore`.
**Files touched (moved):** none yet (legacy stays in place until WP6).

**Acceptance criteria (coder):**
- `cmake -B build && cmake --build build` succeeds with gcc and clang, no
  warnings from new code; links ncurses.
- `./build/aitetris play` runs: bordered 10×18 playfield, current piece, right
  panel top→bottom SCORE / LEVEL / LINES / NEXT boxes (GB layout per
  reference screenshot).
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
- Level starts at player-chosen 0–9; level up every 10 lines; cap 20. Gravity
  interval uses the exact GB frame table (SPEC §3). Score clamped at 999,999.
- Pieces spawn top-center; game over iff spawn collides.
- Keymap matches SPEC §3 including aliases.

**Acceptance criteria (tester):**
- Unit tests: score table for 1–4 lines at levels 0 and 9; level-up at 10 lines;
  gravity interval monotonic in level.
- Manual: play-test feels GB-like (user confirms — this is the M1 gate).

**Dependencies:** WP1. **Blocks:** WP4.

---

## WP3 — `wp-c50-integration` (M2)

**Scope.** C5.0 as a clean hard dependency (user decision 2026-12-24): CMake
extracts `contrib/C50Demo_linux.tgz` into the build tree and verifies the
binaries run; new `src/c50.{h,cpp}` wrapper spawns `c5.0demo`/`predict`/`report`
via argv arrays (no shell, no `system()`). Pipeline: session CSV → C5.0
`.data`+`.names` → `c5.0demo` → model; classify via `predict`; human-readable
rules via `report` → `rules.txt`. Fixes the legacy horizontal 0–14 label bug by
clamping to 0–9 on ingest. No UI wiring yet.

**Files touched (new):** `src/c50.{h,cpp}`, `tests/test_c50.cpp`;
`CMakeLists.txt` (lib sources, test, tarball extraction + binary check).

**Acceptance criteria (coder):**
- `cmake` fails with a clear message if the C5.0 binaries don't execute.
- API: `train(rows)` writes session `.data`/`.names` + model; `classify(features)`
  returns the `OH` label; `dumpRules(ostream&)` captures `report` output.
- Legacy `src/*.data` files load through the same CSV path without error.
- Horizontal feature clamped to 0–9; no `system()`; argv-array exec only.

**Acceptance criteria (tester):**
- Unit tests: train on toy data → classify matches the trained model; empty
  training set → graceful majority-class fallback, no crash; rules dump is
  human-readable.
- One legacy `src/middle.data` file trains + classifies without error.

**Dependencies:** none (can run parallel to WP1). **Blocks:** WP4, WP5.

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

**Scope.** `aitetris autoplay [--session NAME]`: train the C5.0 model from the
session CSV at startup, then let it play. `-v` dumps the C5.0 rule report
(educational). Handles empty/short training sets gracefully.

**Files touched:** `src/main.cpp`, `src/c50.{h,cpp}` (if dump/verbose needs
it), `src/ui.{h,cpp}` (display predicted move).

**Acceptance criteria (coder):**
- Autoplay runs indefinitely without user input; score/level update; game over
  restarts and re-queries the model.
- With a session containing ≥ 200 diverse rows, autoplay survives visibly
  longer than random play (sanity check, not a hard benchmark).
- `-v` prints the C5.0 rule report in readable form.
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
- README documents all three modes, session commands, controls, the C5.0 hard
  dependency (extraction + proprietary EULA note), and a 5-minute "watch the
  model learn" walkthrough.
- No committed build artifacts; `git status` clean after a build.

**Acceptance criteria (tester):**
- Clean-clone build + test pass on a fresh directory.
- README walkthrough executed end-to-end by reviewer.

**Dependencies:** WP1–WP5.

---

---

## WP7 — `wp-gb-shell` (M2, user request 2026-12-24/25)

**Scope.** Startup shell + GB-mimic menu: bare `aitetris` (no CLI args)
shows a Game Boy-style mode-select menu (mimic docs/refs screenshots;
monochrome LCD greenish-grey palette per ux-feedback round 3 — color only
for extra stats), with session-management screen(s) (list/new/use/delete/
retrain, wrapping WP4 commands) and a Start action that enters the game.
CLI parameters (`play`, `autoplay`, `session …`) bypass the menu. Mouse
click on menu items best-effort; keyboard always works.

**Files touched (new):** `src/shell.{h,cpp}`; `src/main.cpp` (no-arg
dispatch); `src/ui.{h,cpp}` (shared palette); tests.

**Acceptance criteria (coder):**
- Bare `aitetris` shows the menu; mode select + session screens navigate
  (arrows/Enter, mouse click best-effort); Start enters play; quit exits.
- Menu look matches the GB reference screenshots (monochrome LCD tint),
  consistent with the ui-polish board look.
- All CLI subcommands still work as direct modes (no menu).

**Acceptance criteria (tester):**
- e2e_pty: bare startup → menu → keyboard nav → game starts; existing
  tests green; zero warnings under both compilers.

**Dependencies:** WP4, WP5, ui-polish branch merged. **Blocks:** nothing.

---

## Milestones

- **M1 (play-test gate):** WP1, WP2 — user plays Game-Boy-style Tetris.
- **M2:** WP3, WP4, WP5, WP7 — train a session, watch the tree autoplay, GB menu shell.
- **M3:** WP6 — professional layout and docs.

## Risks / notes

- All SPEC §9 questions are DECIDED (2026-12-24): see SPEC §9 "Decisions".
- C5.0 binaries are 32-bit static ELF; verified to run on dp9 (x86_64). They
  are proprietary: never commit extracted binaries; CMake extracts from the
  in-repo tarball at configure time.
- Legacy `.data` compatibility is best-effort: schema is loadable, but old
  class labels (0–14) are clamped to 0–9 on ingest.
  legacy data used a 0–14 horizontal bug; we clamp, not migrate.