# C5.0 integration — verified environment facts (2026-12-24/25)

Supports PLAN.md WP3 (`wp-c50-integration`) and WP5 (`wp-autoplay`).
PLAN.md is authoritative for scope; this file records what was verified
on dp9 so the coder doesn't have to rediscover it.

## Binaries work

- `contrib/C50Demo_linux.tgz` → `C50Release1/` with `bin/c5.0demo`,
  `bin/predict`, `bin/report` (+ `bin/xval` csh script). All ELF i386,
  **statically linked** — they run on dp9 with no compat packages.
- `c5.0demo -f <stem>` trains from `<stem>.data` + `<stem>.names`,
  writes `<stem>.tree` (+ `<stem>.tmp`). Verified: bundled banding
  (~140 cases) and anneal (798 cases) both train in 0.0 s. Demo EULA
  applies (C50Release1/Copyright; free demo licence).
- `predict -f <stem>` = interactive classifier (banner on startup,
  reads queries); `report` dumps human-readable rules. Legacy integration
  (legacy/src/io/c50io.cpp) spawned `c5.0`/`consult` via `system()` —
  modern wrapper must use argv arrays, no shell, no `system()`
  (PLAN.md convention; reviewer checks).

## File formats

- `.names`: attribute lines `name: <type>.`; the class attribute is the
  one annotated `| attribute containing class to be predicted`
  (see C50Release1/Data/banding.names). Types: `continuous`, `yes, no`,
  or enumerated value lists.
- `.data`: one case per line, comma-separated values in .names order,
  class value last, line ends with `.`; missing values as `?`.
- `.tree` (line-based; same format as legacy/src/*.tree, trained by
  See5/C5.0 1.17 2014-01-21): header `id="See5/C5.0 1.17 ..."`,
  `entries="N"`, then node lines — leaf: `type="0" class="..."`;
  split: `type="1"` (nominal, `att=`, `forks=`) or `type="2"`
  (numeric, `att=`, `cut=`), plus `freq=` lists and `class=`.
- Legacy trained trees exist: legacy/src/{block,lslant,middle,rslant,
  stick}.tree — useful as parser fixtures and as a comparison baseline.
- Legacy horizontal 0–14 label bug (SPEC §5): clamp to 0–9 on ingest
  (PLAN.md WP3/WP4).

## Old-project workflow (legacy/src/io/c50io.cpp, for reference)

Game appended `.data` lines during play (`addDataLine` via `system()`),
trained with c5.0, classified at runtime via `consult`. The modern
equivalent: features computed in C++, session CSV → `.data`/`.names` →
`c5.0demo` → model; classify via `predict`; rules via `report`.