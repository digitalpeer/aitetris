# UX feedback log (user play-tests)

## 2026-12-24/25 — after wide-ncurses fix (master 28d442d)

User verdict: "UI looks much better." Remaining asks:

1. **More spacing.** Board and panel need breathing room: outer margin,
   gutter between board border and right panel, between panel boxes.
2. **Board should look like the real classic board.** User references a
   wiki photo of the classic Tetris board (ask user for the link). Known
   facts to work from (verify against the photo): the original screen 160x144 px,
   8x8 px cells -> playfield is 10 cells wide; blocks are solid squares
   (no inter-cell gaps); classic Tetris puts NEXT preview plus LEVEL/SCORE/LINES
   in a column beside/above the playfield, not four separate boxes.
   Target: same information density and rhythm as the classic, adapted to terminal
   cells (2 terminal columns per game cell keeps cells near-square).

Constraints unchanged: keymap/classic rules untouched; tests stay green;
Allman style; e2e_pty.py fall check is glyph-agnostic (keep it so).

## 2026-12-25 (second pass, master — direct commit, user testing now)

Landed on master ahead of the ui-polish WP so the user can play-test:
- Classic piece colors (256-color palette when available: I cyan, O
  yellow, T purple, S green, Z red, J blue, L orange; basic-palette
  fallback), per-piece settled cells (board stores piece+1 already),
  colored NEXT preview, dim borders, bold panel labels, colored overlays
  (PAUSED/QUIT? yellow, GAME OVER red).
- Spacing: 1-row top margin, 2-col left margin, 2-col board-to-panel
  gutter.

NOTE for the ui-polish WP: master moved — merge/rebase master into
subharness/ui-polish before working; src/ui.cpp will conflict (both
sides changed). The classic-faithful layout ask (item 2 above) is still
open and belongs to that WP.

## 2026-12-24 (evening) — play-test round 2

- The original game pauses and flashes completed lines before clearing them;
  want the same visual flash. Original sound: DEFERRED (user decision) —
  visuals first.
- Center the whole UI in the terminal (horizontal + vertical).
- At least a screen box around the playfield.
- Pressing q should also pause (in addition to p).

## 2026-12-25 (third pass) — COLOR DIRECTION CORRECTION (user, authoritative)

User correction to 31d2678 ("classic piece colors"): the blocks must NOT
be colored per-piece. User: "Maybe use color for the extra stats, but the
UI, keeping with the original scheme... the LCD screen had a greenish or
grey tint."

- Board, blocks/pieces, and the original HUD (NEXT, SCORE/LEVEL/LINES,
  overlays) stay MONOCHROME — faithful to the original LCD's
  greenish/grey tint, not full color.
- Color is allowed ONLY for extra stats: information beyond the original
  classic UI (e.g. future training/AI stats).
- Action for the ui-polish WP: replace the per-piece palette with a
  monochrome LCD look (classic greenish-grey shades); keep the spacing,
  centering, q-pause, and line-flash work from this WP.

## 2026-12-25 (fourth pass) — first real laptop play-test (user, via chat)

User played the build on the laptop and reported (direct feedback):

1. "It does not look like the original. The original has a sort of rock characteristic
   to each of the types of pieces. They are not just solid fill objects."
   → DONE: every piece type now renders with its own dithered shade pattern
   (I ░░, O ▒▒, T ▓▓, S ░▒, Z ▒░, J ▓░, L ░▓) instead of solid █.
2. "The menus are centered on the terminal, but the actual game play is not."
   → DONE: the whole play layout (board + gutter + panel) is now centred
   with getmaxyx() every frame, same as the menus.
3. "On the menus the words for key bindings are outside of the box."
   → DONE: menu boxes widened 30/34 → 36 cols so the help line sits inside
   the border with padding.

Also landed this round (previously confirmed by user): line-flash (12
frames, user confirmed it matches the real game), q = pause toggle like p,
Esc = quit with confirmation. Unit tests updated for the flash delay (all
10 cases green); e2e updated for q-semantics and the centred playfield.

## 2026-12-25 (clarification) — q key behavior

User clarified: pressing `q` in gameplay opens the quit-confirm prompt (game continues in background). User wants the game to stop when quit-confirm is shown, not continue playing.

**Current behavior**: `q` is pause toggle (like `p`). User wants `q` to be quit-with-confirmation.

**Action needed**: Swap q/Esc semantics — `q` should quit-confirm, `p` should pause.

## 2026-12-25 (round 5) — title, grey hue, q-pauses-behind-prompt rule

User feedback while testing:
1. "In the game at the top, call it AITetris instead of Tetris." → DONE:
   main-menu title is now "A I T E T R I S".
2. "The green hue to the entire game is not desirable. Can we try a grey
   hue instead?" → DONE: palette is now neutral grey (dark-grey pixels on
   light-grey panel) via init_color custom entries.
3. HARD RULE (user): "you should NEVER show a menu on top of the game
   where the user can't actually play the game — always pause the game
   in the background if the user can't even play it." → DONE: the game
   no longer ticks while the QUIT? prompt is up (q/Esc freezes play
   behind the prompt; n/cancel resumes).
4. Score saving rule (user): game over OR quit both record a score to
   ~/.aitetris/scores.json. Mechanics left to the agent: JSON file,
   stamped ISO-8601 timestamps, player_type=human, dataset label via
   AITETRIS_DATASET env var, AITETRIS_NO_SAVE=1 to suppress.

## 2026-12-26 — sound off by default

User: "I muted the audio on the PC. Turn sound off by default ... I don't
want to listen to benchmark runs!" → DONE: sound is now OFF unless
explicitly enabled — `--sound`/`-s` anywhere on the command line (sets
AITETRIS_SOUND=1), `AITETRIS_SOUND=1` in the environment, or the in-game
`s` key (also accepted while paused; shows a brief centred "SOUND ON/OFF"
flash). Bench/e2e runs are silent by default. Contract pinned by
tests/test_audio.cpp.
