// gen_dagger.cpp — DAgger-style dataset round (user request 2026-12-26:
// "improve the tree; a good tree should play almost forever").
//
// The ACTOR is the session's current tree policy (Predictor): every piece
// is placed by rotating to the predicted orientation class, sliding to the
// predicted left-edge column and dropping. Every spawn state the actor
// visits is labelled by the 2-ply search teacher (same search as
// gen_search) and appended to the session CSV. Aggregating several rounds
// closes the distribution shift between the states the tree meets in play
// and the states its training set was drawn from: imitation learning only
// improves the policy when the data covers the states the policy visits.
//
// usage: gen_dagger <session> <targetRows> <seed> <maxGames>
#include "c45.h"
#include "feature_rows.h"
#include "game.h"
#include "placement.h"
#include "runlog.h"
#include "session.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

namespace
{

// ---- 2-ply search teacher (identical to gen_search's labeler) ----


// Rotation index reached by pressing rotateCW `presses` times from spawn.

}  // namespace

int main(int argc, char** argv)
{
  const std::string sessionName = argc > 1 ? argv[1] : "dagger";
  const int targetRows = argc > 2 ? std::atoi(argv[2]) : 50000;
  const unsigned seed =
      argc > 3 ? static_cast<unsigned>(std::strtoul(argv[3], nullptr, 10))
               : 20261225u;
  const int maxGames = argc > 4 ? std::atoi(argv[4]) : 100000;

  tetris::runlogInit("gen_dagger");
  tetris::runlog("args session=%s targetRows=%d seed=%u games=%d log=%s",
                 sessionName.c_str(), targetRows, seed, maxGames,
                 tetris::runlogPath().c_str());

  if (!tetris::isValidSessionName(sessionName))
  {
    std::fprintf(stderr, "gen_dagger: invalid session name '%s'\n",
                 sessionName.c_str());
    return 2;
  }

  tetris::C45Tools tools;
  std::string toolsErr;
  if (!tetris::findC45Tools(tools, toolsErr))
  {
    std::fprintf(stderr, "gen_dagger: %s\n", toolsErr.c_str());
    return 2;
  }

  tetris::Predictor predictor(tools, tetris::sessionDir(sessionName),
                              "model");
  if (!predictor.alive())
  {
    std::fprintf(stderr, "gen_dagger: session '%s' has no usable model; "
                         "train one first (session retrain)\n",
                 sessionName.c_str());
    return 2;
  }

  TieBreaker tb(seed);
  tetris::ensureSession(sessionName);
  long rowsWritten = 0;
  int gamesPlayed = 0;
  for (int g = 0; gamesPlayed < maxGames && rowsWritten < targetRows; g++)
  {
    tetris::Game game(0, seed + static_cast<unsigned>(g));
    int spawnCount = 0;
    game.onSpawn = [&spawnCount](const tetris::Game&) { spawnCount++; };

    while (!game.isGameOver())
    {
      // Features of the piece about to be played (actor's view).
      tetris::FeatureRow row;
      tetris::extractSpawnFeatures(game, row);

      // Teacher label for this state (2-ply search).
      const Placement tp =
          chooseBestTeacher(game, game.lines(), tb);
      const int rot = rotationAfterPresses(game, tp.presses);
      row.orient = tetris::orientClass(game.currentPiece(), rot);
      row.hcol = tetris::leftEdgeColumn(game.currentPiece(), tp.col, rot);

      // Actor places the piece: rotate to the predicted class, slide to
      // the predicted left-edge column, drop.
      std::string cls = predictor.classify(row);
      int goalOrient = tetris::orientClass(game.currentPiece(),
                                           game.currentRotation());
      int goalHcol = tetris::leftEdgeColumn(game.currentPiece(),
                                             game.currentCol(),
                                             game.currentRotation());
      if (cls.size() == 2)
      {
        int a = cls[0] - '0';
        int b = cls[1] - '0';
        if (a < 0 || a >= tetris::numOrientClasses(game.currentPiece()))
          a = goalOrient;
        if (b < 0 || b >= tetris::kBoardWidth)
          b = goalHcol;
        goalOrient = a;
        goalHcol = b;
      }

      int presses = 0;
      while (presses < 4 &&
             tetris::orientClass(game.currentPiece(), game.currentRotation()) !=
                 goalOrient)
      {
        if (!game.rotateCW())
          break;
        presses++;
      }

      moveToHcol(game, goalHcol);
      const int linesBefore = game.lines();
      dropOne(game, spawnCount);
      row.level = game.level();
      row.lines = game.lines() - linesBefore;
      tetris::appendTrainingRow(sessionName, row);
      rowsWritten++;
    }

    gamesPlayed++;
    std::printf("game %d: %ld rows total, %d lines, score %d\n", g + 1,
                rowsWritten, game.lines(), game.score());
  }

  std::printf("gen_dagger: %ld rows in %d games -> session '%s'\n",
              rowsWritten, gamesPlayed, sessionName.c_str());
  return 0;
}