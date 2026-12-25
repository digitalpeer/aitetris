# WP3b spec: real C5.0 trainer + native tree inference

Status: drafted 2026-12-25. Builds on WP3 (wp3-golden pipeline). Supersedes
the sklearn trainer: the project goal is C5.0 integration, and the real
thing is available and verified working on dp9.

## Verified environment facts (2026-12-24)

- `contrib/C50Demo_linux.tgz` extracts to `C50Release1/` with binaries
  `c5.0demo`, `predict`, `report` (+ `xval` csh script). They are 32-bit
  **statically linked** ELF i386 and run fine on dp9.
- Training works: `c5.0demo -f <stem>` reads `<stem>.data` + `<stem>.names`,
  writes `<stem>.tree` (+ `<stem>.tmp`). Bundled banding (140 cases) and
  anneal (798 cases) both train in 0.0 s. Demo EULA applies (free demo
  licence; see C50Release1/Copyright).
- `.names` format: attribute lines `name: <type>.`; the class attribute is
  the one annotated `| attribute containing class to be predicted`
  (see C50Release1/Data/banding.names). `.data`: one case per line,
  comma-separated values, class value last, line ends with `.`.
- `.tree` format (line-based, same as legacy/src/*.tree which were trained
  with See5/C5.0 1.17 2014-01-21): header `id=`, `entries=`, then node
  lines `type="0"` (leaf, `class=`) or `type="1|2"` (split: `att=`,
  `forks=` nominal / `cut=` numeric, `freq=` list, `class=`).

## Architecture (mirrors the legacy project, modernized)

Features are computed **in C++** — single source of truth, no Python
cross-language parity risk. The old project did the same (legacy/src/io/
c50io.cpp appended `.data` lines during play).

1. **Recorder** (extends WP3 record mode): while the human plays, append
   the C5.0 training case directly: `<stem>.data` line (features..., class)
   and write `<stem>.names` once. Features per WP3 spec §2 (landing
   heights, holes, bumpiness, density, landing column, piece, next,
   level). Class label = the action taken (discrete: left/right/rot-cw/
   rot-ccw/drop...) — or lines-cleared bucket; decide in review, keep
   it documented in docs/SPEC.md.
2. **Trainer**: `tools/train_c50.sh <stem>` — extracts C50Release1 to
   `build/c50/` (gitignored) if needed, runs `c5.0demo -f <stem>`,
   leaves `<stem>.tree` next to the data. No R, no sklearn, no network.
3. **Native tree inference**: `src/c50tree.{h,cpp}` — parse `<stem>.tree`
   (line-based format above; handle nominal `forks` and numeric `cut`
   splits, missing-value `?` fallback to majority class), evaluate a
   feature vector → action. Pure C++17, no subprocess at runtime.
4. **`--demo` mode**: `aitetris play --demo <stem.tree>` — at each piece
   spawn compute features from the live board, query the parsed tree,
   execute the action with ~150 ms delay; overlay "AI DEMO". q/Esc quits.
5. **Remove the sklearn path** from the demo/training flow (WP3's
   `tools/train_tree.py`, joblib model, features.py if redundant): keep
   git history, delete the files. The recorder's raw dataset (if WP3
   defined one) may stay as a human-readable log, but the C5.0 `.data`
   is the training source.

## Tests

- Unit: c50tree parser against real fixtures — commit `tests/fixtures/
  banding.tree` (train on the bundled banding data during the WP) and
  `legacy/src/block.tree` (See5/C5.0 1.17, same format) as parse+infer
  fixtures; synthetic tree covering nominal + numeric + missing values.
- E2E: train a tiny tree from a committed small dataset (or generate in
  the test), run `--demo`, assert N pieces played and clean exit.
- g++ and clang++-18 clean builds, 0 warnings; ctest + e2e green.

## Acceptance

- Full loop on dp9: record a short human session → `train_c50.sh` →
  real C5.0 1.17 `.tree` → `--demo` plays with it.
- Tree file is the native C5.0 format (human-inspectable, matches legacy
  `.tree` files).
- No `system()`/`popen`/subprocess in the game binary at runtime.
- AGENTS.md conventions: Allman braces, 2-space indent, no
  Co-authored-by trailers.