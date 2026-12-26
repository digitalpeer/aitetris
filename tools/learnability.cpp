// learnability.cpp — decisive experiment: can C4.5 learn the teacher's
// placement function from feature-vector samples at all?
//
// Env: AITETRIS_TEACHER_PLY=1 makes the teacher 1-ply (argmax s1 only).
//
// Modes:
//   collect-teacher <session> <games> <out.csv> [seed]
//       Play games with the 2-ply teacher as actor; append one row per
//       spawn (features -> teacher label) to out.csv.
//   collect-tree <session> <games> <out.csv> [seed]
//       Play games with the trained tree as actor; same row format.
//   splithalf <in.csv> <opts...>
//       Shuffle rows, split 50/50, train C4.5 on half A (via trainC50),
//       evaluate the trained predictor on half B; report agreement.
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
#include <memory>
#include <random>
#include <string>
#include <vector>

// ---- teacher (verbatim from gen_dagger.cpp) ----
namespace
{

int g_teacherPly = 2;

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
  if (g_teacherPly <= 1)
    return s1;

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

// Play one game with `actor` deciding placements; append teacher-labeled
// rows to out.csv. actor=0: teacher decides; actor=1: tree decides.
void collectGames(const std::string& sessionName, int games,
                  const std::string& outPath, unsigned seedBase,
                  bool teacherActor)
{
  tetris::C50Tools tools;
  std::string toolsErr;
  std::unique_ptr<tetris::Predictor> predictor;
  if (!teacherActor)
  {
    if (!tetris::findC50Tools(tools, toolsErr))
    {
      std::fprintf(stderr, "collect: %s\n", toolsErr.c_str());
      return;
    }
    predictor.reset(new tetris::Predictor(
        tools, tetris::sessionDir(sessionName), "model"));
    if (!predictor->alive())
    {
      std::fprintf(stderr, "collect-tree: no usable model\n");
      return;
    }
  }

  TieBreaker tb(seedBase);
  FILE* out = std::fopen(outPath.c_str(), "a");
  if (!out)
  {
    std::fprintf(stderr, "collect: cannot open %s\n", outPath.c_str());
    return;
  }
  long rows = 0;
  for (int g = 0; g < games; g++)
  {
    tetris::Game game(0, seedBase + static_cast<unsigned>(g));
    int spawnCount = 0;
    game.onSpawn = [&](const tetris::Game&) { spawnCount++; };
    while (!game.isGameOver())
    {
      tetris::FeatureRow row;
      tetris::extractSpawnFeatures(game, row);

      // Teacher label (always computed, both modes).
      const Placement tp = chooseBestTeacher(game, game.lines(), tb);
      const int rot = rotationAfterPresses(game, tp.presses);
      row.orient = tetris::orientClass(game.currentPiece(), rot);
      row.hcol = tetris::leftEdgeColumn(game.currentPiece(), tp.col, rot);
      row.level = game.level();
      row.lines = 0;

      int goalOrient = row.orient;
      int goalHcol = row.hcol;
      if (!teacherActor && predictor)
      {
        const std::string cls = predictor->classify(row);
        if (cls.size() == 2)
        {
          int a = cls[0] - '0';
          int b = cls[1] - '0';
          if (a >= 0 && a < tetris::numOrientClasses(game.currentPiece()))
            goalOrient = a;
          if (b >= 0 && b < tetris::kBoardWidth)
            goalHcol = b;
        }
      }
      // Apply the actor's choice.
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
      std::fprintf(out, "%s\n", tetris::rowToCsv(row).c_str());
      rows++;
    }
  }
  std::fclose(out);
  std::fprintf(stderr, "collect: wrote %ld rows to %s\n", rows,
               outPath.c_str());
}

std::vector<tetris::FeatureRow> readCsv(const std::string& path)
{
  std::vector<tetris::FeatureRow> rows;
  FILE* f = std::fopen(path.c_str(), "r");
  if (!f)
    return rows;
  char line[512];
  while (std::fgets(line, sizeof line, f))
  {
    tetris::FeatureRow row{};
    // parse 18 comma-separated ints
    std::vector<int> v;
    char* p = line;
    while (*p)
    {
      if (*p == ',' || *p == '\n' || *p == '\r')
      {
        v.push_back(*p == ',' ? 0 : 0);
        // handled below; simpler: manual parse
        break;
      }
      p++;
    }
    v.clear();
    const char* s = line;
    while (*s)
    {
      if (*s == ',' || *s == '\n' || *s == '\r')
      {
        s++;
        continue;
      }
      int val = 0;
      bool neg = false;
      if (*s == '-')
      {
        neg = true;
        s++;
      }
      while (*s >= '0' && *s <= '9')
      {
        val = val * 10 + (*s - '0');
        s++;
      }
      if (neg)
        val = -val;
      v.push_back(val);
    }
    if (v.size() < 18)
      continue;
    row.piece = v[0];
    row.next = v[1];
    for (int i = 0; i < 10; i++)
      row.heights[i] = v[2 + i];
    row.holes = v[12];
    row.bump = v[13];
    row.level = v[14];
    row.orient = v[15];
    row.hcol = v[16];
    row.lines = v[17];
    rows.push_back(row);
  }
  std::fclose(f);
  return rows;
}

}  // namespace

