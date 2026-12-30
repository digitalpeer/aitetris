# TODO

Living list. Items reference the 2026-12-25 autoplay-quality plan.

## Open

- [x] **Sessions cleanup** (2026-12-27, user directive): removed 15
      experimental session dirs — dagger1, dagger1u, dagger_r1..r4,
      evalsmirk, evalsmoke, evaltb, ga400k, gasess, golden_100k,
      golden_big (byte-identical dup of golden), goldenmir, learn_exp.
      All regenerable from the tools (gen_golden seed 20261225,
      gen_dagger, gen_evaldata, mirror_augment). Kept: golden (canonical),
      mine1/mine2 (user sessions), sessions/active pointer.

- [x] **sound (music + SFX)**: added 2026-12-26 as an experiment —
      synthesized pulse-wave Korobeiniki theme + line-clear/tetris/game-over
      SFX via aplay (src/audio.h; hooks in the ui.cpp play/autoplay loops).
      `AITETRIS_SOUND=1` enables sound (off by default). FIXED 2026-12-26 (340717e):
      melody/SFX amplitudes were truncated to zero by clamp16's int cast,
      the WAV header made aplay stop after one 6.4 s loop (g_musicRun stuck),
      and aplay stderr printed over the ncurses UI. Now: full-scale scaling,
      raw infinite stream, stderr redirected, deadline pacing, joinable thread.
      User trialing: decide keep / improve / revert.
      Default flipped to OFF 2026-12-26 on user request ("I don't want to
      listen to benchmark runs!"): opt in via `--sound`/`-s`,
      `AITETRIS_SOUND=1`, or the in-game `s` key (brief SOUND ON/OFF
      flash; tests/test_audio.cpp pins the contract).

- [x] **Promote golden to 400K** (DONE 2026-12-26). Learning curve is
      monotone with no plateau (200K heldout 56.50% vs 100K 49.08%);
      bench: 57.0 pieces/game at 400K vs 41.2 at 100K (60 games, seed
      20261225, re-verified post-promotion). `sessions/golden` is now
      the 400,747-row set; the 100K set was archived at
      `sessions/golden_100k` (removed in the 2026-12-27 cleanup;
      regenerable via gen_golden).
- [x] **Remove the C5.0 demo trainer entirely** (DONE 2026-12-26).
      C4.5 R8 (`contrib/c4.5r8/R8/Src/c4.5`, uncapped) is the sole training
      path. Removed: the `c50demo` search/invocation and
      `AITETRIS_C50_TRAINER` selection in src/c50.cpp, the stratified
      400-case sampling, the See5 text-tree reader (src/c50_inproc.cpp),
      the vendored RuleQuest source (src/thirdparty/rulequest/), the legacy
      pty `predict` backend, the demo-specific tests, and C5.0 references
      in the build files (`-lutil`, C5.0 demo extraction). `tools/`
      c50_probe.py and convert_c45_tree.py deleted. `AITETRIS_C45_OPTS`
      and `AITETRIS_SCHEMA` remain as the tuning knobs.
- [ ] **Make CMake the required build** (user decision 2026-12-25).
      cmake 3.16.3 is installed on the laptop; network reaches GitHub
      (Catch2 FetchContent works). **`libncurses-dev` is now installed on
      both the laptop and dp9 (2026-12-26) — blocker cleared.** Remaining:
      retire `build.sh` and make `cmake -B build && cmake --build build`
      the only documented path (SPEC §7), and drop the `~/ncurses-sysroot`
      fallback from CMakeLists.txt.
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
      per-type pairs: I solid, O bordered+centre (rock), T dense,
      S light, Z diag-up, J diag-down, L heavy-bottom. Reference images:
      docs/refs/ (ref-01.png, ref-12.png, launchbox-gameplay.png).
- [x] **UI: make the entire UI ~25% larger** (user request 2026-12-26;
      DROPPED 2026-12-26 at user request — do not pursue). Per-piece
      textures landed separately (below).
- [x] **`session list`: show last-updated date/time column** (user
      request 2026-12-26; DONE). `SessionInfo.lastModified` filled in
      `listSessions()` from the newest mtime of training.csv / model.tree
      ("YYYY-MM-DD HH:MM" local), rendered by `session list` in
      src/main.cpp.
- [x] **`session list`: historical top autoplay score per session**
      (user request 2026-12-27; DONE). `sessions/<name>/top-score` keeps
      the best score any autoplay run reached (written from the autoplay
      game-over/quit paths in runAutoplayLoop, suppressed by
      AITETRIS_NO_SAVE=1 like the global score history); rendered as a
      column by `session list` in src/main.cpp.
- [x] **MLP autoplay backend** (added 2026-12-27/28; DONE). Hand-written
      26→hidden(tanh)→two-softmax-heads net beside the C4.5 tree, behind the
      `RowClassifier` seam (`src/classify.h`); unified `--policy
      search|tree|net` flag (`--actor`/`--model` accepted aliases).
      Defaults: hidden 32, epochs 20, batch 256, lr 3e-3, seed 20261227;
      `AITETRIS_NET_*` env vars or `<session>/model.opts` override (env
      wins). Plain-text weights (`model.net`, readable like `rules.txt`) +
      per-epoch loss curve (`model.train.log`); training is OpenMP-parallel
      (2d6ac34). Golden (801K mirrored rows, hidden 128, lr 0.01, 300 ep):
      val_loss 1.349, val orient acc 71.6%, val hcol acc 75.3% — ~75% of
      tree-level play. Design: docs/nn-plan.md; tests/test_net.cpp pins the
      contract.
- [x] **`session list`: key top scores by autoplay policy** (user
      request 2026-12-29; DONE). A single `top` column conflated the
      tree and net actors once a session could hold both models:
      `sessions/<name>/top-scores` now keeps one `"<policy> <score>"`
      line per actor (search / tree / net), `noteTopScore` keeps the
      historical maximum per policy, and `session list` renders
      `top-tree` / `top-net` columns (`top-search` appears only when
      some session has a search-actor top). Legacy single-integer
      `top-score` files migrate on the first write, attributed to the
      session's current model type (tree wins when both models exist;
      dropped when the session holds no model).
