// bench_autoplay.cpp — evaluation harness (fixed benchmark).
//
// Runs the trained autoplay policy headlessly for N games with fixed
// seed(s) and start level, reporting lines/piece, pieces survived and
// score per game + aggregates. This is the measurement instrument for
// autoplay-quality work: every dataset/schema/labeler change is judged by
// these numbers under identical seeds, never by vibes.
//
// The policy application mirrors the interactive autoplay loop: classify at
// spawn -> decode the OH class -> rotate to the goal orientation class ->
// slide to the goal left-edge column -> soft-drop. Invalid predictions
// fall back to dropping at the spawn column (same degradation as the UI).
//
// usage: bench_autoplay [--session NAME] [--games N] [--level L]
//                      [--seed S] [--trace]
//                      [--policy search|tree|evaltree|net]
//                      [--actor tree|search|evaltree|net | --model net]
#include "c45.h"
#include "classify.h"
#include "feature_rows.h"
#include "game.h"
#include "net_model.h"
#include "placement.h"
#include "runlog.h"
#include "session.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{

struct GameResult
{
  int pieces = 0;
  int lines = 0;
  int score = 0;
};

int parseInt(const char* s, int fallback)
{
  if (s == nullptr)
    return fallback;
  char* end = nullptr;
  const long v = std::strtol(s, &end, 10);
  return (end != s && *end == '\0') ? static_cast<int>(v) : fallback;
}

}  // namespace

