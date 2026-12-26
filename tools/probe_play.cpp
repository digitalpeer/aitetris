// probe_play.cpp — diagnostic: play-time agreement between the tree actor
// and the 2-ply teacher.
//
// Plays N games with the trained tree as actor (same apply path as
// bench_autoplay). At every spawn it computes the teacher's choice
// (2-ply search, same code as gen_dagger) and compares with the tree's
// prediction. Reports agreement rates, per-piece breakdown, and class
// histograms so we can see WHERE the tree diverges and whether its
// predicted-class distribution is degenerate.
//
// usage: probe_play <session> <games> [level] [seedBase]
#include "c50.h"
#include "feature_rows.h"
#include "game.h"
#include "placement.h"
#include "runlog.h"
#include "session.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <string>
#include <vector>

// ---- teacher (verbatim from gen_dagger.cpp) ----
namespace
{

double placementValue(const tetris::Game& game, Placement p,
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
    return -1.0e9;
  return s1 + best2;
}

Placement chooseBestTeacher(const tetris::Game& game, int linesAtStart,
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
      if (tb.better(s, bestScore, tieCount))
      {
        bestScore = s;
        best = Placement{st.first, col};
      }
    }
  }
  return best;
}

int rotationAfterPresses(const tetris::Game& game, int presses)
{
  tetris::Game tmp = game;
  for (int i = 0; i < presses; i++)
    if (!tmp.rotateCW())
      break;
  return tmp.currentRotation();
}

}  // namespace