- [x] **Training progress bar: block shapes** (user request 2026-12-27;
      DONE). The autoplay loading bar no longer uses ASCII `#`/`.`:
      completed cells render as full blocks (█), the leading fractional
      cell as an eighth-granularity left block (▏▎▍▌▋▊▉) for smooth
      sub-character progress, and the remaining track as light shade (░).
      UTF-8 block glyphs pass through ncurses unchanged in a UTF-8 locale
      (same glyph path the piece textures use).
- [x] **Autoplay: instant placement + loading progress bar** (DONE).
      Autoplay no longer animates the horizontal slide frame-by-frame
      (that strobe read as an I-piece twitch); each piece is rotated and
      slid to its goal placement on its first frame. Training now runs on
      a worker thread behind an ncurses progress bar (case count, %, and
      elapsed/estimate), so loading never looks like a dead terminal.

## Autoplay improvement ideas (backlog)

From the 2026-12-26 external review (evaluator-tree formulation, pruning
sweep, DAgger, weight tuning, mirror augmentation, regret metric,
slide-then-rotate reachability):

- [ ] **Search actor cost**: post-fix exhaustive 2-ply search is ~15x
      slower per piece than the pre-fix enumeration (outer x inner
      product over rotations); ~0.1s stall per spawn at level 0. Optimize
      (memoize inner sims per board signature, prune dominated columns)
      before relying on search at high levels.
- [ ] **Evaluator-tree formulation**: train a C4.5 tree on *resulting*
      boards (predict binned teacher scoreBoard, or top-3 placement)
      instead of the pre-state argmax; enumerate candidates at play time
      and pick the argmax of tree-scored boards. Keeps "tree is the
      brains" while matching the standard Tetris-AI formulation.
- [~] **Pruning sweep** (`-c`/`-m` via AITETRIS_C45_OPTS; defaults are
      -c 25 -m 2) measured with splithalf AND bench lines/piece;
      RUNNING 2026-12-27 on the mirrored 801K golden set (configs:
      default, -c10, -c50, -m1, -m5, -m10; 30 games seed 20261225);
      margin-aware labels (teacher-best minus second-best) — still open:
      needs weighted-instance support in the C4.5 R8 trainer or a schema
      change. DONE 2026-12-26: deterministic canonical tie-break A/B'd
      (AITETRIS_TIEBREAK=lex vs reservoir: identical orient/hcol label
      histograms, see Done section) and regret headline metric implemented
      as `learnability regret`.
