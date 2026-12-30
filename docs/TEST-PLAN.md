# TEST-PLAN — aitetris

Pass bar for every WP gate: clean build with zero -Wall -Wextra warnings on
both gcc and clang-18, ctest green on both, and every acceptance criterion
backed by a command + observed result in docs/tests/<wp-id>.md.

## Harness

- Unit tests: `tests/test_*.cpp` — game logic (pure, no ncurses), C4.5 glue
  + tree reader, MLP net, session storage, score history, audio contract,
  mirror augmentation — run via ctest. One command per compiler:
  - gcc:   `/home/dp/.local/bin/cmake -B build-gcc -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ && /home/dp/.local/bin/cmake --build build-gcc && (cd build-gcc && /home/dp/.local/bin/ctest --output-on-failure)`
  - clang: `/home/dp/.local/bin/cmake -B build-clang -DCMAKE_C_COMPILER=clang-18 -DCMAKE_CXX_COMPILER=clang++-18 -DCMAKE_CXX_FLAGS="-isystem/usr/include/c++/13 -isystem/usr/include/x86_64-linux-gnu/c++/13" -DCMAKE_EXE_LINKER_FLAGS="-L/usr/lib/gcc/x86_64-linux-gnu/13" && /home/dp/.local/bin/cmake --build build-clang && (cd build-clang && /home/dp/.local/bin/ctest --output-on-failure)`
- E2E (ncurses UI, real binary under a pty): `python3 tests/e2e_pty.py <binary>`.
  The harness emulates enough of a terminal to assert on what the player sees
  (LEVEL panel, QUIT? prompt, GAME OVER) and drives real key input.
- Mutation gate: sed-mutate one rule constant/clamp at a time, rebuild, require
  test_game to fail (mutant killed). Run by the tester per WP; results recorded
  in the WP report.

## Per-WP criteria

### wp1-cmake-playable-loop (merged, 8261800)
See docs/tests/wp1-cmake-playable-loop.md. Baseline: master f26e599.

### wp2-rules
| Criterion | How tested |
|---|---|
| Soft drop +1/row, clamp 999999 | testScoring, testScoreCap (unit); mutation: score cap, soft-drop +1 |
| Start level 0-9 via CLI | testStartLevelClamp (unit); E2E: `play 9` shows LEVEL 9, `play 15` clamps to 9, `play abc` errors exit 1 |
| Level = start + lines/10, cap 20 | testScoring (10 lines -> level 1), testStartLevelClamp (120 lines from 9 -> 20); mutation: level cap |
| Exact classic gravity table | testGravityTable pins all 21 values + monotonicity; testGravityTiming checks 53 and 3 frames/row; mutation: table 53->50 |
| Score table {0,40,100,300,1200}x(level+1) at levels 0/9 | testScoreTable; mutation: 40->41 |
| Final keymap (h/l/arrows, j/Down, a/Up CW, b/z CCW, p pause, q/Esc quit-confirm) | code review of ui.cpp handleKey; E2E: p pause, q/Esc quit-confirm, j soft drop |
| Game-over restart keeps start level; q/Esc quits | E2E: top-out at level 9, restart keeps LEVEL 9, q at game-over exits 0 |
| Zero -Wall -Wextra warnings | grep build logs on both compilers |
