Work package 'wp7-gb-shell' on branch 'subharness/wp7-gb-shell'. Implement this brief in this worktree only; do not merge or integrate to the main branch.

Brief: Implement the GB startup shell (user request, 2026-12-24/25; tracked as WP7 in docs/PLAN.md): a Game Boy-mimicking menu system that is the default entry point. Read docs/ux-feedback.md (round 3 = authoritative color direction: monochrome LCD greenish-grey for all original-UI elements; color ONLY for extra stats), docs/refs/ (gb-01.png, gb-12.png, gb-layout.md, gameboy-front.png — mimic these screenshots), docs/SPEC.md section 4, and AGENTS.md conventions. WP4 (session commands) and WP5 (autoplay) are merged on master — the menu wraps them, it does not reimplement them.

Scope:
1. Default entry: bare `aitetris` (no arguments) opens a GB-style mode-select menu screen. Mimic the reference screenshots: monochrome LCD palette (greenish-grey tint), blocky GB-feel typography/boxes, consistent with the merged ui-polish board look.
2. Menu entries (at minimum): NEW GAME (human play; start level 0-9 selectable per GB convention, default 0), AI GAME (decision-tree autoplay via WP5), SESSIONS (opens session-management screen(s): list sessions with row counts + active marker; new/use/delete/retrain actions — wrapping the WP4 commands; one or two screens as the user asked), and a quit/exit entry.
3. "Start" action: selecting NEW GAME or AI GAME enters the game. Support mouse clicks on menu items when the terminal/ncurses allows (mousemask; best-effort, graceful fallback); keyboard navigation (arrows + Enter/A/B or q) must always work.
4. CLI bypass (user requirement): command-line parameters select the mode directly and skip the menu — existing subcommands `play [level]`, `autoplay`, `session ...` keep working exactly as before.
5. New src/shell.{h,cpp} for menu screens; main.cpp no-arg dispatch; shared palette helpers in ui.{h,cpp} so menu and board stay consistent.

Hard constraints: zero warnings under g++ AND clang++-18 (clang flags: -DCMAKE_EXE_LINKER_FLAGS=-L/usr/lib/gcc/x86_64-linux-gnu/13 -DCMAKE_CXX_FLAGS="-I/usr/include/c++/13 -I/usr/include/x86_64-linux-gnu/c++/13"); ctest green; tests/e2e_pty.py green — extend it with a menu-flow check (bare startup shows menu; keyboard nav to NEW GAME enters play; glyph-agnostic); Allman braces; 2-space indent; no Co-authored-by commit trailers; do not break existing subcommands; do not add color to the board/HUD (round 3).

Verify visually before reporting: run under a pty (LC_ALL=C.UTF-8, TERM=xterm-256color) at 80x24 and 120x40, capture frames of every menu screen, include ASCII renderings in your final report. Commit your changes in the worktree before reporting; finish with a criterion -> evidence mapping for every acceptance criterion.
