// gen_search.cpp — search-based labeler (training-data generator).
//
// Same CSV schema and seeded-game skeleton as gen_golden, but the label
// for each spawn state is chosen by 1-piece lookahead: for every legal
// placement of the current piece we simulate the lock, then optimally place
// the NEXT piece (greedy inner policy over the same scoreBoard) and value
// the resulting two-piece board. The tree trained on this dataset learns to
// internalise that lookahead in a single forward pass — policy
// distillation / imitation learning (docs/DECISION-TREE.md §7). This does
// not change the model at inference time: it stays a 1-ply decision tree.
//
// Tie-breaks among equally-good placements use a seeded reservoir, so
// orientation-class coverage is exercised instead of always picking the
// first best (the gen_golden orient bias).
//
// usage: gen_search <session> <targetRows> <seed> <games>
#include "feature_rows.h"
#include "game.h"
#include "placement.h"
#include "runlog.h"
#include "session.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <string>
#include <vector>

namespace
{

// Value of placing the current piece at (presses, col), including 1-piece
// lookahead: scoreBoard(after current piece) + scoreBoard(after current
// piece AND the next piece placed optimally). gamma = 1.0 — both terms
// reward the same board-quality features; the sum simply weights the
// two-piece state more heavily than the one-piece state.
double placementValue(const tetris::Game& game, const Placement& p,
                      int linesAtStart)
{
  tetris::Game sim = game;
  int simSpawns = 0;
  sim.onSpawn = [&simSpawns](const tetris::Game&) { simSpawns++; };
  sim.onLock = nullptr;
  for (int i = 0; i < p.presses; i++)
    if (!sim.rotateCW())
      break;
  moveToCol(sim, p.col);
  dropOne(sim, simSpawns);
  if (sim.isGameOver())
    return -1.0e9;  // a placement that tops out is never best
  const double s1 = scoreBoard(sim, linesAtStart);

  // Inner ply: the best placement of the *next* piece on the resulting
  // board. sim's current piece is now the next piece; enumerate its
  // rotations/columns the same way.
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
      const double s2 = scoreBoard(sim2, linesAtStart);
      if (s2 > best2)
        best2 = s2;
    }
  }
  if (best2 == -std::numeric_limits<double>::infinity())
    return -1.0e9;  // every next-piece placement tops out
  return s1 + best2;
}

// Best placement for the current piece under 1-piece lookahead.
Placement chooseBest(const tetris::Game& game, int linesAtStart,
                     TieBreaker& tb)
{
  double bestScore = -std::numeric_limits<double>::infinity();
  int tieCount = 0;
  Placement best{0, game.currentCol()};
  for (const auto& st : rotationStates(game))
  {
    for (int col : reachableCols(st.second))
    {
      const double s = placementValue(game, Placement{st.first, col},
                                      linesAtStart);
      if (tb.better(s, bestScore, tieCount))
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
  dropOne(g, spawnCount);
}

}  // namespace

int main(int argc, char** argv)
{
  const std::string sessionName = argc > 1 ? argv[1] : "search";
  const int targetRows = argc > 2 ? std::atoi(argv[2]) : 450;
  const unsigned seed =
      argc > 3 ? static_cast<unsigned>(std::strtoul(argv[3], nullptr, 10))
               : 20261225u;
  const int maxGames = argc > 4 ? std::atoi(argv[4]) : 24;

  tetris::runlogInit("gen_search");
  tetris::runlog("args session=%s targetRows=%d seed=%u games=%d log=%s",
                 sessionName.c_str(), targetRows, seed, maxGames,
                 tetris::runlogPath().c_str());

  if (!tetris::isValidSessionName(sessionName))
  {
    std::fprintf(stderr, "gen_search: invalid session name '%s'\n",
                 sessionName.c_str());
    return 2;
  }

  // Rewrite the dataset from scratch: deterministic per seed.
  tetris::ensureSession(sessionName);
  if (std::FILE* trunc = std::fopen(tetris::trainingCsvPath(sessionName).c_str(),
                                    "w"))
    std::fclose(trunc);

  TieBreaker tb(seed);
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
      applyPlacement(game, chooseBest(game, game.lines(), tb), spawnCount);

    gamesPlayed++;
    totalRows += static_cast<int>(rec.rowsWritten());
    std::printf("game %d: %zu rows, %d lines, score %d\n", g + 1,
                rec.rowsWritten(), game.lines(), game.score());
    tetris::runlog("game %d: rows=%zu lines=%d score=%d", g + 1,
                   rec.rowsWritten(), game.lines(), game.score());
  }

  std::printf("gen_search: %d rows in %d games -> session '%s' (%s)\n",
              totalRows, gamesPlayed, sessionName.c_str(),
              tetris::trainingCsvPath(sessionName).c_str());
  tetris::runlog("done rows=%d games=%d path=%s", totalRows, gamesPlayed,
                 tetris::trainingCsvPath(sessionName).c_str());
  if (totalRows < targetRows)
  {
    std::fprintf(stderr,
                 "gen_search: warning: only %d of %d target rows "
                 "(raise max-games)\n",
                 totalRows, targetRows);
    return 1;
  }
  return 0;
}