- [x] **DAgger aggregation** (RUN 2026-12-26: four gen_dagger rounds;
      union 450,951 rows benches −1.8% vs baseline, on-policy-only 28.2 —
      see Done section §4).
- [x] **Teacher weight search** (RUN 2026-12-26: (1+6)-ES pilot +30% on
      the 50K regime but −13% at production scale — rejected, see Done
      section §3).
- [~] **Mirror augmentation**: flip h0..h9 + mirror hcol (remap orient
      for chiral pieces) to double the data and teach the symmetry.
      IN PROGRESS 2026-12-27: golden's training.csv mirrored in-place to
      801,494 rows (pre-mirror 400,747-row backup at
      /tmp/golden_training_400k_backup.csv; regenerable via gen_golden
      seed 20261225). Bench pending (/tmp/pruning_sweep_results.txt).
- [ ] **Slide-then-rotate reachability**: the teacher only rotates-then-
      slides, so slide-then-rotate placements are invisible to it; human
      rows can contain them. Decide whether to widen the candidate set.
- [ ] **Mismatch mining / self-correction**: during autoplay, record rows
      where the model's prediction differs from the 1-piece-lookahead
      labeler's choice; periodically retrain on the accumulated mismatch
      set instead of the whole CSV (cheap targeted correction).
- [x] **Per-orientation-class trees / two-tree target** (MEASURED
      2026-12-26, rejected; code REMOVED 2026-12-26 per user directive
      — failed experiment): split the joint OH label into two C4.5
      trees (orient digit + hcol digit, `AITETRIS_TARGET=split`);
      heldout 30.07% vs joint 43.28% on fixed data (33.49 vs 40.42 on
      pre-fix data). The joint tree exploits orient↔hcol correlation
      that independent trees cannot express. Joint stays default.
- [x] **rotationStates() enumeration bug** (FIXED 2026-12-26, caught by
      external review): the presses loop re-copied the spawn state each
      iteration, so only rotations {0,1} were ever enumerated and the
      golden CSV contained orient ∈ {0,1} only. Fixed; golden
      regenerated (100,090 rows, all four orient classes); joint heldout
      40.42% -> 43.28%, bench tree 37.0 -> 41.2 pieces/game.
- [~] **Two-ply lookahead at play time** for the first N rows per game
      (hard openings) falling back to the tree in mid-game. IMPLEMENTED
      2026-12-27: AITETRIS_OPENING_SEARCH=N (UI autoplay + bench; 0=off).
      Bench pending (/tmp/golden_best.log).
- [ ] **Level-aware features**: gravity speed feature so the tree can
      learn riskier placements at high levels.
- [ ] **Replay validation**: bench the tree against recorded golden
      games (per-seed line counts) as a regression gate, not just
      fresh-seed benchmarks.

## Done (2026-12-26): external-review feedback items

An external review of the learner (five sections) was implemented
end-to-end. All bench numbers below: `bench_autoplay`, 60 games,
seed 20261225, level 0 — directly comparable protocol.

| variant | training rows | pieces/game | vs baseline |
|---|---|---|---|
| baseline golden | 400,747 | 57.0 | — (reproduced) |
| evaluator tree (§2) | 819,459 | 58.4 | +2.5% |
| DAgger union (§4) | 450,951 | 56.0 | −1.8% (noise) |
| DAgger on-policy only (§4) | 50,204 | 28.2 | data-size effect |
| mirror augmentation (§5) | 801,494 | **63.5** | **+11.4%** |
| GA-tuned teacher (§3) re-distill | 400,833 | 49.6 | −13% (see §3) |

- **§1 rotation accumulation** (fixed prior session, verified here):
  `rotationStates()` now accumulates presses, so orient classes 2/3 are
  enumerated by every labeler; golden regenerated (100,090 → 400,747
  rows). Baseline re-verified at 57.0 on the fixed code.
