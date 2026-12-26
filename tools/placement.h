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
  explicit TieBreaker(unsigned seed) : rng(seed)
  {
  }
  // Returns true when `score` should replace the current best.
  bool better(double score, double bestScore, int& tieCount)
  {
    if (score > bestScore)
    {
      tieCount = 1;
      return true;
    }
    if (score == bestScore)
    {
      tieCount++;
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
  tetris::Game spawn = game;
  states.emplace_back(0, spawn);
  for (int presses = 1; presses <= 4; presses++)
  {
    tetris::Game r = spawn;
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

#endif  // TETRIS_PLACEMENT_TOOLS_H