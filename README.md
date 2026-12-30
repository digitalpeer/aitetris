# AITetris

AITetris began as a college project in the early 2000s — a demonstration of
decision-tree training using the game of Tetris (the original 2002 source is
archived under `legacy/`). The first implementation was rudimentary and,
honestly, the results were not that good. This version modernizes the project
across the board while keeping the original C4.5 R8 decision tree at its
center: the gameplay is now actually usable and fun, and training works very
well — record play, grow the dataset, watch the tree learn, then see it play.
A neural net was added to the project later on: an MLP actor (`--policy net`)
that trains on the same recorded rows as the tree — two inductive biases on
identical data, one interface between them and the game.

Gameplay follows the classic rules: 10-wide well, uniform-random piece
sequence (no 7-bag), classic gravity/score/level tables (docs/SPEC.md §3).
Per-piece dither textures, line-flash, and a retro startup shell round out
the presentation; an experimental synthesized retro soundtrack lives in
`src/audio.h` (off by default; enable with `--sound` or
`AITETRIS_SOUND=1`; the `s` key toggles in every mode).

High-level features:

- **Session management** — named training sessions (`session new/use/list/
  retrain/delete`); each session holds the recorded rows and the trained
  model, and autoplay plays from exactly the data you accumulate.
- **Two autoplay actors** — a C4.5 decision tree trained on session data,
  and a built-in perfect-play search actor that needs no training at all.
- **Golden training set** — a high-quality dataset taught by a teacher
  algorithm (`data/golden-training.csv`, `gen_golden`), plus mirror
  augmentation and DAgger tooling to grow it.
- **Evaluation tooling** — headless benchmarks and learning-curve scripts
  measure heldout agreement as the dataset grows; score history records
  every game-over.
- **Clean separation** — pure C++17 game engine with no I/O (`src/game.*`),
  ncurses UI, Catch2 unit tests and a PTY end-to-end harness.

## Screenshots

The startup shell (menu): start-level choice, `NEW GAME`, `TRAIN`, `EXIT`.

![Startup shell](docs/screenshots/menu.png)

Human play (`./build/aitetris play 0`): the 10×18 well with per-piece dither
textures and the SCORE / LEVEL / LINES / NEXT panel.

![Human play](docs/screenshots/gameplay.png)

Autoplay driven by the built-in perfect-player search actor
(`./build/aitetris autoplay --actor search`): same UI, no training needed.

![Autoplay, search actor](docs/screenshots/autoplay-search.png)

## Install

Only a C++17 compiler and the ncurses headers are required:

```sh
# Debian/Ubuntu
sudo apt install g++ libncurses-dev           # required: compiler + ncurses headers
sudo apt install cmake alsa-utils python3    # optional: cmake build path, sound, PTY e2e harness

# Fedora/RHEL
sudo dnf install gcc-c++ ncurses-devel       # (+ cmake, alsa-utils if wanted)

# macOS (Homebrew)
brew install ncurses                          # (+ cmake if wanted)
```

- Sound is off by default; `aplay` (alsa-utils) is only needed once enabled.
- Tree-based autoplay/training additionally needs the C4.5 R8 trainer built
  from `contrib/`; without it the tree actor falls back to a per-column
  majority baseline, while `play`, `train` and the search actor are
  unaffected. The MLP net backend is pure in-tree C++ and needs nothing extra.

## Build

Two equivalent paths; both produce the same binaries:

```sh
./build.sh                                  # direct g++, no cmake needed
cmake -B build-cmake && cmake --build build-cmake
```

Tests:

```sh
./scripts/run-tests.sh                        # laptop path: builds + runs all binaries
cd build-cmake && ctest                        # cmake path (Catch2 v3 via FetchContent)
```

Training the tree actor needs the C4.5 R8 trainer in `contrib/`; the net
backend (`--policy net`) is pure in-tree C++ and needs nothing extra.

## Quick start

```sh
./build/aitetris                # retro menu shell (NEW GAME -> level picker)
./build/aitetris play 5         # human play, start at level 5
./build/aitetris play 5 --sound # same, with sound on (sound is off by default)
```

