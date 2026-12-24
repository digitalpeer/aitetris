# WP2 gate record — wp2-gb-rules

Branch subharness/wp2-gb-rules, base master f26e599. WP2 commit under test:
22a2167 "WP2: Game Boy fidelity rules — scoring table, gravity curve, start
level, final keymap".

## Environment
- gcc (Ubuntu 13.3.0-6ubuntu2~24.04.2) 13.3.0; Ubuntu clang 18.1.3;
  cmake 4.5.1 (/home/dp/.local/bin/cmake); python3 pty harness.
- clang-18 needs -DCMAKE_CXX_FLAGS="-isystem/usr/include/c++/13
  -isystem/usr/include/x86_64-linux-gnu/c++/13"
  -DCMAKE_EXE_LINKER_FLAGS="-L/usr/lib/gcc/x86_64-linux-gnu/13" on this host
  (same toolchain-dir packaging gap noted in the WP1 record).

## Criterion → result
| Criterion | Evidence | Result |
|---|---|---|
| Clean build, zero -Wall -Wextra warnings | fresh cmake builds, `grep -ci warning` on both build logs = 0 | PASS |
| ctest green, gcc | build-gcc ctest: 1/1 test_game Passed | PASS |
| ctest green, clang-18 | build-clang ctest: 1/1 test_game Passed | PASS |
| Score table {0,40,100,300,1200}x(level+1) at levels 0/9 | testScoreTable pins all 4 clears at both start levels; mutation 40->41 killed | PASS |
| Soft drop +1/row | testLineClear (56 = 40+16), testScoring (416 = 400+16); mutation addScore(1)->addScore(0) killed | PASS |
| Score clamp 999999 | testScoreCap; mutation clamp removed killed | PASS |
| Level = start + lines/10, cap 20 | testScoring (10 lines -> 1), testStartLevelClamp (120 lines from 9 -> 20); mutation cap removed killed | PASS |
| Start level 0-9 clamp | testStartLevelClamp (-3/0/9/15/99); mutation clamp removed killed; E2E `play 15` shows LEVEL 9 | PASS |
| Exact gravity table (53..3) + monotonicity | testGravityTable pins all 21 values + non-increasing; testGravityTiming (53 and 3 frames/row); mutation 53->50 killed | PASS |
| CLI start level end-to-end | E2E pty: `play 9` -> LEVEL 9, exit 0 on q,y; `play 15` -> LEVEL 9; `play abc` -> error, exit 1 | PASS |
| Final keymap | ui.cpp handleKey reviewed (h/l/arrows move, j/Down soft drop, a/Up CW, b/z CCW, p pause, q/Esc quit-confirm); E2E exercises j, p, q, Esc | PASS |
| Quit-confirm | E2E: q shows QUIT? (y/n), n cancels, Esc prompts, y quits, exit 0 | PASS |
| Game-over restart keeps start level; q/Esc quits | E2E: soft-drop top-out at level 9 -> GAME OVER; q exits 0; space restarts with LEVEL still 9; q,y exits 0 | PASS |

## Mutation gate (gcc build)
All 6 mutants killed by test_game: score table 40->41, gravity 53->50,
start clamp removed, level cap removed, score cap removed, soft-drop +1
removed.

## Defects found and fixed by tester
- tests/test_game.cpp level-cap pin was vacuous: start 9 + 110 lines gives
  level 20 even with the cap removed (9 + 11 = 20), so the "level cap
  removed" mutant survived. Fixed to 120 lines (9 + 12 = 21 -> clamped 20);
  mutant now killed. Committed by tester.
- No production defects found: all WP2 acceptance criteria verified against
  the artifact.

## E2E harness
tests/e2e_pty.py (added by tester): drives the real ncurses binary under a
pty with a minimal terminal emulator; 11 checks per binary, all pass on both
gcc and clang builds.

## Tester gate — VERDICT: PASS

## PM post-merge verification (master ff7a604+)
- gcc build 0 warnings, ctest 1/1 green; tests/e2e_pty.py 12/12 PASS on master build.
- M1 play-test gate: pending user play-test.