int main(int argc, char** argv)
{
  std::string sessionName = "golden";
  int games = 12;
  int level = 0;
  unsigned seedBase = 20261225u;
  bool trace = false;
  bool oracle = false;
  bool accuracy = false;
  bool searchActor = false;
  bool evalActor = false;
  bool netActor = false;  // --actor net (== --model net)
  // Opening-search hybrid (same env knob as the UI autoplay loop):
  // AITETRIS_OPENING_SEARCH=N plays the first N pieces of each game
  // with the exhaustive 2-ply search, then falls back to the tree.
  int openingSearchN = 0;
  if (const char* oe = std::getenv("AITETRIS_OPENING_SEARCH"))
    openingSearchN = std::atoi(oe);
  for (int i = 1; i < argc; i++)
  {
    if (std::strcmp(argv[i], "--session") == 0 && i + 1 < argc)
      sessionName = argv[++i];
    else if (std::strcmp(argv[i], "--games") == 0 && i + 1 < argc)
      games = parseInt(argv[++i], games);
    else if (std::strcmp(argv[i], "--level") == 0 && i + 1 < argc)
      level = parseInt(argv[++i], level);
    else if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
      seedBase = static_cast<unsigned>(
          std::strtoul(argv[++i], nullptr, 10));
    else if (std::strcmp(argv[i], "--trace") == 0)
      trace = true;
    else if (std::strcmp(argv[i], "--oracle") == 0)
      oracle = true;
    else if (std::strcmp(argv[i], "--accuracy") == 0)
      accuracy = true;
    else if (std::strcmp(argv[i], "--actor") == 0 && i + 1 < argc)
    {
      const std::string a = argv[++i];
      if (a == "search")
      {
        searchActor = true;
        evalActor = false;
      }
      else if (a == "evaltree")
      {
        evalActor = true;
        searchActor = false;
      }
      else if (a == "tree")
      {
        searchActor = false;
        evalActor = false;
        netActor = false;
      }
      else if (a == "net")
      {
        searchActor = false;
        evalActor = false;
        netActor = true;
      }
      else
      {
        std::fprintf(stderr,
                     "bench_autoplay: --actor must be "
                     "tree|search|evaltree|net\n");
        return 1;
      }
    }
    else if (std::strcmp(argv[i], "--policy") == 0 && i + 1 < argc)
    {
      // Unified one-flag actor selector (same idea as the main binary's
      // --policy, plus evaltree). Sets all actor flags deterministically;
      // --actor/--model remain as aliases, last flag wins.
      const std::string p = argv[++i];
      if (p == "search")
      {
        searchActor = true;
        evalActor = false;
        netActor = false;
      }
      else if (p == "tree")
      {
        searchActor = false;
        evalActor = false;
        netActor = false;
      }
      else if (p == "evaltree")
      {
        searchActor = false;
        evalActor = true;
        netActor = false;
      }
      else if (p == "net")
      {
        searchActor = false;
        evalActor = false;
        netActor = true;
      }
      else
      {
        std::fprintf(stderr,
                     "bench_autoplay: --policy must be "
                     "search|tree|evaltree|net\n");
        return 1;
      }
    }
    else if (std::strcmp(argv[i], "--model") == 0 && i + 1 < argc)
    {
      // docs/SPEC.md §11 CLI: --model net selects the net backend.
      const std::string m = argv[++i];
      if (m == "net")
        netActor = true;
      else if (m == "tree")
        netActor = false;
      else
      {
        std::fprintf(stderr, "bench_autoplay: --model must be net|tree\n");
        return 1;
      }
    }
    else
    {
      std::fprintf(stderr,
                   "usage: bench_autoplay [--session NAME] [--games N] "
                   "[--level L] [--seed S] [--trace] [--oracle] [--accuracy]\n"
                   "                      [--policy search|tree|evaltree|net]\n");
      return 2;
    }
  }

  if (games < 1)
    games = 1;
  level = tetris::clampStartLevel(level);

  tetris::runlogInit("bench_autoplay");
  tetris::runlog("args session=%s games=%d level=%d seed=%u trace=%d log=%s",
                 sessionName.c_str(), games, level, seedBase, trace ? 1 : 0,
                 tetris::runlogPath().c_str());

  if (!tetris::isValidSessionName(sessionName))
  {
    std::fprintf(stderr, "bench_autoplay: invalid session name '%s'\n",
                 sessionName.c_str());
    return 2;
  }

  const std::vector<tetris::FeatureRow> rows =
      tetris::loadTrainingRows(sessionName);
  std::printf("session '%s': %zu training rows\n", sessionName.c_str(),
              rows.size());

  if (oracle)
  {
    // Apply the labeler's own labels (orient class + left-edge column from
    // the session CSV, in row order) through the same apply path the model
    // uses (rotate-to-class, slide-to-hcol, drop). Validates the apply path
    // independently of model quality: if this scores near the labeler's own
    // lines/piece, the apply path is faithful and any gap is model quality.
    // NOTE: --seed must match the seed the session was generated with
    // (gen_search/gen_golden's seed argument) for row order to align.
    if (rows.empty())
    {
      std::fprintf(stderr, "oracle: session '%s' has no training rows\n",
                   sessionName.c_str());
      return 2;
    }

    tetris::Game game(level, seedBase);
    size_t ri = 0;
    int pieces = 0;
    int spawnCount = 0;
    // dropOne() exits when the onSpawn hook fires (piece locked -> next
    // spawn); without this the guard runs 64 soft-drops per call and locks
    // ~4 pieces at a time.
    game.onSpawn = [&](const tetris::Game&) { spawnCount++; };
    while (ri < rows.size() && !game.isGameOver())
    {
      const tetris::FeatureRow& r = rows[ri++];
      int presses = 0;
      while (presses < 4 &&
             tetris::orientClass(game.currentPiece(), game.currentRotation()) !=
                 r.orient)
      {
        game.rotateCW();
        while (game.flashing()) game.tick();
        presses++;
      }

      int guard = 0;
      while (guard++ < 20 &&
             tetris::leftEdgeColumn(game.currentPiece(), game.currentCol(),
                                    game.currentRotation()) != r.hcol)
      {
        if (tetris::leftEdgeColumn(game.currentPiece(), game.currentCol(),
                                   game.currentRotation()) < r.hcol)
          game.moveRight();
        else
          game.moveLeft();
        while (game.flashing()) game.tick();
      }

      dropOne(game, spawnCount);
      pieces++;
      if (trace && pieces <= 4)
      {
        std::fprintf(stderr,
                     "oracle dbg: piece=%d label orient=%d hcol=%d "
                     "now orient=%d leftedge=%d over=%d\n",
                     r.piece, r.orient, r.hcol,
                     tetris::orientClass(game.currentPiece(),
                                         game.currentRotation()),
                     tetris::leftEdgeColumn(game.currentPiece(),
                                            game.currentCol(),
                                            game.currentRotation()),
                     static_cast<int>(game.isGameOver()));
        for (int row = 0; row < tetris::kBoardHeight; row++)
        {
          std::fprintf(stderr, "oracle dbg:   ");
          for (int col = 0; col < tetris::kBoardWidth; col++)
            std::fprintf(stderr, "%d", game.cellAt(row, col) ? 1 : 0);
          std::fprintf(stderr, "\n");
        }
      }
    }

    std::printf("oracle: rows=%zu pieces=%d lines=%d lines/piece=%.4f "
                "gameover=%d\n",
                rows.size(), pieces, game.lines(),
                pieces ? static_cast<double>(game.lines()) / pieces : 0.0,
                static_cast<int>(game.isGameOver()));
    return 0;
  }

  tetris::runlog("loaded %zu rows", rows.size());

  // Train (or reuse) the model exactly like the UI does, then classify.
  // AITETRIS_SKIP_TRAIN=1 uses the model files as-is (e.g. a tree
  // produced by an external trainer such as C4.5 R8).
  const bool skipTrain = std::getenv("AITETRIS_SKIP_TRAIN") != nullptr;
  const bool forceTrain = std::getenv("AITETRIS_FORCE_TRAIN") != nullptr;
  tetris::C45Tools tools;
  std::string toolsErr;
  const bool haveTools = tetris::findC45Tools(tools, toolsErr);
  std::unique_ptr<tetris::RowClassifier> predictor;
  std::string modelNote = "no model (drop-at-spawn)";
  if (searchActor)
  {
    modelNote = "perfect player: 2-ply search actor (no tree)";
  }
  else if (netActor && (skipTrain ||
                        (!forceTrain &&
                         tetris::modelFresh(sessionName, "model.net"))))
  {
    modelNote = skipTrain ? "skip-train: using existing model files"
                          : "model up-to-date with training.csv "
                            "(AITETRIS_FORCE_TRAIN=1 to retrain)";
    predictor.reset(new tetris::NetPredictor(
        tetris::sessionDir(sessionName) + "/model.net"));
  }
  else if (netActor)
  {
    // In-process MLP training (no external trainer involved).
    const tetris::NetTrainResult nr =
        tetris::trainNet(rows, tetris::sessionDir(sessionName), "model",
                         tetris::netOptionsForSession(sessionName));
    if (nr.ok)
    {
      modelNote = "trained: rowsIn=" + std::to_string(nr.rowsIn) +
                  " epochs=" + std::to_string(nr.epochsDone) +
                  " bestValLoss=" + std::to_string(nr.bestValLoss) +
                  " log=" + nr.logPath;
      predictor.reset(new tetris::NetPredictor(nr.weightsPath));
    }
    else
      modelNote = "net training failed: " + nr.err;
  }
  else if (skipTrain || (!forceTrain &&
                         tetris::modelFresh(sessionName, "model.tree")))
  {
    modelNote = skipTrain ? "skip-train: using existing model files"
                          : "model up-to-date with training.csv "
                            "(AITETRIS_FORCE_TRAIN=1 to retrain)";
    predictor.reset(new tetris::Predictor(tools,
                                          tetris::sessionDir(sessionName),
                                          "model"));
  }
  else if (haveTools && !rows.empty())
  {
    const tetris::TrainResult tr =
        tetris::trainC45(tools, rows, tetris::sessionDir(sessionName),
                         "model");
    if (tr.ok)
    {
      modelNote = "trained: cases=" + std::to_string(tr.casesUsed) +
                  " rowsIn=" + std::to_string(tr.rowsIn) +
                  " log=" + tr.logPath;
      predictor.reset(new tetris::Predictor(tools,
                                            tetris::sessionDir(sessionName),
                                            "model"));
    }
    else
      modelNote = "training failed: " + tr.err;
  }
  else if (!haveTools)
    modelNote = "c5.0 tools not found: " + toolsErr;
  std::printf("model: %s\n", modelNote.c_str());
  tetris::runlog("model: %s", modelNote.c_str());

  if (accuracy)
  {
    if (searchActor || !predictor)
    {
      std::fprintf(stderr, "bench_autoplay: no model to evaluate\n");
      return 1;
    }

    // Label agreement: classify every training row, compare to the OH
    // label. Tells us whether the model learned the labeler at all,
    // independent of how it plays.
    long correct = 0;
    std::map<int, std::pair<long, long>> perClass;  // label -> {ok, total}
    for (const auto& row : rows)
    {
      const std::string pred = predictor->classify(row);
      const std::string label = tetris::ohClass(row);
      int lab = 0;
      for (char c : label) lab = lab * 10 + (c - '0');
      perClass[lab].second++;
      if (pred == label)
      {
        correct++;
        perClass[lab].first++;
      }
    }

    std::printf("label accuracy: %ld/%zu = %.2f%%\n", correct, rows.size(),
                100.0 * static_cast<double>(correct) /
                    static_cast<double>(rows.size()));
    for (const auto& kv : perClass)
      std::printf("  class %02d: %ld/%ld (%.1f%%)\n", kv.first,
                  kv.second.first, kv.second.second,
                  100.0 * static_cast<double>(kv.second.first) /
                      static_cast<double>(kv.second.second));

    // In-sample check: classify the exact rows the trainer serialized
    // (model.data) and compare with their class column. If this is high
    // while the CSV accuracy above is low, the model memorised but does
    // not generalise; if this is also ~chance, the classify path itself
    // is broken (feature order / decode).
    {
      const std::string dir = tetris::sessionDir(sessionName);
      std::ifstream namesf(dir + "/model.names");
      std::ifstream dataf(dir + "/model.data");
      if (namesf && dataf)
      {
        std::string line;
        std::getline(namesf, line);  // comment line
        std::getline(namesf, line);  // class values (labels come from .data)
        std::vector<std::string> attrs;
        while (std::getline(namesf, line))
        {
          const std::string nm = line.substr(0, line.find(':'));
          if (!nm.empty()) attrs.push_back(nm);
        }

        long ok = 0, tot = 0;
        while (std::getline(dataf, line))
        {
          if (line.empty()) continue;
          std::vector<std::string> f;
          size_t start = 0;
          while (true)
          {
            size_t c = line.find(',', start);
            if (c == std::string::npos)
            {
              f.push_back(line.substr(start));
              break;
            }

            f.push_back(line.substr(start, c - start));
            start = c + 1;
          }

          if (f.size() != attrs.size() + 1) continue;
          tetris::FeatureRow row{};
          for (size_t i = 0; i < attrs.size(); i++)
          {
            const int v = std::atoi(f[i].c_str());
            if (attrs[i] == "piece") row.piece = v;
            else if (attrs[i] == "next") row.next = v;
            else if (attrs[i] == "holes") row.holes = v;
            else if (attrs[i] == "bump") row.bump = v;
            else if (attrs[i].size() == 2 && attrs[i][0] == 'h' &&
                     attrs[i][1] >= '0' && attrs[i][1] <= '9')
              row.heights[attrs[i][1] - '0'] = v;
          }

          const std::string label = f.back();
          if (label.size() == 2)
          {
            row.orient = label[0] - '0';
            row.hcol = label[1] - '0';
          }

          tot++;
          if (predictor->classify(row) == label) ok++;
        }

        std::printf("in-sample (model.data): %ld/%ld = %.2f%%\n", ok, tot,
                    tot ? 100.0 * static_cast<double>(ok) /
                            static_cast<double>(tot)
                        : 0.0);
      }
    }

    return 0;
  }

  const std::string fallbackClass = tetris::majorityClass(rows);
  int invalidPredictions = 0;
  TieBreaker tb(12345);

  std::vector<GameResult> results;
  results.reserve(static_cast<size_t>(games));
  for (int g = 0; g < games; g++)
  {
    tetris::Game game(level, seedBase + static_cast<unsigned>(g));
    int spawnCount = 0;
    int openingCount = 0;  // hybrid: pieces played under the search opening
    int goalOrient = 0;
    int goalHcol = 0;
    const auto recSpawn = game.onSpawn;
    game.onSpawn = [&](const tetris::Game& gm) {
      spawnCount++;
      if (recSpawn)
        recSpawn(gm);
      tetris::FeatureRow row;
      tetris::extractSpawnFeatures(gm, row);
      std::string cls;
      if (evalActor)
      {
        // Evaluator-tree actor (feedback §2): enumerate every legal
        // placement, simulate the lock, score the RESULTING board with
        // the tree (board -> decile grade), and play the best grade.
        int bestGrade = -1;
        int tieCount = 0;
        Placement best{0, gm.currentCol()};
        for (const auto& st : rotationStates(gm))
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
              continue;  // a placement that tops out is never chosen
            tetris::FeatureRow erow;
            tetris::extractSpawnFeatures(sim, erow);
            erow.piece = 0;  // match the training rows' constant columns
            erow.next = 0;
            const std::string c =
                predictor ? predictor->classify(erow) : std::string();
            if (c.size() != 2 ||
                !std::isdigit(static_cast<unsigned char>(c[0])) ||
                !std::isdigit(static_cast<unsigned char>(c[1])))
              continue;
            const int grade = c[1] - '0';  // the orient digit is always 0
            if (tb.better(static_cast<double>(grade),
                          static_cast<double>(bestGrade), tieCount))
            {
              bestGrade = grade;
              best = Placement{st.first, col};
            }
          }
        }

        if (bestGrade >= 0)
        {
          const int rot = rotationAfterPresses(gm, best.presses);
          cls = std::to_string(tetris::orientClass(gm.currentPiece(), rot)) +
                std::to_string(tetris::leftEdgeColumn(gm.currentPiece(),
                                                      best.col, rot));
        }

        // else: cls stays "" -> invalid-prediction fallback below.
      }
      else if (searchActor ||
               (openingSearchN > 0 && openingCount < openingSearchN))
      {
        if (!searchActor)
          openingCount++;
        // Built-in perfect player: exhaustive 2-ply search over every
        // legal placement, expressed in orient/hcol coordinates.
        const Placement tp = chooseBestTeacher(gm, gm.lines(), tb);
        const int rot = rotationAfterPresses(gm, tp.presses);
        cls = std::to_string(tetris::orientClass(gm.currentPiece(), rot)) +
              std::to_string(tetris::leftEdgeColumn(gm.currentPiece(), tp.col,
                                                    rot));
      }
      else
        cls = predictor ? predictor->classify(row) : std::string();
      if (cls.size() != 2 || !std::isdigit(static_cast<unsigned char>(cls[0])) ||
          !std::isdigit(static_cast<unsigned char>(cls[1])))
      {
        invalidPredictions++;
        goalOrient = tetris::orientClass(gm.currentPiece(),
                                         gm.currentRotation());
        goalHcol = gm.currentCol();
      }
      else
      {
        int orient = cls[0] - '0';
        int hcol = cls[1] - '0';
        if (orient >= tetris::numOrientClasses(gm.currentPiece()))
          orient = tetris::orientClass(gm.currentPiece(),
                                       gm.currentRotation());
        if (hcol < 0 || hcol >= tetris::kBoardWidth)
          hcol = gm.currentCol();
        goalOrient = orient;
        goalHcol = hcol;
      }

      if (trace)
        std::printf("  spawn piece=%d next=%d cls=%s goalOrient=%d "
                    "goalHcol=%d\n",
                    gm.currentPiece(), gm.nextPiece(), cls.c_str(),
                    goalOrient, goalHcol);
      tetris::runlog("spawn piece=%d next=%d cls=%s goalOrient=%d goalHcol=%d",
                     gm.currentPiece(), gm.nextPiece(), cls.c_str(),
                     goalOrient, goalHcol);
    };

    game.onLock = [&spawnCount](int piece, int col, int rotation, int rowsCleared) {
      tetris::runlog("lock piece=%d col=%d rotation=%d cleared=%d", piece, col,
                     rotation, rowsCleared);
    };

    GameResult r;
    int guard = 0;
    while (!game.isGameOver() && guard++ < 100000)
    {
      // Rotate to the goal orientation class (max 4 presses; cycle closes).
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
      const int before = spawnCount;
      dropOne(game, spawnCount);
      if (spawnCount == before && !game.isGameOver())
      {
        // The piece never locked (goal unreachable / wall clamp): nudge with
        // a plain drop so the bench always makes progress.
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

      r.pieces = spawnCount;
    }

    r.lines = game.lines();
    r.score = game.score();
    results.push_back(r);
    const double lpp = r.pieces > 0
                           ? static_cast<double>(r.lines) / r.pieces
                           : 0.0;
    std::printf("game %2d: pieces=%4d lines=%4d score=%6d lines/piece=%.3f\n",
                g + 1, r.pieces, r.lines, r.score, lpp);
    tetris::runlog("game %d: pieces=%d lines=%d score=%d", g + 1, r.pieces,
                   r.lines, r.score);
  }

  // Aggregates.
  long totalPieces = 0;
  long totalLines = 0;
  long totalScore = 0;
  int minPieces = results.empty() ? 0 : results[0].pieces;
  int maxPieces = minPieces;
  for (const auto& r : results)
  {
    totalPieces += r.pieces;
    totalLines += r.lines;
    totalScore += r.score;
    minPieces = std::min(minPieces, r.pieces);
    maxPieces = std::max(maxPieces, r.pieces);
  }

  const double weightedLpp =
      totalPieces > 0 ? static_cast<double>(totalLines) / totalPieces : 0.0;
  if (openingSearchN > 0 && !searchActor && !evalActor)
    std::printf("opening-search hybrid: first %d pieces/game via 2-ply "
                "search, then tree\n",
                openingSearchN);
  std::printf(
      "---- %d games, level %d, seed %u ----\n"
      "weighted lines/piece: %.4f\n"
      "mean lines/piece:     %.4f\n"
      "mean pieces/game:     %.1f  (min %d, max %d)\n"
      "mean score:           %.1f\n"
      "invalid predictions:  %d\n",
      games, level, seedBase, weightedLpp,
      games > 0 ? static_cast<double>(totalLines) / games /
                     (static_cast<double>(totalPieces) / games)
                : 0.0,
      games > 0 ? static_cast<double>(totalPieces) / games : 0.0, minPieces,
      maxPieces, games > 0 ? static_cast<double>(totalScore) / games : 0.0,
      invalidPredictions);
  tetris::runlog(
      "summary games=%d weightedLpp=%.4f totalPieces=%ld totalLines=%ld "
      "totalScore=%ld invalid=%d",
      games, weightedLpp, totalPieces, totalLines, totalScore,
      invalidPredictions);
  return 0;
}