# AGENTS.md — aitetris conventions

Rules for agents (coder/reviewer/tester) working in this repo.

- C++ style: **Allman braces** — opening and closing braces each on
  their own line, matching the 2002 originals in the git history. 2-space indent.
- Blank line after every closer-only line (the original author's habit,
  visible throughout the 2002 sources in the git history), except packed closer
  runs and `else`/`case`/`default` continuations. Enforce with
  `scripts/reformat_blank_after_closer.py` (idempotent, insertion-only).
- The 2002 game code lives only in git history; do not re-add it to the
  tree.
- `src/game.{h,cpp}`: pure game logic, no I/O. `src/ui.cpp`: the only
  file that includes ncurses.
- Board rendering: each game cell occupies **two terminal columns**
  (doubled U+2588 glyph); playfield interior is 20 columns wide, right
  panel starts at column 23.
- Tests: `ctest` (Catch2, `tests/test_game.cpp`) and
  `tests/e2e_pty.py` (PTY harness; forces `LC_ALL=C` internally —
  do not remove, the byte-per-cell emulator needs single-byte ACS).
- Commits: one-line summary, blank line, concise description. No
  `Co-authored-by` trailers.