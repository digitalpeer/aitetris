Work package 'wp4-sessions' on branch 'subharness/wp4-sessions'. Implement this brief in this worktree only; do not merge or integrate to the main branch.

Brief: Implement WP4 per docs/PLAN.md section "WP4 — wp-training-sessions" (authoritative scope) plus docs/SPEC.md section 4 (run modes) and section 6 (training-session management), docs/training-schema.md (label/feature decisions), and AGENTS.md conventions.

Scope:
1. `aitetris train` — a play mode that records one row per locked piece into sessions/<active>/training.csv (columns per docs/training-schema.md; horizontal clamped 0-9 on ingest).
2. `aitetris session new|use|list|delete|retrain` per SPEC section 6: new creates+activates; use switches active; list shows row counts + active marker; delete removes (handle delete-of-active); retrain triggers the C5.0 retrain path from the active session CSV (WP3 wrapper). Clear error when no active session exists.
3. New src/session.{h,cpp} + src/features.{h,cpp}; main.cpp subcommand dispatch; CMakeLists.txt wiring; tests/test_session.cpp.

Acceptance criteria: per PLAN.md WP4 (coder + tester sections). Features must match a hand-computed board (tester). CSV append must not corrupt on interrupted write.

Hard constraints: zero warnings under g++ AND clang++-18 (clang flags: -DCMAKE_EXE_LINKER_FLAGS=-L/usr/lib/gcc/x86_64-linux-gnu/13 -DCMAKE_CXX_FLAGS="-I/usr/include/c++/13 -I/usr/include/x86_64-linux-gnu/c++/13"); ctest green; tests/e2e_pty.py green; Allman braces; 2-space indent; no Co-authored-by commit trailers; existing `play [level]` contract unchanged; no system(); argv-array exec only.

WORK DISCIPLINE: commit working code early and often — a committed half-done state beats an uncommitted perfect one. Commit your changes in the worktree before reporting; finish with a criterion -> evidence mapping for every acceptance criterion.
