// gen_golden.cpp — heuristic-bot training-data generator (greedy baseline).
//
// Plays seeded games and records every spawn state as a training row
// (sessions/<name>/training.csv, SPEC §6). Placement legality uses only
// the public Game API (moveLeft/Right, rotateCW, softDrop, tick), so
// every recorded (features -> label) pair is a state the real game can
// reach.
//
// The label is the GREEDY best placement (scoreBoard over all reachable
// rotations/columns). For a 1-piece-lookahead labeler see gen_search.cpp.
//
// Tie-breaks among equally-good placements use a seeded reservoir
// (placement.h), so orientation-class coverage is exercised instead of
// always picking the first best (the old strict `>` chooser never let
// T/J/L reach orient classes 2/3 on flat boards).
//
// usage: gen_golden <session> <targetRows> <seed> <games>
#include "feature_rows.h"
#include "game.h"
#include "placement.h"
#include "runlog.h"
#include "session.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

namespace
{

// Best greedy placement for the current piece, evaluated by simulating
// every reachable (rotation, column) candidate on clones. Ties are broken
// by the seeded reservoir (TieBreaker), not by first-wins.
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
      tetris::Game sim = st.second;
      int simSpawns = 0;
      sim.onSpawn = [&simSpawns](const tetris::Game&) { simSpawns++; };
      sim.onLock = nullptr;
      moveToCol(sim, col);
      dropOne(sim, simSpawns);
      double s = sim.isGameOver()
                     ? -1.0e9  // a placement that tops out is never best
                     : scoreBoard(sim, linesAtStart);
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
  const std::string sessionName = argc > 1 ? argv[1] : "golden";
  const int targetRows = argc > 2 ? std::atoi(argv[2]) : 450;
  const unsigned seed =
      argc > 3 ? static_cast<unsigned>(std::strtoul(argv[3], nullptr, 10))
               : 20261225u;
  const int maxGames = argc > 4 ? std::atoi(argv[4]) : 24;

  tetris::runlogInit("gen_golden");
  tetris::runlog("args session=%s targetRows=%d seed=%u games=%d log=%s",
                 sessionName.c_str(), targetRows, seed, maxGames,
                 tetris::runlogPath().c_str());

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

  std::printf("gen_golden: %d rows in %d games -> session '%s' (%s)\n",
              totalRows, gamesPlayed, sessionName.c_str(),
              tetris::trainingCsvPath(sessionName).c_str());
  tetris::runlog("done rows=%d games=%d path=%s", totalRows, gamesPlayed,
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