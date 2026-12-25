Work package 'wp5-autoplay' on branch 'subharness/wp5-autoplay'. Implement this brief in this worktree only; do not merge or integrate to the main branch.

Brief: Implement WP5 per docs/PLAN.md section "WP5 — wp-autoplay" (authoritative scope) plus docs/SPEC.md section 4 (run modes) and section 5 (decision-tree pipeline), docs/training-schema.md, and AGENTS.md conventions. WP3 (src/c50 wrapper) and WP4 (sessions) are already merged on master — build on them, do not duplicate.

Scope:
1. `aitetris autoplay [--session NAME]`: at startup train the C5.0 model from the session CSV (via the WP3 wrapper), then let the model play indefinitely without user input; score/level update normally; on game over restart and re-query the model.
2. `-v` dumps the C5.0 rule report in human-readable form (educational).
3. Empty/short/missing training set: graceful majority-class fallback, no crash, clear on-screen message.
4. UI: show the model's predicted placement subtly and consistently with the monochrome LCD look (docs/ux-feedback.md round 3 — no new colors on the board).

Acceptance criteria: per PLAN.md WP5 (coder + tester sections). Integration test: scripted/headless autoplay of >=500 pieces exits cleanly with consistent CSV/tree artifacts.

Hard constraints: zero warnings under g++ AND clang++-18 (clang flags: -DCMAKE_EXE_LINKER_FLAGS=-L/usr/lib/gcc/x86_64-linux-gnu/13 -DCMAKE_CXX_FLAGS="-I/usr/include/c++/13 -I/usr/include/x86_64-linux-gnu/c++/13"); ctest green; tests/e2e_pty.py green; Allman braces; 2-space indent; no Co-authored-by commit trailers; no system(); argv-array exec only; never commit extracted C5.0 binaries.

WORK DISCIPLINE: commit working code early and often — a committed half-done state beats an uncommitted perfect one. Commit your changes in the worktree before reporting; finish with a criterion -> evidence mapping for every acceptance criterion.