**Controls (play/train):** ←/`h` move left, →/`l` move right, ↓/`j` soft drop,
↑/`a` rotate CW, `z`/`b` rotate CCW, `p` pause, `s` sound on/off, `q`/Esc quit
(with confirmation). `train` mode additionally binds `u`: undo the last locked piece
(board, piece and its training row roll back). The undo stack is unbounded, and at
game over `u` rewinds into the lost game instead of restarting.

**Menu:** ↑↓/`hjkl` navigate, Enter/`a` select, `q`/Esc back or quit.

## Modes

Single binary, subcommand as first argument. Training sessions are named
datasets under `sessions/<name>/` (`training.csv` + model files); the active
one is recorded in `sessions/active`. `--session NAME` overrides the active
set everywhere; `session list` shows what exists.

### `play` — human play

```sh
./build/aitetris play            # start level 0
./build/aitetris play 9          # max start level
```

Never writes training data. Score history (every game-over) is kept in
`~/.aitetris/scores.json`.

### `train` — learn by watching

```sh
./build/aitetris train --session mydata      # new names are accepted here
./build/aitetris train                       # uses the active session
```

You play; each locked piece appends one row to
`sessions/<name>/training.csv` (schema: `piece,next,h0..h9,holes,bump,
level,orient,hcol,lines` — see docs/training-schema.md). This is the dataset
the decision tree is trained on. `u` undoes the last locked piece so a
misplacement never enters the dataset.

### `autoplay` — the learned actor (tree or net)

```sh
./build/aitetris autoplay --session mydata              # C4.5 tree plays (default)
./build/aitetris autoplay --session mydata --policy net # MLP plays
./build/aitetris autoplay --session mydata -v           # + rule dump before play
./build/aitetris autoplay --session mydata --seed 42 --policy tree
```

`--policy tree|net` picks the learner; `--actor`/`--model` are accepted
aliases (last flag wins). Per piece: extract spawn features → classify →
apply the predicted orientation/column. The first run on a dataset trains
that policy (tree: R8 trainer behind a progress bar; net: hand-written MLP,
OpenMP-parallel); later runs reuse it unless `AITETRIS_FORCE_TRAIN=1`.
Requires a session with training rows — `autoplay` refuses to run against
an empty/missing session instead of silently dropping every piece.

