// gen_golden.cpp — headless heuristic bot that produces a golden training
// dataset for immediate autoplay testing (no human recording needed).
//
// Plays complete games with a greedy placement heuristic (penalises
// holes / bumpiness / stack height, rewards line clears) and records one
// training row per locked piece through the normal session mechanism
// (sessions/<name>/training.csv, SPEC §6). Placement legality uses only
// the public Game API (moveLeft/Right, rotateCW, softDrop, tick), so
// every recorded (features -> label) pair is a state the real game can
// actually reach.
//
// Usage: gen_golden [session-name] [target-rows] [seed] [max-games]
//   Defaults: golden 450 20261225 24
//
// The dataset is rewritten from scratch on every run (deterministic for
// a given seed), so regenerating is always safe.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

#include "feature_rows.h"
#include "game.h"
#include "session.h"

namespace
{

// A placement = how many rotateCW presses from the spawn orientation,
// plus the piece anchor column (Game::currentCol_) to move to.
struct Placement
{
  int presses = 0;
  int col = 0;
};

// Distinct rotation states reachable by pressing rotateCW, with the press
// count that reaches each. Enumerated on clones with the validated public
// moves, so unreachable rotations are never candidates.
std::vector<std::pair<int, tetris::Game>> rotationStates(const tetris::Game& game)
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
std::vector<int> reachableCols(tetris::Game state)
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
void moveToCol(tetris::Game& g, int col)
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

// Greedy board evaluation of the position facing the next piece. Weights
// are deliberately conservative: holes dominate (burying a piece is the
// fastest way to die), line clears pay strongly, tall stacks are nudged
// down. Tuned by observation (see docs/training-schema.md).
double scoreBoard(const tetris::Game& g, int linesAtStart)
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
  const double linesGained = static_cast<double>(g.lines() - linesAtStart);
  return 12.0 * linesGained - 2.4 * static_cast<double>(f.holes) -
         0.5 * static_cast<double>(f.bump) - 0.07 * sumH -
         0.8 * static_cast<double>(maxH);
}

// Best greedy placement for the current piece, evaluated by simulating
// every reachable (rotation, column) candidate on clones.
Placement chooseBest(const tetris::Game& game, int linesAtStart)
{
  double bestScore = -std::numeric_limits<double>::infinity();
  Placement best{0, game.currentCol()};
  for (const auto& st : rotationStates(game))
  {
    for (int col : reachableCols(st.second))
    {
      tetris::Game sim = st.second;
      int simSpawns = 0;
      sim.onSpawn = [&simSpawns](const tetris::Game&) { simSpawns++; };
      sim.onLock = nullptr;
      moveToCol(sim, col);
      int guard = 0;
      // Drop exactly ONE piece: stop as soon as the simulation spawns
      // the next one (or tops out).
      while (!sim.isGameOver() && simSpawns == 0 && guard++ < 64)
      {
        if (sim.flashing())
        {
          sim.tick();
          continue;
        }
        sim.softDrop();
      }
      double s = sim.isGameOver()
                     ? -1.0e9  // a placement that tops out is never best
                     : scoreBoard(sim, linesAtStart);
      if (s > bestScore)
      {
        bestScore = s;
        best = Placement{st.first, col};
      }
    }
  }
  return best;
}

// Apply a placement to the real game and drop the piece (flash-aware).
// spawnCount is the generator's spawn counter (chained onSpawn hook).
void applyPlacement(tetris::Game& g, const Placement& p, int& spawnCount)
{
  for (int i = 0; i < p.presses; i++)
    if (!g.rotateCW())
      break;
  moveToCol(g, p.col);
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

}  // namespace

int main(int argc, char** argv)
{
  const std::string sessionName = argc > 1 ? argv[1] : "golden";
  const int targetRows = argc > 2 ? std::atoi(argv[2]) : 450;
  const unsigned seed =
      argc > 3 ? static_cast<unsigned>(std::strtoul(argv[3], nullptr, 10))
               : 20261225u;
  const int maxGames = argc > 4 ? std::atoi(argv[4]) : 24;

  if (!tetris::isValidSessionName(sessionName))
  {
    std::fprintf(stderr, "gen_golden: invalid session name '%s'\n",
                 sessionName.c_str());
    return 2;
  }

  // Rewrite the dataset from scratch: deterministic per seed.
  tetris::ensureSession(sessionName);
  if (std::FILE* trunc = std::fopen(tetris::trainingCsvPath(sessionName).c_str(),
                                    "w"))
    std::fclose(trunc);

  int totalRows = 0;
  int gamesPlayed = 0;
  for (int g = 0; g < maxGames && totalRows < targetRows; g++)
  {
    // Seeded construction: the whole piece sequence is reproducible
    // (the one-arg Game ctor seeds from random_device, which would
    // make the first drawn piece — and thus every game — differ per run).
    tetris::Game game(0, seed + static_cast<unsigned>(g));
    tetris::SessionRecorder rec(sessionName);
    rec.attach(game);

    // Chain our spawn counter onto the recorder's hook (the recorder
    // seeds the pending row for the constructor's first spawn itself).
    int spawnCount = 0;
    const auto recSpawn = game.onSpawn;
    game.onSpawn = [&spawnCount, recSpawn](const tetris::Game& gm) {
      spawnCount++;
      if (recSpawn)
        recSpawn(gm);
    };

    while (!game.isGameOver())
      applyPlacement(game, chooseBest(game, game.lines()), spawnCount);

    gamesPlayed++;
    totalRows += static_cast<int>(rec.rowsWritten());
    std::printf("game %d: %zu rows, %d lines, score %d\n", g + 1,
                rec.rowsWritten(), game.lines(), game.score());
  }

  std::printf("gen_golden: %d rows in %d games -> session '%s' (%s)\n",
              totalRows, gamesPlayed, sessionName.c_str(),
              tetris::trainingCsvPath(sessionName).c_str());
  if (totalRows < targetRows)
  {
    std::fprintf(stderr,
                 "gen_golden: warning: only %d of %d target rows "
                 "(raise max-games)\n",
                 totalRows, targetRows);
    return 1;
  }
  return 0;
}