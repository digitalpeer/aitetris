// placement.h — shared placement primitives for the headless tools
// (gen_golden, gen_search, bench_autoplay).
//
// Placement legality uses only the public Game API (moveLeft/moveRight,
// rotateCW, softDrop, tick), so every enumerated (features -> label) pair is
// a state the real game can reach. Header-only; tool-local by design.
#ifndef TETRIS_PLACEMENT_TOOLS_H
#define TETRIS_PLACEMENT_TOOLS_H

#include "feature_rows.h"
#include "game.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <random>
#include <sstream>
#include <utility>
#include <vector>

// Reservoir tie-break among equally-scored placements: keeps the choice
// uniform-over-ties while staying deterministic for a fixed seed. Identical
// boards produce bit-identical doubles (same computation order), so exact
// == comparison is safe here. Fixes the gen_golden orient bias: on flat
// boards every placement ties, and a strict `>` chooser always keeps the
// first (orient classes 0/1 for T/J/L, never 2/3).
struct TieBreaker
{
  std::mt19937 rng;
  long long bestKey = 0;

  explicit TieBreaker(unsigned seed) : rng(seed)
  {
  }

  // 0 = reservoir (default): uniform over exact ties, deterministic for a
  // fixed seed. 1 = lex (AITETRIS_TIEBREAK=lex): deterministic canonical
  // total order over placements (no seed argument needed). A/B measured
  // 2026-12-26 (50K-row gen_golden, seed 12345, both policies): orient
  // and hcol label histograms are identical within noise, so the tie-break
  // policy is not a data lever; reservoir stays default and lex exists
  // for seed-free reproducibility / A/B experiments.
  static int policy()
  {
    static const int p = []() {
      const char* e = std::getenv("AITETRIS_TIEBREAK");
      return (e != nullptr && std::strcmp(e, "lex") == 0) ? 1 : 0;
    }();
    return p;
  }

  // Returns true when `score` should replace the current best.
  // `orderKey` gives placements a total order (e.g. presses*width+col);
  // only the lex policy uses it.
  bool better(double score, double bestScore, int& tieCount,
              long long orderKey = 0)
  {
    if (score > bestScore)
    {
      tieCount = 1;
      bestKey = orderKey;
      return true;
    }

    if (score == bestScore)
    {
      tieCount++;
      if (policy() == 1)
      {
        if (orderKey < bestKey)
        {
          bestKey = orderKey;
          return true;
        }

        return false;
      }

      std::uniform_int_distribution<int> pick(0, tieCount - 1);
      return pick(rng) == 0;
    }

    return false;
  }
};

// A placement = how many rotateCW presses from the spawn orientation,
// plus the piece anchor column (Game::currentCol) to move to.
struct Placement
{
  int presses = 0;
  int col = 0;
};

// Distinct rotation states reachable by pressing rotateCW, with the press
// count that reaches each. Enumerated on clones with the validated public
// moves, so unreachable rotations are never candidates.
inline std::vector<std::pair<int, tetris::Game>> rotationStates(
    const tetris::Game& game)
{
  std::vector<std::pair<int, tetris::Game>> states;
  tetris::Game r = game;
  states.emplace_back(0, r);
  // Accumulate presses: each iteration rotates the PREVIOUS state once,
  // so a 4-rotation piece yields rotations 0..3. (An earlier version
  // re-copied the spawn state every iteration, which collapsed the
  // enumeration to {0,1} and starved the teacher/tree of orient 2/3;
  // fixed 2026-12-26 after an external review caught it.)
  for (int presses = 1; presses <= 4; presses++)
  {
    if (!r.rotateCW())
      break;
    bool seen = false;
    for (const auto& st : states)
      if (st.second.currentRotation() == r.currentRotation())
      {
        seen = true;
        break;
      }

    if (seen)
      break;  // rotation cycle closed
    states.emplace_back(presses, r);
  }

  return states;
}

// All anchor columns reachable from a rotation state by horizontal moves.
inline std::vector<int> reachableCols(tetris::Game state)
{
  std::vector<int> cols;
  while (state.moveLeft())
  {
  }

  cols.push_back(state.currentCol());
  while (state.moveRight())
    cols.push_back(state.currentCol());
  return cols;
}

// Move a game's active piece to an anchor column (validated moves only).
inline void moveToCol(tetris::Game& g, int col)
{
  int guard = 0;
  while (g.currentCol() != col && guard++ < 32)
  {
    if (g.currentCol() < col)
    {
      if (!g.moveRight())
        break;
    }
    else
    {
      if (!g.moveLeft())
        break;
    }
  }
}

// Move until the piece's *left-edge* column equals target. Labels store
// hcol as the left-edge column, not the anchor column: footprints wider
// than one column shift the mapping, so the goal must be applied on the
// left edge. Walls clamp (moveLeft/Right return false).
inline void moveToHcol(tetris::Game& g, int targetHcol)
{
  int guard = 0;
  while (tetris::leftEdgeColumn(g.currentPiece(), g.currentCol(),
                                g.currentRotation()) != targetHcol &&
         guard++ < 32)
  {
    const int cur = tetris::leftEdgeColumn(g.currentPiece(), g.currentCol(),
                                           g.currentRotation());
    if (cur < targetHcol)
    {
      if (!g.moveRight())
        break;
    }
    else
    {
      if (!g.moveLeft())
        break;
    }
  }
}

