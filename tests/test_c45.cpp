// test_c45.cpp — R8 training wrapper + predictor (Catch2).
//
// Tests that need the trainer binary SKIP when it is not found
// (findC45Tools searches <exe>/c45/bin, contrib/c4.5r8/R8/Src,
// ~/.aitetris/c45/bin, $PATH). The C5.0 demo trainer and its env-var
// selection were removed 2026-12-26; see docs/TODO.md history.
#include "c45.h"
#include "feature_rows.h"
#include "game.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

// The vendored Catch2 v2 shim (laptop, no cmake) lacks SKIP(); emulate
// it. Catch2 v3 (CMake/FetchContent on dp9x) defines SKIP itself, so
// the guard keeps that definition.
#ifndef SKIP
#define SKIP(msg)             \
  do                          \
  {                            \
    INFO(msg);                  \
    return;                     \
  } while (false)
#endif

namespace
{

tetris::FeatureRow makeRow(int piece, int orient, int hcol)
{
  tetris::FeatureRow row{};
  row.piece = piece;
  row.next = piece;
  row.orient = orient;
  row.hcol = hcol;
  return row;
}

std::string freshDir(const std::string& path)
{
  std::string cmd = "rm -rf '" + path + "'";
  if (system(cmd.c_str()) != 0)
  {
    // Tolerate; assertions below catch breakage.
  }

  return path;
}

int countLines(const std::string& path)
{
  std::ifstream in(path);
  int lines = 0;
  std::string line;
  while (std::getline(in, line))
    if (!line.empty()) lines++;
  return lines;
}

}  // namespace

TEST_CASE("majorityClass")
{
  std::vector<tetris::FeatureRow> rows = {
      makeRow(0, 0, 0), makeRow(0, 0, 0), makeRow(1, 1, 5)};
  REQUIRE(tetris::majorityClass(rows) == "00");
  REQUIRE(tetris::majorityClass({}).empty());
}


TEST_CASE("trainC45 R8 trainer uses every row (no cap)")
{
  tetris::C45Tools tools;
  std::string err;
  if (!tetris::findC45Tools(tools, err))
    SKIP("no trainer found: " + err);
  if (tools.c45trainer.empty())
    SKIP("c4.5 R8 trainer not found");

  std::string dir = freshDir("/tmp/aitetris-test-c45-r8");
  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 500; i++)
  {
    tetris::FeatureRow row = makeRow(i % 7, i % 4, i % 10);
    // Vary the per-column heights so ordinal columns exist and get the
    // "continuous" declaration on the R8 path.
    for (int c = 0; c < 10; c++) row.heights[c] = (i + c) % 5;
    rows.push_back(row);
  }

  auto res = tetris::trainC45(tools, rows, dir, "model");
  REQUIRE(res.ok);
  REQUIRE(res.trainer == "c4.5r8");
  REQUIRE(res.rowsIn == 500);
  // Uncapped: every row becomes a training case (vs 400 on the demo
  // path — the whole point of the R8 trainer).
  REQUIRE(res.casesUsed == 500);
  REQUIRE(countLines(dir + "/model.data") == 500);

  // .names: R8's getnames.c has no [ordered] marker (it would fold it
  // into the first value token), so ordinal columns are declared
  // "continuous" (same range-split behaviour).
  {
    std::ifstream in(dir + "/model.names");
    REQUIRE(in.good());
    int continuous = 0;
    std::string line;
    while (std::getline(in, line))
    {
      REQUIRE(line.find("[ordered]") == std::string::npos);
      if (line.find(": continuous") != std::string::npos) continuous++;
    }

    REQUIRE(continuous >= 1);
  }

  // Tree is the R8 binary format (first byte '\n'); Predictor
  // auto-detects the format and classifies via the native C45Model.
  {
    std::ifstream in(dir + "/model.tree", std::ios::binary);
    REQUIRE(in.good());
    REQUIRE(in.get() == '\n');
  }

  tetris::Predictor pred(tools, dir, "model");
  REQUIRE(pred.alive());
  std::string cls = pred.classify(makeRow(0, 0, 0));
  REQUIRE(cls.size() == 2);
}


TEST_CASE("Predictor round-trips classes (default backend: in-process)")
{
  tetris::C45Tools tools;
  std::string err;
  if (!tetris::findC45Tools(tools, err))
    SKIP("no trainer found: " + err);

  std::string dir = freshDir("/tmp/aitetris-test-c45-predict");
  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 200; i++)
    rows.push_back(makeRow(i % 7, i % 4, i % 10));

  auto res = tetris::trainC45(tools, rows, dir, "model");
  REQUIRE(res.ok);

  tetris::Predictor pred(tools, dir, "model");
  REQUIRE(pred.alive());
  for (int i = 0; i < 50; i++)
  {
    tetris::FeatureRow row = makeRow(i % 7, 0, 0);
    std::string cls = pred.classify(row);
    REQUIRE(cls.size() == 2);
    REQUIRE(cls[0] >= '0');
    REQUIRE(cls[0] <= '9');
    REQUIRE(cls[1] >= '0');
    REQUIRE(cls[1] <= '9');
  }

  // Out-of-domain discrete values are clamped to the model's declared
  // domain instead of reaching the classifier (which would Error() and,
  // after 10 errors, exit the process).
  for (int i = 0; i < 10; i++)
  {
    tetris::FeatureRow row = makeRow(99, 99, 99);
    std::string cls = pred.classify(row);
    REQUIRE(cls.size() == 2);
    REQUIRE(pred.alive());
  }
}


TEST_CASE("h columns are declared continuous and the model still trains")
{
  tetris::C45Tools tools;
  std::string err;
  if (!tetris::findC45Tools(tools, err))
    SKIP("no trainer found: " + err);
  if (tools.c45trainer.empty())
    SKIP("c4.5 R8 trainer not found");

  std::string dir = freshDir("/tmp/aitetris-test-c45-ordered");
  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 200; i++)
  {
    tetris::FeatureRow row = makeRow(i % 7, i % 4, i % 10);
    // Vary the per-column heights so the h0..h9 columns exist and get
    // the [ordered] declaration (ordinal range splits).
    for (int c = 0; c < 10; c++) row.heights[c] = (i + c) % 5;
    rows.push_back(row);
  }

  auto res = tetris::trainC45(tools, rows, dir, "model");
  REQUIRE(res.ok);

  // The .names file declares the height columns "continuous" (R8's
  // range-split form of ordinal); piece/next stay unordered (nominal).
  {
    std::ifstream in(dir + "/model.names");
    REQUIRE(in.good());
    int continuous = 0;
    std::string line;
    while (std::getline(in, line))
    {
      REQUIRE(line.find("[ordered]") == std::string::npos);
      if (line.find(": continuous") != std::string::npos) continuous++;
    }

    REQUIRE(continuous >= 1);
  }

  // Classification still works with the continuous declaration in place.
  tetris::Predictor pred(tools, dir, "model");
  REQUIRE(pred.alive());
  REQUIRE(pred.classify(makeRow(0, 0, 0)).size() == 2);
}


TEST_CASE("Predictor with a missing model is inert")
{
  tetris::C45Tools tools;
  std::string err;
  if (!tetris::findC45Tools(tools, err))
    SKIP("no trainer found: " + err);

  tetris::Predictor pred(tools, "/tmp/aitetris-test-c45-nonexistent", "model");
  REQUIRE_FALSE(pred.alive());
  REQUIRE(pred.classify(tetris::FeatureRow{}).empty());
}