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
//       Shuffle rows, split 50/50, train C4.5 on half A (via trainC45),
//       evaluate the trained predictor on half B; report agreement.
#include "c45.h"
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





// Play one game with `actor` deciding placements; append teacher-labeled
// rows to out.csv. actor=0: teacher decides; actor=1: tree decides.
void collectGames(const std::string& sessionName, int games,
                  const std::string& outPath, unsigned seedBase,
                  bool teacherActor)
{
  tetris::C45Tools tools;
  std::string toolsErr;
  std::unique_ptr<tetris::Predictor> predictor;
  if (!teacherActor)
  {
    if (!tetris::findC45Tools(tools, toolsErr))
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

// regret <session> <games> [seed] — external-review headline metric:
// play with the session's tree actor and, per spawn, compare the teacher
// value of the tree's placement against the teacher's best placement.
// Reports agreement (exact placement match) and regret (value gap), so a
// tree that matches the teacher on value but not on placement is not
// mistaken for a worse one.
void regretGames(const std::string& sessionName, int games,
                 unsigned seedBase)
{
  tetris::C45Tools tools;
  std::string toolsErr;
  if (!tetris::findC45Tools(tools, toolsErr))
  {
    std::fprintf(stderr, "regret: %s\n", toolsErr.c_str());
    return;
  }

  tetris::Predictor predictor(tools, tetris::sessionDir(sessionName),
                              "model");
  if (!predictor.alive())
  {
    std::fprintf(stderr, "regret: no usable model for %s\n",
                 sessionName.c_str());
    return;
  }

  TieBreaker tb(seedBase);
  long spawns = 0, agree = 0, invalid = 0;
  double regretSum = 0, teacherSum = 0;
  std::vector<double> regrets;

  for (int g = 0; g < games; g++)
  {
    tetris::Game game(0, seedBase + static_cast<unsigned>(g));
    int spawnCount = 0;
    game.onSpawn = [&](const tetris::Game&) { spawnCount++; };
    while (!game.isGameOver())
    {
      const int lines = game.lines();
      const Placement tp = chooseBestTeacher(game, lines, tb);
      const double tv = placementValue(game, tp, lines);

      // The tree's choice, derived from its predicted (orient, hcol)
      // exactly like collect-tree does; invalid predictions fall back to
      // the teacher label (as in play).
      tetris::FeatureRow row;
      tetris::extractSpawnFeatures(game, row);
      const int tRot = rotationAfterPresses(game, tp.presses);
      int goalOrient = tetris::orientClass(game.currentPiece(), tRot);
      int goalHcol = tetris::leftEdgeColumn(game.currentPiece(), tp.col,
                                            tRot);
      const std::string cls = predictor.classify(row);
      if (cls.size() == 2)
      {
        const int a = cls[0] - '0';
        const int b = cls[1] - '0';
        if (a >= 0 && a < tetris::numOrientClasses(game.currentPiece()))
          goalOrient = a;
        else
          invalid++;
        if (b >= 0 && b < tetris::kBoardWidth)
          goalHcol = b;
        else
          invalid++;
      }
      else
      {
        invalid++;
      }

      // Apply the tree's choice to the live game (same mechanics as
      // collect-tree); score the pre-move board for the regret metric.
      tetris::Game pre = game;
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
      const int tcol = game.currentCol();
      const double sv = placementValue(pre, Placement{presses, tcol}, lines);
      const int before = spawnCount;
      dropOne(game, spawnCount);
      if (spawnCount == before && !game.isGameOver())
      {
        int guard = 0;
        while (!game.isGameOver() && spawnCount == before && guard++ < 64)
        {
          if (game.flashing())
          {
            game.tick();
            continue;
          }

          game.softDrop();
        }
      }

      spawns++;
      if ((spawns % 500) == 0)
      {
        std::fprintf(stderr, "regret: %ld spawns, game %d\n", spawns, g);
      }
      regretSum += tv - sv;
      teacherSum += tv;
      regrets.push_back(tv - sv);
      if (presses == tp.presses && tcol == tp.col)
        agree++;
    }
  }

  std::sort(regrets.begin(), regrets.end());
  const auto pct = [&regrets](double q) {
    if (regrets.empty())
      return 0.0;
    return regrets[static_cast<size_t>(q * (regrets.size() - 1))];
  };
  std::fprintf(stdout,
               "regret: session=%s games=%d spawns=%ld agree=%ld (%.1f%%) "
               "invalid=%ld meanRegret=%.4f p50=%.4f p90=%.4f maxRegret=%.4f "
               "meanTeacherValue=%.4f\n",
               sessionName.c_str(), games, spawns, agree,
               spawns ? 100.0 * static_cast<double>(agree) / spawns : 0.0,
               invalid, spawns ? regretSum / spawns : 0.0, pct(0.5), pct(0.9),
               regrets.empty() ? 0.0 : regrets.back(),
               spawns ? teacherSum / spawns : 0.0);
}

int main(int argc, char** argv)
{
  if (const char* plyEnv = std::getenv("AITETRIS_TEACHER_PLY"))
    g_teacherPly = std::atoi(plyEnv);
  const std::string mode = argc > 1 ? argv[1] : "";
  if (mode == "regret")
  {
    const std::string session = argc > 2 ? argv[2] : "golden";
    const int games = argc > 3 ? std::atoi(argv[3]) : 20;
    const unsigned seed = argc > 4
                             ? static_cast<unsigned>(
                                   std::strtoul(argv[4], nullptr, 10))
                             : 777003u;
    regretGames(session, games, seed);
    return 0;
  }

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
    tetris::C45Tools tools;
    std::string toolsErr;
    if (!tetris::findC45Tools(tools, toolsErr))
    {
      std::fprintf(stderr, "splithalf: %s\n", toolsErr.c_str());
      return 2;
    }

    const tetris::TrainResult tr =
        tetris::trainC45(tools, A, dir, "model");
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