// Greedy board evaluation of the position facing the next piece. Weights
// are deliberately conservative: holes dominate (burying a piece is the
// fastest way to die), line clears pay strongly, tall stacks are nudged
// down. Tuned by observation (see docs/training-schema.md).
// Overridable for weight searches: AITETRIS_EVAL_W="lines,holes,bump,
// sumH,maxH" (five non-negative numbers); defaults = the tuned values.
inline double evalWeight(int i)
{
  static double w[5] = {12.0, 2.4, 0.5, 0.07, 0.8};
  static bool init = false;
  if (!init)
  {
    init = true;
    const char* env = std::getenv("AITETRIS_EVAL_W");
    if (env != nullptr)
    {
      std::istringstream ss(env);
      for (int k = 0; k < 5; k++)
      {
        double v = w[k];
        ss >> v;
        w[k] = v;
      }
    }
  }

  return w[i];
}

inline double scoreBoard(const tetris::Game& g, int linesAtStart)
{
  tetris::FeatureRow f;
  tetris::extractSpawnFeatures(g, f);
  double sumH = 0.0;
  int maxH = 0;
  for (int c = 0; c < 10; c++)
  {
    sumH += static_cast<double>(f.heights[c]);
    if (f.heights[c] > maxH)
      maxH = f.heights[c];
  }

  const double linesGained =
      static_cast<double>(g.lines() - linesAtStart);
  return evalWeight(0) * linesGained - evalWeight(1) * static_cast<double>(f.holes) -
         evalWeight(2) * static_cast<double>(f.bump) -
         evalWeight(3) * sumH - evalWeight(4) * maxH;
}

// Soft-drop the active piece until it locks (next spawn) or the game ends.
// `spawnCount` is the caller's spawn counter, chained on the game's
// onSpawn hook; the loop exits when the hook fires (piece locked) or the
// game tops out. Flash frames are waited out with tick().
inline void dropOne(tetris::Game& g, int& spawnCount)
{
  const int before = spawnCount;
  int guard = 0;
  while (!g.isGameOver() && spawnCount == before && guard++ < 64)
  {
    if (g.flashing())
    {
      g.tick();
      continue;
    }

    g.softDrop();
  }
}

// ---- Teacher policy: the "perfect player" search (2026-12-26) ----
//
// Exhaustive greedy search over every legal placement of the current
// piece (all reachable rotations x reachable anchor columns), scored by
// scoreBoard on the resulting board. With g_teacherPly >= 2 the score
// adds the best placement of the NEXT piece (1-piece lookahead). This is
// the policy that generated the golden training labels (gen_dagger) and
// the one `--actor search` (UI autoplay + bench) uses as the built-in
// perfect player. The headless tools keep their own local copies of the
// same policy; this is the shared one for src/ consumers.

inline int g_teacherPly = 2;

inline double placementValue(const tetris::Game& game, const Placement& p,
                             int linesAtStart)
{
  tetris::Game sim = game;
  int sSpawns = 0;
  sim.onSpawn = [&sSpawns](const tetris::Game&) { sSpawns++; };
  sim.onLock = nullptr;
  for (int i = 0; i < p.presses; i++)
    if (!sim.rotateCW())
      break;
  moveToCol(sim, p.col);
  dropOne(sim, sSpawns);
  if (sim.isGameOver())
    return -1.0e9;
  const double s1 = scoreBoard(sim, linesAtStart);
  if (g_teacherPly <= 1)
    return s1;

  // Feedback §3: the 2nd-ply term counts lines relative to the board
  // AFTER the first placement, so every line clear is counted exactly
  // once overall (both terms previously shared linesAtStart, which
  // double-counted the first placement's clears).
  const int linesAfterFirst = sim.lines();
  double best2 = -std::numeric_limits<double>::infinity();
  for (const auto& nst : rotationStates(sim))
  {
    for (int ncol : reachableCols(nst.second))
    {
      tetris::Game sim2 = nst.second;
      int nSpawns = 0;
      sim2.onSpawn = [&nSpawns](const tetris::Game&) { nSpawns++; };
      sim2.onLock = nullptr;
      moveToCol(sim2, ncol);
      dropOne(sim2, nSpawns);
      if (sim2.isGameOver())
        continue;
      const double s2 = scoreBoard(sim2, linesAfterFirst);
      if (s2 > best2)
        best2 = s2;
    }
  }

  if (best2 == -std::numeric_limits<double>::infinity())
    return -1.0e9;
  return s1 + best2;
}

inline Placement chooseBestTeacher(const tetris::Game& game, int linesAtStart,
                                   TieBreaker& tb)
{
  double bestScore = -std::numeric_limits<double>::infinity();
  int tieCount = 0;
  Placement best{0, game.currentCol()};
  for (const auto& st : rotationStates(game))
  {
    for (int col : reachableCols(st.second))
    {
      const double s =
          placementValue(game, Placement{st.first, col}, linesAtStart);
      if (tb.better(s, bestScore, tieCount,
                    static_cast<long long>(st.first) * tetris::kBoardWidth +
                        col))
      {
        bestScore = s;
        best = Placement{st.first, col};
      }
    }
  }

  return best;
}

inline int rotationAfterPresses(const tetris::Game& game, int presses)
{
  tetris::Game tmp = game;
  for (int i = 0; i < presses; i++)
    if (!tmp.rotateCW())
      break;
  return tmp.currentRotation();
}

#endif  // TETRIS_PLACEMENT_TOOLS_H