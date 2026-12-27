// gen_evaldata.cpp — evaluator-tree dataset generator (feedback §2).
//
// The evaluator formulation: instead of learning the pre-state argmax
// class (orient+hcol), learn the map board -> teacher value. For every
// spawn state of a seeded teacher trajectory (the same 1-ply greedy
// policy that generated the golden labels) we enumerate ALL legal
// placements, simulate the lock, and record the RESULTING board (h0..h9,
// holes, bump) labelled with the decile bin of the teacher's scoreBoard
// value. piece/next are written as 0 so the trainer drops them as
// constant columns; the grade rides in the hcol digit (the orient digit
// is always 0), giving 10 classes "00".."09" with zero trainer changes.
//
// usage: gen_evaldata <session> <targetStates> <seed> <maxGames>
#include "feature_rows.h"
#include "game.h"
#include "placement.h"
#include "runlog.h"
#include "session.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

namespace
{

// 1-ply greedy teacher — the same policy that generated the golden
// labels (gen_golden's local chooser, copied here so evaluator
// trajectories visit the same states as the classifier's training set).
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
  const std::string sessionName = argc > 1 ? argv[1] : "evaltb";
  const int targetStates = argc > 2 ? std::atoi(argv[2]) : 20000;
  const unsigned seed =
      argc > 3 ? static_cast<unsigned>(std::strtoul(argv[3], nullptr, 10))
               : 20261225u;
  const int maxGames = argc > 4 ? std::atoi(argv[4]) : 64;

  tetris::runlogInit("gen_evaldata");
  tetris::runlog("args session=%s targetStates=%d seed=%u games=%d log=%s",
                 sessionName.c_str(), targetStates, seed, maxGames,
                 tetris::runlogPath().c_str());

  if (!tetris::isValidSessionName(sessionName))
  {
    std::fprintf(stderr, "gen_evaldata: invalid session name '%s'\n",
                 sessionName.c_str());
    return 2;
  }

  // Rewrite the dataset from scratch: deterministic per seed.
  tetris::ensureSession(sessionName);
  if (std::FILE* trunc =
          std::fopen(tetris::trainingCsvPath(sessionName).c_str(), "w"))
    std::fclose(trunc);

  // Buffer (row, teacher score) pairs; grades are assigned after the
  // decile boundaries are known (equal-frequency bins over the score
  // distribution of all candidate boards).
  std::vector<tetris::FeatureRow> rows;
  std::vector<double> scores;
  rows.reserve(static_cast<size_t>(targetStates) * 24);
  scores.reserve(static_cast<size_t>(targetStates) * 24);

  TieBreaker tb(seed);
  int states = 0;
  int gamesPlayed = 0;
  for (int g = 0; g < maxGames && states < targetStates; g++)
  {
    // Seeded construction: the whole piece sequence is reproducible
    // (the one-arg Game ctor seeds from random_device, which would
    // make the first drawn piece — and thus every game — differ per run).
    tetris::Game game(0, seed + static_cast<unsigned>(g));
    int spawnCount = 0;
    game.onSpawn = [&spawnCount](const tetris::Game&) { spawnCount++; };

    while (!game.isGameOver())
    {
      // Record every legal placement's resulting board for this state.
      const int linesAtStart = game.lines();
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
          if (sim.isGameOver())
            continue;  // a placement that tops out is never a candidate
          tetris::FeatureRow row;
          tetris::extractSpawnFeatures(sim, row);
          row.piece = 0;   // constant: the trainer drops the column
          row.next = 0;
          row.orient = 0;  // the grade rides in the hcol digit
          row.hcol = 0;    // filled in after decile binning
          row.level = 0;
          row.lines = sim.lines() - linesAtStart;
          rows.push_back(row);
          scores.push_back(scoreBoard(sim, linesAtStart));
        }
      }

      states++;
      applyPlacement(game, chooseBest(game, linesAtStart, tb), spawnCount);
    }

    gamesPlayed++;
    std::printf("game %d: states=%d lines=%d score=%d\n", g + 1, states,
                game.lines(), game.score());
    tetris::runlog("game %d: states=%d lines=%d score=%d", g + 1, states,
                   game.lines(), game.score());
  }

  if (rows.empty())
  {
    std::fprintf(stderr, "gen_evaldata: no rows generated\n");
    return 1;
  }

  // Decile boundaries over the score distribution: 9 boundaries ->
  // 10 equal-frequency grade bins 0..9. A score equal to a boundary
  // falls in the lower bin (lower_bound counts strictly-smaller
  // boundaries).
  std::vector<double> sorted = scores;
  std::sort(sorted.begin(), sorted.end());
  std::vector<double> bounds;
  for (int k = 1; k <= 9; k++)
    bounds.push_back(sorted[static_cast<size_t>(k) * sorted.size() / 10]);

  std::vector<int> hist(10, 0);
  std::FILE* out = std::fopen(tetris::trainingCsvPath(sessionName).c_str(),
                              "a");
  if (out == nullptr)
  {
    std::fprintf(stderr, "gen_evaldata: cannot write '%s'\n",
                 tetris::trainingCsvPath(sessionName).c_str());
    return 1;
  }

  for (size_t i = 0; i < rows.size(); i++)
  {
    rows[i].hcol = static_cast<int>(
        std::lower_bound(bounds.begin(), bounds.end(), scores[i]) -
        bounds.begin());
    hist[rows[i].hcol]++;
    std::fprintf(out, "%s\n", tetris::rowToCsv(rows[i]).c_str());
  }

  std::fclose(out);

  std::printf("gen_evaldata: %d states, %zu rows in %d games -> session "
              "'%s' (%s)\n",
              states, rows.size(), gamesPlayed, sessionName.c_str(),
              tetris::trainingCsvPath(sessionName).c_str());
  std::printf("grade histogram:");
  for (int k = 0; k < 10; k++)
    std::printf(" %d", hist[k]);
  std::printf("\nscore range: [%.1f, %.1f] median %.1f\n", sorted.front(),
              sorted.back(), sorted[sorted.size() / 2]);
  tetris::runlog("done states=%d rows=%zu games=%d path=%s", states,
                 rows.size(), gamesPlayed,
                 tetris::trainingCsvPath(sessionName).c_str());
  if (states < targetStates)
  {
    std::fprintf(stderr,
                 "gen_evaldata: warning: only %d of %d target states "
                 "(raise max-games)\n",
                 states, targetStates);
    return 1;
  }

  return 0;
}