int main(int argc, char** argv)
{
  if (const char* plyEnv = std::getenv("AITETRIS_TEACHER_PLY"))
    g_teacherPly = std::atoi(plyEnv);
  const std::string mode = argc > 1 ? argv[1] : "";
  if (mode == "collect-teacher")
  {
    const std::string session = argc > 2 ? argv[2] : "golden";
    const int games = argc > 3 ? std::atoi(argv[3]) : 20;
    const std::string out = argc > 4 ? argv[4] : "/tmp/teacher_traj.csv";
    const unsigned seed = argc > 5
                             ? static_cast<unsigned>(
                                   std::strtoul(argv[5], nullptr, 10))
                             : 777001u;
    collectGames(session, games, out, seed, true);
    return 0;
  }
  if (mode == "collect-tree")
  {
    const std::string session = argc > 2 ? argv[2] : "golden";
    const int games = argc > 3 ? std::atoi(argv[3]) : 20;
    const std::string out = argc > 4 ? argv[4] : "/tmp/tree_traj.csv";
    const unsigned seed = argc > 5
                             ? static_cast<unsigned>(
                                   std::strtoul(argv[5], nullptr, 10))
                             : 777002u;
    collectGames(session, games, out, seed, false);
    return 0;
  }
  if (mode == "splithalf")
  {
    const std::string in = argc > 2 ? argv[2] : "/tmp/teacher_traj.csv";
    std::vector<tetris::FeatureRow> rows = readCsv(in);
    if (rows.size() < 100)
    {
      std::fprintf(stderr, "splithalf: only %zu rows\n", rows.size());
      return 2;
    }
    std::mt19937 rng(12345);
    std::shuffle(rows.begin(), rows.end(), rng);
    const size_t half = rows.size() / 2;
    std::vector<tetris::FeatureRow> A(rows.begin(), rows.begin() + half);
    std::vector<tetris::FeatureRow> B(rows.begin() + half, rows.end());

    // Train on A into a temp session dir.
    tetris::ensureSession("learn_exp");
    const std::string dir = tetris::sessionDir("learn_exp");
    tetris::C50Tools tools;
    std::string toolsErr;
    if (!tetris::findC50Tools(tools, toolsErr))
    {
      std::fprintf(stderr, "splithalf: %s\n", toolsErr.c_str());
      return 2;
    }
    const tetris::TrainResult tr =
        tetris::trainC50(tools, A, dir, "model");
    if (!tr.ok)
    {
      std::fprintf(stderr, "splithalf: training failed: %s\n", tr.err.c_str());
      return 2;
    }
    std::fprintf(stderr,
                 "splithalf: trained on %zu rows (log %s)\n", A.size(),
                 tr.logPath.c_str());
    tetris::Predictor predictor(tools, dir, "model");
    long ok = 0;
    for (const auto& r : B)
      if (predictor.classify(r) == tetris::ohClass(r))
        ok++;
    long okA = 0;
    for (const auto& r : A)
      if (predictor.classify(r) == tetris::ohClass(r))
        okA++;
    std::printf("splithalf: train=%zu test=%zu heldout=%.2f%% insample=%.2f%%\n",
                A.size(), B.size(),
                100.0 * static_cast<double>(ok) / B.size(),
                100.0 * static_cast<double>(okA) / A.size());
    return 0;
  }
  std::fprintf(stderr,
               "usage: learnability collect-teacher|collect-tree|splithalf\n");
  return 2;
}