- **§2 evaluator-tree variant**: `tools/gen_evaldata.cpp` writes
  post-placement board rows (819,459: ~51K spawn states × 16 candidate
  placements, labelled by the 1-piece-lookahead teacher, grade 0–9);
  `bench_autoplay --actor evaltree` scores each candidate board with the
  tree and picks the argmax. 58.4 vs 57.0 baseline — modest, within
  game-to-game noise on its own. 120 invalid predictions (~3% of spawns)
  fell back to drop-at-spawn; class-format follow-up in backlog.
- **§3 GA-tuned teacher**: `scripts/ga_weights.py` — (1+6)-ES with
  log-normal mutation over the five `evalWeight` coefficients; fitness =
  pieces/game of a 60-game bench trained on a 50K-row gen_search set.
  Pilot (pop 6, gens 2): default weights 33.6 → tuned 43.7 (+30%, ~4
  SEM) **on the 50K pilot set**. Tuned weights (13.85, 1.99, 0.53,
  0.070, 0.904) vs default (12, 2.4, 0.5, 0.07, 0.8): higher line
  weight, lower hole weight, higher max-H. **Re-distill at production
  scale rejected the tuned weights**: 400,833-row ga400k set with the
  tuned teacher benches 49.6 vs 57.0 baseline (−13%, ~3 SEM) — the GA
  improved the data-starved 50K regime but not the 400K one; the
  hand-tuned defaults win at scale. A production-grade GA run (larger
  pop/gens, bigger fitness sets, multi-seed) is the follow-up if weight
  tuning is revisited; defaults stay.
- **§4 DAgger**: four `gen_dagger` rounds (actor = current tree, labels
  = 2-ply teacher) produced `dagger1` (50K on-policy) and the union
  `dagger1u` (450,951). On-policy-only 28.2 — the 8× data deficit
dominates, as expected. Union 56.0 vs 57.0 baseline — neutral within
  per-game variance; adding teacher-labelled on-policy states on top of
  400K golden did not measurably help. Reservoir tie-break (prior
  session) kept; margin-weighted labels / regret metric remain backlog.
- **§5 mirror augmentation**: `src/mirror.h` fix — `buildMirrorMap()`
  never set `m.valid = true`, so every mirror map was invalid and
  augmentation was a silent no-op. `test_mirror` now passes (3,016
  assertions, 4 cases). `tools/mirror_augment.cpp` → `goldenmir`
  801,494 rows → **63.5 pieces/game (+11.4%)**, the best variant
  measured. Caveat: mirroring both doubles the data and adds the
  chirality symmetry; a fixed-size (400K) mirrored control would
  decompose the two effects — backlog.

- **§2 tie-break A/B + regret metric** (2026-12-26, second pass): the
  review asked for a deterministic canonical tie-break and regret as the
  headline metric. `TieBreaker` gained an order-key argument and an
  `AITETRIS_TIEBREAK=lex` policy (deterministic lexicographic total
  order over (presses, col)); all labelers pass the key. A/B measured
  (50K-row gen_golden, seed 12345, both policies): orient and hcol label
  histograms are identical within noise (orient 0: 20,828 lex vs 20,148
  reservoir; hcol 0: 9,118 vs 8,847; hcol 9: 1,276 vs 1,279) — the
  tie-break policy is **not** a data lever, so reservoir stays default
  and lex is kept for seed-free reproducibility / A/B experiments.
  New `learnability regret <session> <games> [seed]` reports the
  review's headline metric (teacher value of the tree's placement vs
  the teacher's best: mean/p50/p90/max regret) plus placement agreement
  and invalid-prediction count. Baseline (golden, 20 games, seed
  20261225): agreement 31.7%, p50 regret 0, p90 18.3, mean 11.9M —
  the mean is dominated by ~1% of spawns where the tree's placement
  tops out while the teacher's does not (max 999,999,863); 0 invalid
  predictions. Bench re-verified on current master:
  57.0 pieces/game (60 games, seed 20261225, min 24 max 114), 0
  invalid predictions — no regression from these changes.

Backlog added by this review round: bagging K trees (bootstrap resamples
+ vote), margin-weighted label rows (regret headline metric
implemented 2026-12-26, see above),
evaluator-side features (per-column hole depth, row transitions),
evaltb invalid-prediction class format, mirror size/symmetry
decomposition control.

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