int main(int argc, char** argv)
{
  const std::string sessionName = argc > 1 ? argv[1] : "golden";
  const int games = argc > 2 ? std::atoi(argv[2]) : 20;
  const int level = argc > 3 ? std::atoi(argv[3]) : 0;
  const unsigned seedBase =
      argc > 4 ? static_cast<unsigned>(std::strtoul(argv[4], nullptr, 10))
               : 20261225u;

  tetris::runlogInit("probe_play");
  if (!tetris::isValidSessionName(sessionName))
  {
    std::fprintf(stderr, "probe_play: invalid session '%s'\n",
                 sessionName.c_str());
    return 2;
  }

  tetris::C50Tools tools;
  std::string toolsErr;
  if (!tetris::findC50Tools(tools, toolsErr))
  {
    std::fprintf(stderr, "probe_play: %s\n", toolsErr.c_str());
    return 2;
  }
  tetris::Predictor predictor(tools, tetris::sessionDir(sessionName),
                              "model");
  if (!predictor.alive())
  {
    std::fprintf(stderr, "probe_play: session '%s' has no usable model\n",
                 sessionName.c_str());
    return 2;
  }

  TieBreaker tb(20261225u);

  long totalStates = 0;
  long orientAgree = 0;
  long hcolAgree = 0;
  long bothAgree = 0;
  // per-piece: {states, orientAgree, hcolAgree, bothAgree}
  std::map<int, std::array<long, 4>> perPiece;
  // class histograms: teacher label vs tree prediction
  std::map<std::string, long> teacherHist;
  std::map<std::string, long> treeHist;
  long totalPieces = 0;
  long totalLines = 0;
  int maxPieces = 0;

  for (int g = 0; g < games; g++)
  {
    tetris::Game game(level, seedBase + static_cast<unsigned>(g));
    int spawnCount = 0;
    int goalOrient = 0;
    int goalHcol = 0;
    game.onSpawn = [&](const tetris::Game&) { spawnCount++; };

    while (!game.isGameOver())
    {
      tetris::FeatureRow row;
      tetris::extractSpawnFeatures(game, row);

      // Teacher's choice for this state.
      const Placement tp = chooseBestTeacher(game, game.lines(), tb);
      const int trot = rotationAfterPresses(game, tp.presses);
      const int tOrient = tetris::orientClass(game.currentPiece(), trot);
      const int tHcol =
          tetris::leftEdgeColumn(game.currentPiece(), tp.col, trot);

      // Tree's choice.
      const std::string cls = predictor.classify(row);
      int aOrient = tetris::orientClass(game.currentPiece(),
                                         game.currentRotation());
      int aHcol = tetris::leftEdgeColumn(game.currentPiece(),
                                          game.currentCol(),
                                          game.currentRotation());
      if (cls.size() == 2)
      {
        int a = cls[0] - '0';
        int b = cls[1] - '0';
        if (a >= 0 && a < tetris::numOrientClasses(game.currentPiece()))
          aOrient = a;
        if (b >= 0 && b < tetris::kBoardWidth)
          aHcol = b;
      }

      totalStates++;
      auto& pp = perPiece[game.currentPiece()];
      pp[0]++;
      if (aOrient == tOrient)
      {
        orientAgree++;
        pp[1]++;
      }
      if (aHcol == tHcol)
      {
        hcolAgree++;
        pp[2]++;
      }
      if (aOrient == tOrient && aHcol == tHcol)
      {
        bothAgree++;
        pp[3]++;
      }
      {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%d%d", tOrient, tHcol);
        teacherHist[buf]++;
        std::snprintf(buf, sizeof buf, "%s", cls.c_str());
        treeHist[cls.size() == 2 ? buf : "invalid"]++;
      }

      // Apply the tree's choice (same path as bench_autoplay).
      goalOrient = aOrient;
      goalHcol = aHcol;
      int presses = 0;
      while (presses < 4 &&
             tetris::orientClass(game.currentPiece(),
                                 game.currentRotation()) != goalOrient)
      {
        if (!game.rotateCW())
          break;
        presses++;
      }
      moveToHcol(game, goalHcol);
      const int before = spawnCount;
      dropOne(game, spawnCount);
      if (spawnCount == before && !game.isGameOver())
      {
        int g2 = 0;
        while (!game.isGameOver() && spawnCount == before && g2++ < 64)
        {
          if (game.flashing())
          {
            game.tick();
            continue;
          }
          game.softDrop();
        }
      }
    }
    totalPieces += spawnCount;
    totalLines += game.lines();
    if (spawnCount > maxPieces)
      maxPieces = spawnCount;
  }

  std::printf("games=%d states=%ld meanPieces=%.1f maxPieces=%d "
              "lines/piece=%.4f\n",
              games, totalStates,
              static_cast<double>(totalPieces) / games, maxPieces,
              totalPieces ? static_cast<double>(totalLines) / totalPieces
                          : 0.0);
  std::printf("agreement: orient=%.2f%% hcol=%.2f%% both=%.2f%%\n",
              100.0 * orientAgree / totalStates,
              100.0 * hcolAgree / totalStates,
              100.0 * bothAgree / totalStates);
  std::printf("per-piece (piece: states orient%% hcol%% both%%):\n");
  for (const auto& kv : perPiece)
  {
    const auto& v = kv.second;
    std::printf("  %d: %ld  %.1f  %.1f  %.1f\n", kv.first, v[0],
                100.0 * v[1] / v[0], 100.0 * v[2] / v[0],
                100.0 * v[3] / v[0]);
  }
  std::printf("teacher classes: %zu distinct\n", teacherHist.size());
  std::printf("tree classes: %zu distinct\n", treeHist.size());
  // Top teacher classes vs tree predictions for the same pieces? Just dump
  // both histograms sorted by count.
  auto dump = [](const char* name,
                 const std::map<std::string, long>& h) {
    std::printf("%s:\n", name);
    std::vector<std::pair<long, std::string>> v;
    for (const auto& kv : h)
      v.push_back({kv.second, kv.first});
    std::sort(v.begin(), v.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    long shown = 0;
    for (const auto& kv : v)
    {
      std::printf("  %s: %ld\n", kv.second.c_str(), kv.first);
      if (++shown >= 25)
        break;
    }
  };
  dump("teacher", teacherHist);
  dump("tree", treeHist);
  return 0;
}