The net backend (`src/net.{h,cpp}`, `net_model.*`) is a deliberately tiny
26 → `hidden` (tanh) → two-softmax-heads MLP: an orientation head masked
per piece (O=1, I/S/Z=2, L/J/T=4 legal classes) and a final-column head
(10 logits). Hand-written Adam, plain-text weights in `model.net` (readable
like the tree's `rules.txt`), loss curve in `model.train.log`. Tunables:
`AITETRIS_NET_HIDDEN` / `_EPOCHS` / `_LR` / `_BATCH` / `_SEED`, or the
per-session `model.opts` file (env wins; defaults: hidden 32, epochs 20,
batch 256, lr 3e-3, seed 20261227). A session may hold both models side by
side; `session list` shows a `top-tree`/`top-net` column per policy.
Design rationale: `docs/nn-plan.md`.

### `autoplay --policy search` — the built-in perfect player

```sh
./build/aitetris autoplay --policy search           # no session, no model
```

This actor learns nothing. For every spawned piece it:

1. enumerates **every legal placement** — all reachable rotations × every
   reachable anchor column;
2. simulates the lock (rotate → move → soft-drop) and scores the resulting
   board: `12·lines − 2.4·holes − 0.5·bumps − 0.07·Σheight − 0.8·maxHeight`
   (weights tunable via `AITETRIS_EVAL_W`);
3. with the default 2-ply setting, adds the **best response to the actual
   next piece** (a second exhaustive enumeration), with line clears counted
   relative to the board after the first placement so each clear counts once;
4. picks the best placement; ties break through a seeded reservoir, so results
   are deterministic and reproducible. Topping out scores −∞ and is never
   chosen.

What that means in practice:

- It is an **oracle/teacher, not a learner** — roughly an order of magnitude
  slower per piece than the tree actor (full enumeration plus two simulated
  drops per piece). The board title shows `*Search Alg*`.
- It is the **performance ceiling**: the tree actor's job is to approximate
  this policy from data. The same policy generated the golden training labels
  (`tools/gen_search`, `tools/gen_dagger`), and `build/bench_autoplay`
  measures the tree against it.
- Use it to sanity-check datasets, benchmark the tree, or just watch a perfect
  player clear lines.

### `session` — dataset management

```sh
./build/aitetris session new mydata        # create + activate
./build/aitetris session use mydata        # activate existing
./build/aitetris session list              # rows + per-policy top scores (tree/net/search) + lines/piece + last-modified
./build/aitetris session delete mydata     # --force to delete the active set
./build/aitetris session retrain mydata    # retrain the model from current rows
```

### Five-minute "watch the model learn" walkthrough

```sh
./build/aitetris session new demo           # 1. create a dataset
./build/aitetris train --session demo      # 2. play ~50 pieces; each lock = 1 row
./build/aitetris session list               # 3. see the row count grow
./build/aitetris autoplay --session demo -v
#   4. first run trains the C4.5 tree (progress bar), then the tree plays
./build/aitetris autoplay --session demo   # 5. later runs reuse the model
./build/aitetris autoplay --session demo --policy net  # 6. or train the MLP instead
./build/aitetris autoplay --policy search   # 7. compare against the oracle
```

## Example use cases

Worked end-to-end workflows; per-mode reference above under [Modes](#modes).

### Play normally

```sh
./build/aitetris play             # human play from level 0
./build/aitetris play 9           # faster gravity from level 9
./build/aitetris play 5 --sound   # ...with the retro soundtrack (off by default)
```

Every game-over is appended to `~/.aitetris/scores.json`
(suppress with `AITETRIS_NO_SAVE=1`).

### Set up a session

```sh
./build/aitetris session new mydata        # create + activate a dataset
./build/aitetris session use mydata        # switch back to it later
./build/aitetris session list              # rows + per-policy top scores (tree/net/search) + lines/piece + last-modified
./build/aitetris session retrain mydata    # retrain the tree from current rows
./build/aitetris session delete mydata --force
```

Sessions live under `sessions/<name>/`; set `AITETRIS_SESSIONS` to keep them
outside the repo, or use `--session NAME` on a single command.

### Train, then autoplay (the teaching loop)

```sh
./build/aitetris train --session demo           # 1. play; every locked piece = 1 row
./build/aitetris autoplay --session demo -v    # 2. first run trains the tree, then plays it
./build/aitetris autoplay --session demo       # 3. later runs reuse the model
```

Grow the data and watch the agreement climb:

```sh
./build/mirror_augment demo demo_mirror         # mirrored copy doubles the rows
./build/aitetris autoplay --session demo_mirror -v
scripts/bench.sh demo 12 0 20261225            # headless lines/piece benchmark
```

### Compare the learners against the perfect player

```sh
./build/aitetris autoplay --session demo        # trained tree actor
./build/aitetris autoplay --session demo --policy net  # trained MLP actor
./build/aitetris autoplay --policy search        # oracle ceiling (needs no training)
scripts/learning-curve.sh                        # heldout agreement vs set size
```

### Generate training data headlessly (no keyboard)

```sh
./build/gen_search search 450 1234 24       # teacher-labelled rows, search actor
./build/gen_dagger dagger 50000 7 100000   # DAgger rounds against the tree
./build/mirror_augment demo demo_mirror     # horizontal mirror augmentation
./build/learnability splithalf sessions/demo/training.csv
```

`learnability` also has `collect-teacher` / `collect-tree` modes that stream
trajectories for offline analysis (see `tools/learnability.cpp`).

## Environment variables

| Variable | Effect |
|---|---|
| `AITETRIS_SOUND=1` | enable all sound (theme + SFX; sound is off by default) |
| `AITETRIS_SKIP_TRAIN=1` | autoplay uses existing model files, skips training |
| `AITETRIS_FORCE_TRAIN=1` | retrain even when the model is fresh |
| `AITETRIS_AUTOPLAY_TRACE=1` / `=2` | per-piece trace to stderr (2: every action) |
| `AITETRIS_EVAL_W="lines holes bump sumH maxH"` | search-actor board weights |
| `AITETRIS_DATASET=name` | label score-history entries |
| `AITETRIS_NO_SAVE=1` | don't write `~/.aitetris/scores.json` |
| `AITETRIS_SCHEMA` | feature-schema variant (see `scripts/schema_probe.sh`) |
| `AITETRIS_C45_OPTS` | extra options passed to the C4.5 trainer |
| `AITETRIS_NET_HIDDEN` / `_EPOCHS` / `_LR` / `_BATCH` / `_SEED` | MLP training overrides (defaults: hidden 32, epochs 20, batch 256, lr 3e-3; env wins over `<session>/model.opts`) |
| `AITETRIS_MUSIC=gb` | soundtrack uses the Game-Boy-transcribed Korobeiniki melody instead of the house tune (with sound on) |
| `AITETRIS_TIEBREAK` | tools: reservoir vs lexicographic tie-break (the label A/B of docs/training-schema.md) |
| `AITETRIS_TEACHER_PLY` | tools: teacher search depth (1 = greedy, 2 = lookahead) |
| `AITETRIS_GA_W` | scripts: seed weights for the GA weight search (`scripts/redistill_ga.sh`) |
| `AITETRIS_LOG_DIR` | all: redirect run logs (test isolation) |
| `AITETRIS_OPENING_SEARCH` | game/tools: play the first N pieces of each game with the search actor (hybrid openings) |
| `AITETRIS_SESSIONS` | override the sessions directory |
| `AITETRIS_LOG_DIR` | override the run-log directory |
| `AITETRIS_TIEBREAK` | tie-break mode for teacher placement ties (`reservoir` default, `lex` for the A/B in paper §4) |
| `AITETRIS_TEACHER_PLY` | teacher search depth: 1 = greedy 1-ply, 2 = 1-piece lookahead (teacher-ladder knob) |

## Dataset & evaluation tooling

Headless tools (built by both build paths) for generating and evaluating
training data:

- `gen_golden` — heuristic-bot labels (greedy baseline dataset)
- `gen_search` — search-actor labels (teacher dataset)
- `gen_dagger` — DAgger-style rounds (user-corrected data)
- `gen_evaldata` — evaluator-tree dataset
- `mirror_augment` — mirror augmentation of a dataset
- `learnability` — decisive experiment: can C4.5 learn the teacher's policy?
- `synth_control` — positive control (learn a known function)
- `probe_play` — play-time agreement between tree and search actors
- `bench_autoplay` — fixed benchmark harness (pieces/game; `--policy search|tree|evaltree|net`)
- `scripts/bench.sh`, `learning-curve.sh`, `redistill_ga.sh`,
  `scripts/ga_weights.py` — benchmark / learning-curve / GA weight search
- `scripts/schema_probe.sh` — feature-schema variants
- `scripts/reformat_blank_after_closer.py` — house style (AGENTS.md)
- `tests/e2e_pty.py` — PTY end-to-end harness

## Repository layout

- `src/` — game engine (`game.{h,cpp}`, pure logic, no I/O), ncurses UI
  (`ui.cpp`, the only file that includes ncurses), C4.5 glue (`c45*`),
  hand-written MLP (`net*`, behind the `classify.h` seam), sessions
  (`session*`), score history, header-only sound (`audio.h`)
- `tests/` — Catch2 unit tests + `e2e_pty.py`
- `tools/`, `scripts/` — dataset generators, benchmarks, style tooling
- `docs/` — `SPEC.md` (design + classic fidelity), `TODO.md` (living backlog),
  `training-schema.md` (row schema), `DECISION-TREE.md`, `TEST-PLAN.md`,
  `paper/PAPER.md` (system paper: architecture, experiments, what worked —
  regenerate its figures with `docs/paper/make_figs.py`),
  `score-history-design.md`, historical WP notes, `refs/` (reference
  images), `screenshots/` (README screenshots)
- `contrib/` — C4.5 R8 trainer source (external trainer subprocess)
- `legacy/` — archived 2002 C++ game; style reference only, never built
- `data/` — `golden-training.csv` seed dataset
- `sessions/` — runtime training sessions (gitignored)

## Licensing & contrib

Project code is **GPL v2 or later** (`COPYING`). All third-party pieces:

- ncurses (MIT-style) and Catch2 (BSL-1.0, tests only) are GPL-compatible.
- `aplay`/alsa-utils (GPL) is a runtime subprocess, not linked.
- The soundtrack synthesizes the Korobeiniki melody — a public-domain folk
  tune — at runtime; no audio assets are sampled from anywhere.