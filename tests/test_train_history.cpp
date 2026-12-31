// test_train_history.cpp — calibration-history record/fit round-trip.
//
// AITETRIS_TRAIN_HISTORY is re-pointed per TEST_CASE so the on-disk
// history file is hermetic (trainHistoryPath() reads the env var on
// every call, the same pattern as sessionsRoot()/AITETRIS_SESSIONS).
#include "train_history.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>

namespace
{

std::string freshPath(const std::string& tag)
{
  const std::string path = "/tmp/aitetris-th-test-" + tag + ".jsonl";
  std::remove(path.c_str());
  setenv("AITETRIS_TRAIN_HISTORY", path.c_str(), 1);
  return path;
}

tetris::TrainHistoryRec rec(const std::string& backend, long long rows,
                             long long epochs, long long ms)
{
  tetris::TrainHistoryRec r;
  r.backend = backend;
  r.rows = rows;
  r.epochs = epochs;
  r.ms = ms;
  return r;
}

}  // namespace

TEST_CASE("predictTrainMs: no history -> 0 + honest provenance")
{
  freshPath("empty");
  std::string prov;
  REQUIRE(tetris::predictTrainMs("c45", 1000, 0, prov) == 0.0);
  REQUIRE(prov == "no training history yet");
}

TEST_CASE("record appends one line; single record scales linearly")
{
  const std::string path = freshPath("single");
  tetris::recordTrainHistory(rec("c45", 1000, 0, 100));
  std::ifstream in(path);
  std::string line;
  REQUIRE(std::getline(in, line));
  REQUIRE_FALSE(std::getline(in, line));  // exactly one line

  std::string prov;
  // Linear scaling with rows (single-record fallback path).
  REQUIRE(tetris::predictTrainMs("c45", 2000, 0, prov) == Approx(200.0));
  REQUIRE(prov.find("1 prior run") != std::string::npos);
  // Same row count -> the recorded time itself.
  REQUIRE(tetris::predictTrainMs("c45", 1000, 0, prov) == Approx(100.0));
}

TEST_CASE("power-law fit recovers the exponent across row counts")
{
  freshPath("powerlaw");
  // cost ~ rows^log2(3): 1000 rows -> 100 ms, 2000 -> 300 ms.
  tetris::recordTrainHistory(rec("c45", 1000, 0, 100));
  tetris::recordTrainHistory(rec("c45", 2000, 0, 300));
  std::string prov;
  const double p = tetris::predictTrainMs("c45", 4000, 0, prov);
  const double expect = 100.0 * std::pow(4.0, std::log(3.0) / std::log(2.0));
  REQUIRE(p == Approx(expect).margin(0.02 * expect));
  REQUIRE(prov.find("2 prior runs") != std::string::npos);
  REQUIRE(prov.find("rows^") != std::string::npos);
}

TEST_CASE("net records normalise by epochs")
{
  freshPath("netepochs");
  tetris::recordTrainHistory(rec("net", 1000, 20, 200));
  std::string prov;
  // Same rows, double epochs -> double time (linear fallback path).
  REQUIRE(tetris::predictTrainMs("net", 1000, 40, prov) == Approx(400.0));
  // Double rows, same epochs -> double time.
  REQUIRE(tetris::predictTrainMs("net", 2000, 20, prov) == Approx(400.0));
}

TEST_CASE("backend isolation; malformed lines are skipped")
{
  const std::string path = freshPath("isolation");
  tetris::recordTrainHistory(rec("c45", 1000, 0, 100));
  std::string prov;
  // A c45 record says nothing about the net backend.
  REQUIRE(tetris::predictTrainMs("net", 1000, 20, prov) == 0.0);
  // Garbage lines must not break the valid record.
  {
    std::ofstream out(path, std::ios::app);
    out << "not json at all\n{\"broken\":\n";
  }

  REQUIRE(tetris::predictTrainMs("c45", 1000, 0, prov) == Approx(100.0));
}

TEST_CASE("slope clamp bounds absurd exponents")
{
  freshPath("clamp");
  // 1000 -> 10 ms, 2000 -> 1000 ms would be b = log2(100) ~ 6.6:
  // clamped to 4, intercept recomputed through the log-log centroid
  // (geometric mean of the row counts = sqrt(1000*2000)).
  tetris::recordTrainHistory(rec("c45", 1000, 0, 10));
  tetris::recordTrainHistory(rec("c45", 2000, 0, 1000));
  std::string prov;
  const double p = tetris::predictTrainMs("c45", 4000, 0, prov);
  const double geoMean = std::sqrt(1000.0 * 2000.0);
  REQUIRE(p == Approx(100.0 * std::pow(4000.0 / geoMean, 4.0)).margin(1.0));
}

TEST_CASE("record creates missing parent directory")
{
  const std::string dir = "/tmp/aitetris-th-mksub-dir";
  const std::string path = dir + "/train-history.jsonl";
  std::remove(path.c_str());
  setenv("AITETRIS_TRAIN_HISTORY", path.c_str(), 1);
  // The directory may exist from an earlier run; remove it to test mkdir.
  const int rc = std::system(("rm -rf " + dir).c_str());
  (void)rc;
  tetris::recordTrainHistory(rec("c45", 100, 0, 7));
  std::ifstream in(path);
  std::string line;
  REQUIRE(std::getline(in, line));
  REQUIRE(line.find("\"rows\":100") != std::string::npos);
  REQUIRE(line.find("\"ms\":7") != std::string::npos);
}