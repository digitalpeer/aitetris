# TODO

Living list. Items reference the 2026-12-25 autoplay-quality plan.

## Open

- [ ] **Remove the C5.0 demo trainer entirely** (user decision 2026-12-25).
      C4.5 R8 (`contrib/c4.5r8/R8/Src/c4.5`, uncapped) is the sole training
      path going forward. Once the R8 path is benched on the full golden
      dataset, remove: the `c50demo` search/invocation and
      `AITETRIS_C50_TRAINER` selection in src/c50.cpp, the stratified
      400-case sampling, the See5 text-tree reader (src/c50_inproc.cpp),
      the legacy pty `predict` backend, demo-specific tests, and C5.0
      references in docs/SPEC.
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
- [ ] **Schema v2 features** (hole-column positions, well detection,
      row-completion potential) — gated on bench numbers: only add if the
      1-ply tree plateaus after better data. See `tools/bench_autoplay.cpp`.
- [ ] **Investigate mine2 vs golden gap** with the bench harness now that
      both datasets can be compared under identical seeds/levels.
- [ ] **UI: replace zebra stripes with per-piece rock textures** (user
      request 2026-12-26). The current zebra-stripe fill does not match
      the real GB screenshots, where blocks look like rocks with a
      different pattern per piece type. Reference images: docs/refs/
      (gb-01.png, gb-12.png, launchbox-gameplay.png). Give each of the 7
      piece types its own distinctive texture/pattern instead of the
      alternating-stripe scheme.
- [ ] **UI: make the entire UI ~25% larger** (user request 2026-12-26).
      Scale up cells/panels/fonts overall by roughly a quarter; check it
      still fits the terminal at typical sizes afterwards.
- [ ] **`session list`: show last-updated date/time column** (user
      request 2026-12-26). Add a column with the date/time the session
      was last updated. Plan: extend `SessionInfo` (src/session.h) with a
      timestamp field, populate it in `listSessions()` (src/session.cpp)
      from the mtime of the session's training.csv (stat()), and render
      it in the `session list` output in src/main.cpp.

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