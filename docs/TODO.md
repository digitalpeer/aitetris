# TODO

Living list. Items reference the 2026-12-25 autoplay-quality plan.

## Open

- [x] **Remove the C5.0 demo trainer entirely** (DONE 2026-12-26).
      C4.5 R8 (`contrib/c4.5r8/R8/Src/c4.5`, uncapped) is the sole training
      path. Removed: the `c50demo` search/invocation and
      `AITETRIS_C50_TRAINER` selection in src/c50.cpp, the stratified
      400-case sampling, the See5 text-tree reader (src/c50_inproc.cpp),
      the vendored RuleQuest source (src/thirdparty/rulequest/), the legacy
      pty `predict` backend, the demo-specific tests, and C5.0 references
      in the build files (`-lutil`, C50_TARBALL extraction). `tools/`
      c50_probe.py and convert_c45_tree.py deleted. `AITETRIS_C45_OPTS`
      and `AITETRIS_SCHEMA` remain as the tuning knobs.
- [ ] **Make CMake the required build** (user decision 2026-12-25). cmake
      3.16.3 is installed on the laptop; network reaches GitHub (Catch2
      FetchContent works). Missing package: **`libncurses-dev`** (system
      wide-ncurses headers/libs). Until it is installed, `CMakeLists.txt`
      falls back to the `~/ncurses-sysroot` headers (same path `build.sh`
      uses). Once every build machine has `libncurses-dev`, retire
      `build.sh` and make `cmake -B build && cmake --build build` the only
      documented path (SPEC §7).
- [x] **400-case cap — pick a workaround** (RESOLVED 2026-12-25: option 3,
      native C4.5 R8 trainer, adopted as the preferred training path —
      trainC50 uses it when present; demo fallback slated for removal, see
      the open item above). Original options, kept for history: The C5.0
      demo trainer refuses >400 training cases per run; mine2 (492 rows) and
      golden (450) were both uniform-sampled to 400, so extra rows had zero
      effect. Options:
      1. *Stratified 400* — **implemented 2026-12-25** (c50.cpp samples by
         piece×orient-class strata, seeded). Keeps every label stratum
         represented; no cap change, no format risk.
      2. *Ensemble* — train K trees on disjoint/rotating 400-case subsets,
         majority-vote at classification. Multiplies capacity ×K; needs an
         inference-side vote in c50_inproc.cpp. Still 100% C5.0 demo.
      3. *Build the C4.5 trainer from source* (`contrib/c4.5r8/R8/Src`,
         full Makefile) — uncapped training, same algorithm family (Quinlan),
         but its `.tree` format compatibility with the in-process See5
         classifier is unverified; `consult` could classify instead.
      4. *Accept the cap, raise data quality* — the search-based labeler
         (done) makes every one of the 400 cases count more.
- [x] **Schema v2 engineered features** (MEASURED 2026-12-26, rejected):
      added minH/gap/argmin/argmax as derived columns plus schemas s10
      (raw 14 + engineered) and s11 (coarse + engineered) in src/c50.cpp.
      splithalf on the 100k golden teacher CSV: s0 heldout 40.42% vs s10
      36.87% / s11 36.77% (insample fell too) — engineered position
      columns dilute the axis-aligned splits instead of helping. Default
      stays s0; s10/s11 remain selectable via AITETRIS_SCHEMA for the
      record.
- [x] **Investigate mine2 vs golden gap** (MOOT 2026-12-26: mine2 deleted in
      the sessions cleanup; the C4.5 plateau conclusion superseded it anyway).
- [x] **UI: replace zebra stripes with per-piece rock textures** (user
      request 2026-12-26; DONE). `kPieceGlyphs` now holds uniform
      per-type pairs: I solid, O bordered+centre (GB rock), T dense,
      S light, Z diag-up, J diag-down, L heavy-bottom. Reference images:
      docs/refs/ (gb-01.png, gb-12.png, launchbox-gameplay.png).
- [ ] **UI: make the entire UI ~25% larger** (user request 2026-12-26).
      Scale up cells/panels/fonts overall by roughly a quarter; check it
      still fits the terminal at typical sizes afterwards. OPEN: a char
      grid cannot grow cells vertically (board is 20 rows + chrome in a
      24-row terminal), so "25% larger" needs a decision: widen cells
      2→3 cols (non-square), widen the panel/gutters only, or accept the
      current footprint. Per-piece textures landed separately (below).
- [x] **`session list`: show last-updated date/time column** (user
      request 2026-12-26; DONE). `SessionInfo.lastModified` filled in
      `listSessions()` from the newest mtime of training.csv / model.tree
      ("YYYY-MM-DD HH:MM" local), rendered by `session list` in
      src/main.cpp.
- [x] **Autoplay: instant placement + loading progress bar** (DONE).
      Autoplay no longer animates the horizontal slide frame-by-frame
      (that strobe read as an I-piece twitch); each piece is rotated and
      slid to its goal placement on its first frame. Training now runs on
      a worker thread behind an ncurses progress bar (case count, %, and
      elapsed/estimate), so loading never looks like a dead terminal.

## Autoplay improvement ideas (backlog)

- [ ] **Mismatch mining / self-correction**: during autoplay, record rows
      where the model's prediction differs from the 1-piece-lookahead
      labeler's choice; periodically retrain on the accumulated mismatch
      set instead of the whole CSV (cheap targeted correction).
- [ ] **Per-orientation-class trees**: one C4.5 tree per piece type (or
      per orient class) instead of a single 2-digit-class tree; narrower
      label space per tree, faster inference, possibly better accuracy.
- [ ] **Two-ply lookahead at play time** for the first N rows per game
      (hard openings) falling back to the tree in mid-game.
- [ ] **Level-aware features**: gravity speed feature so the tree can
      learn riskier placements at high levels.
- [ ] **Replay validation**: bench the tree against recorded golden
      games (per-seed line counts) as a regression gate, not just
      fresh-seed benchmarks.

## Done (2026-12-25)

- [x] Per-run logging (`src/runlog.{h,cpp}`): one file per invocation under
      `~/.aitetris/logs/` (override `AITETRIS_LOG_DIR`); mode/args header,
      training facts, per-piece autoplay spawn/lock lines, undo/truncate
      events, errors. Flush-per-line, crash-safe.
- [x] gen_golden orient bias: greedy chooser now breaks score ties with a
      seeded reservoir among equally-good placements, so T/J/L orient
      classes 2/3 get exercised on flat boards instead of always 0/1.
- [x] Search-based labeler (`tools/gen_search.cpp`): 1-piece lookahead —
      every spawn labelled by the best current-piece placement assuming the
      next piece is then placed optimally (policy distillation source).
- [x] Evaluation harness (`tools/bench_autoplay.cpp` + `scripts/bench.sh`):
      headless N-game autoplay benchmark, fixed seeds/level, reports
      lines/piece, pieces survived, score, per-game + aggregate.
- [x] Stratified 400-case sampling in `trainC50` (see cap options above).