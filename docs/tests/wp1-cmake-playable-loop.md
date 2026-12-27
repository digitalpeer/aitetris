# WP1 gate record — wp1-cmake-playable-loop

Merged to master as 8261800 (--no-ff, branch commits 5efabd6, d74c899, 5119fcb).

## Reviewer gate — VERDICT: APPROVED
- C++17, no exceptions-as-control-flow, no templates, no `using namespace std`
  in headers, no system(): grep-verified.
- classic rules hand-verified against SPEC §3: 10x18 board, 7 pieces, gravity table
  exact, scoring {0,40,100,300,1200}x(level+1) applied before level-up, clamp
  999999, level = start + lines/10 cap 20.
- Only ui.cpp includes ncurses; game.* I/O-free. Legacy moved not deleted.
- Low findings deferred to WP2/WP6: ncurses include dirs not propagated in
  CMakeLists; Esc/q quit lacks confirm; game-over restart swallows quit key.

## Tester gate — VERDICT: PASS
- gcc 13.3 and clang-18 18.1: zero -Wall -Wextra warnings, ctest green on both.
- Mutation-verified the scoring-ordering pin (mutant -> test_game exit 1),
  committed by tester as 5119fcb.
- Playable check: both binaries run ncurses under pty, clean exit on q.
- Host note: clang-18 needs -isystem/-L flags on this host (libstdc++-13 vs
  GCC-14 toolchain dir packaging gap); project files kept compiler-agnostic.

## PM deterministic check
- master after merge: cmake gcc build 0 warnings, ctest 1/1 passed.
