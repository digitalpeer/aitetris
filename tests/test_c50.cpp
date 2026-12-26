// test_c50.cpp — training wrapper + predictor backends (Catch2).
//
// Tests that need the trainer binaries SKIP when they are not found
// (findC50Tools searches $AITETRIS_C50_DIR, <exe>/c50/bin,
// contrib/c4.5r8/R8/Src, ~/.aitetris/c50/bin, $PATH). trainC50
// prefers the native C4.5 R8 trainer (uncapped); tests that assert
// C5.0-demo-specific behaviour (400-case cap, [ordered] markers, pty
// backend) pin AITETRIS_C50_TRAINER=demo via the TrainerEnv guard.
#include "c50.h"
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

// Pins AITETRIS_C50_TRAINER for the duration of a test case (unset on
// destruction). Needed when a test asserts trainer-specific behaviour
// and the machine happens to have both trainers installed.
struct TrainerEnv
{
  explicit TrainerEnv(const char* value)
  {
    if (value != nullptr) setenv("AITETRIS_C50_TRAINER", value, 1);
    else unsetenv("AITETRIS_C50_TRAINER");
  }
  ~TrainerEnv()
  {
    unsetenv("AITETRIS_C50_TRAINER");
  }
};

}  // namespace

TEST_CASE("majorityClass")
{
  std::vector<tetris::FeatureRow> rows = {
      makeRow(0, 0, 0), makeRow(0, 0, 0), makeRow(1, 1, 5)};
  REQUIRE(tetris::majorityClass(rows) == "00");
  REQUIRE(tetris::majorityClass({}).empty());
}

TEST_CASE("trainC50 demo trainer caps at 400 cases and writes a See5 tree")
{
  tetris::C50Tools tools;
  std::string err;
  if (!tetris::findC50Tools(tools, err))
    SKIP("C5.0 binaries not found: " + err);
  if (tools.c50demo.empty())
    SKIP("c5.0demo trainer not found");
  // The 400-case cap is a property of the demo trainer only; pin it so
  // the assertions below stay meaningful even when the R8 trainer (which
  // has no cap) is installed.
  TrainerEnv trainer("demo");

  std::string dir = freshDir("/tmp/aitetris-test-c50-train");
  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 500; i++)
    rows.push_back(makeRow(i % 7, i % 4, i % 10));

  auto res = tetris::trainC50(tools, rows, dir, "model");
  REQUIRE(res.ok);
  REQUIRE(res.rowsIn == 500);
  REQUIRE(res.casesUsed == tetris::kC50MaxCases);

  // .data holds exactly casesUsed rows; each has the included feature
  // columns + one class column.
  REQUIRE(countLines(dir + "/model.data") == tetris::kC50MaxCases);

  // .names: comment line, class-value line, attribute lines. Constant
  // columns (holes/bump here) must be dropped, not declared.
  {
    std::ifstream in(dir + "/model.names");
    REQUIRE(in.good());
    std::string line;
    bool sawClasses = false;
    bool sawPiece = false;
    while (std::getline(in, line))
    {
      if (!line.empty() && line[0] == '|')
        continue;
      if (!sawClasses)
      {
        // First content line: bare comma-separated class values.
        REQUIRE(line.find(',') != std::string::npos);
        sawClasses = true;
        continue;
      }
      if (line.rfind("piece:", 0) == 0)
        sawPiece = true;
      REQUIRE_FALSE(line.rfind("holes:", 0) == 0);
      REQUIRE_FALSE(line.rfind("bump:", 0) == 0);
    }
    REQUIRE(sawClasses);
    REQUIRE(sawPiece);
  }

  // Tree file exists and carries the C5.0/See5 header.
  {
    std::ifstream in(dir + "/model.tree");
    REQUIRE(in.good());
    std::string header;
    std::getline(in, header);
    REQUIRE(header.find("See5/C5.0") != std::string::npos);
  }

  // rules.txt is the captured trainer output (non-empty on success).
  REQUIRE(countLines(dir + "/rules.txt") > 0);
}

TEST_CASE("trainC50 R8 trainer uses every row (no cap)")
{
  tetris::C50Tools tools;
  std::string err;
  if (!tetris::findC50Tools(tools, err))
    SKIP("no trainer found: " + err);
  if (tools.c45trainer.empty())
    SKIP("c4.5 R8 trainer not found");

  TrainerEnv trainer("r8");
  std::string dir = freshDir("/tmp/aitetris-test-c50-r8");
  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 500; i++)
  {
    tetris::FeatureRow row = makeRow(i % 7, i % 4, i % 10);
    // Vary the per-column heights so ordinal columns exist and get the
    // "continuous" declaration on the R8 path.
    for (int c = 0; c < 10; c++) row.heights[c] = (i + c) % 5;
    rows.push_back(row);
  }

  auto res = tetris::trainC50(tools, rows, dir, "model");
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
  REQUIRE(pred.usingC45());
  std::string cls = pred.classify(makeRow(0, 0, 0));
  REQUIRE(cls.size() == 2);
}

TEST_CASE("trainC50 sampling is reproducible")
{
  tetris::C50Tools tools;
  std::string err;
  if (!tetris::findC50Tools(tools, err))
    SKIP("C5.0 binaries not found: " + err);
  if (tools.c50demo.empty())
    SKIP("c5.0demo trainer not found");
  // The stratified sampler only runs on the demo path (500 rows > 400
  // cap); the R8 path uses every row, so pin demo to exercise it.
  TrainerEnv trainer("demo");

  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 500; i++)
    rows.push_back(makeRow(i % 7, i % 4, i % 10));

  auto a = tetris::trainC50(tools, rows, freshDir("/tmp/aitetris-test-c50-rep-a"),
                             "model");
  auto b = tetris::trainC50(tools, rows, freshDir("/tmp/aitetris-test-c50-rep-b"),
                             "model");
  REQUIRE(a.ok);
  REQUIRE(b.ok);

  std::vector<std::string> la, lb;
  {
    std::ifstream fa("/tmp/aitetris-test-c50-rep-a/model.data");
    std::string line;
    while (std::getline(fa, line)) la.push_back(line);
  }
  {
    std::ifstream fb("/tmp/aitetris-test-c50-rep-b/model.data");
    std::string line;
    while (std::getline(fb, line)) lb.push_back(line);
  }
  REQUIRE(la == lb);
}

TEST_CASE("Predictor round-trips classes (default backend: in-process)")
{
  tetris::C50Tools tools;
  std::string err;
  if (!tetris::findC50Tools(tools, err))
    SKIP("C5.0 binaries not found: " + err);

  std::string dir = freshDir("/tmp/aitetris-test-c50-predict");
  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 200; i++)
    rows.push_back(makeRow(i % 7, i % 4, i % 10));

  auto res = tetris::trainC50(tools, rows, dir, "model");
  REQUIRE(res.ok);

  tetris::Predictor pred(tools, dir, "model");
  REQUIRE(pred.alive());
  REQUIRE_FALSE(pred.usingPty());  // default backend is in-process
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

TEST_CASE("Predictor legacy pty backend still works on request")
{
  tetris::C50Tools tools;
  std::string err;
  if (!tetris::findC50Tools(tools, err))
    SKIP("C5.0 binaries not found: " + err);
  if (tools.predict.empty())
    SKIP("predict binary not found");

  setenv("AITETRIS_C50_BACKEND", "pty", 1);
  struct UnsetEnv
  {
    ~UnsetEnv()
    {
      unsetenv("AITETRIS_C50_BACKEND");
    }
  } backendGuard;
  // The pty-driven `predict` backend reads See5 text trees; an R8
  // binary tree would make it die. Pin the demo trainer.
  TrainerEnv trainer("demo");

  std::string dir = freshDir("/tmp/aitetris-test-c50-pty-backend");
  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 200; i++)
    rows.push_back(makeRow(i % 7, i % 4, i % 10));

  auto res = tetris::trainC50(tools, rows, dir, "model");
  REQUIRE(res.ok);

  tetris::Predictor pred(tools, dir, "model");
  REQUIRE(pred.alive());
  REQUIRE(pred.usingPty());
  std::string cls = pred.classify(makeRow(0, 0, 0));
  REQUIRE(cls.size() == 2);
  REQUIRE(cls[0] >= '0');
  REQUIRE(cls[0] <= '9');
  REQUIRE(cls[1] >= '0');
  REQUIRE(cls[1] <= '9');
}

TEST_CASE("InProcModel reload cycle is safe")
{
  tetris::C50Tools tools;
  std::string err;
  if (!tetris::findC50Tools(tools, err))
    SKIP("C5.0 binaries not found: " + err);

  std::string dir = freshDir("/tmp/aitetris-test-c50-reload");
  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 200; i++)
    rows.push_back(makeRow(i % 7, i % 4, i % 10));

  auto res = tetris::trainC50(tools, rows, dir, "model");
  REQUIRE(res.ok);

  // load -> release -> load -> load again: FreeGlobals/GetNames must
  // leave the parser state reusable (no double-free, no stale trees).
  for (int cycle = 0; cycle < 3; cycle++)
  {
    tetris::InProcModel model;
    REQUIRE(model.load(dir, "model"));
    REQUIRE(model.loaded());
    REQUIRE(model.attrCount() > 0);
    std::vector<std::string> values(model.attrCount(), "0");
    REQUIRE(model.classify(values).size() == 2);
    model.release();
    REQUIRE_FALSE(model.loaded());
    REQUIRE(model.classify(values).empty());
  }
}

TEST_CASE("InProcModel with missing files is inert")
{
  tetris::InProcModel model;
  REQUIRE_FALSE(model.load("/tmp/aitetris-test-c50-nonexistent-inproc",
                          "model"));
  REQUIRE_FALSE(model.loaded());
  REQUIRE(model.attrCount() == 0);
  REQUIRE(model.classify({"0"}).empty());
  model.release();  // idempotent on an inert model
}

TEST_CASE("h columns are declared [ordered] and the model still trains")
{
  tetris::C50Tools tools;
  std::string err;
  if (!tetris::findC50Tools(tools, err))
    SKIP("C5.0 binaries not found: " + err);
  if (tools.c50demo.empty())
    SKIP("c5.0demo trainer not found");
  // [ordered] is C5.0/See5 syntax; the R8 path declares ordinal columns
  // "continuous" instead (covered by the R8 trainer test below).
  TrainerEnv trainer("demo");

  std::string dir = freshDir("/tmp/aitetris-test-c50-ordered");
  std::vector<tetris::FeatureRow> rows;
  for (int i = 0; i < 200; i++)
  {
    tetris::FeatureRow row = makeRow(i % 7, i % 4, i % 10);
    // Vary the per-column heights so the h0..h9 columns exist and get
    // the [ordered] declaration (ordinal range splits).
    for (int c = 0; c < 10; c++) row.heights[c] = (i + c) % 5;
    rows.push_back(row);
  }

  auto res = tetris::trainC50(tools, rows, dir, "model");
  REQUIRE(res.ok);

  // The .names file declares the height columns as [ordered]; piece/next
  // stay unordered (nominal codes).
  {
    std::ifstream in(dir + "/model.names");
    REQUIRE(in.good());
    int ordered = 0;
    std::string line;
    while (std::getline(in, line))
    {
      if (line.find(": [ordered] ") != std::string::npos)
        ordered++;
      if (line.rfind("piece:", 0) == 0)
        REQUIRE(line.find("[ordered]") == std::string::npos);
      if (line.rfind("next:", 0) == 0)
        REQUIRE(line.find("[ordered]") == std::string::npos);
    }
    // Some height columns varied and must carry the declaration.
    REQUIRE(ordered >= 1);
  }

  // Classification still works with the ordered declaration in place.
  tetris::InProcModel model;
  REQUIRE(model.load(dir, "model"));
  std::vector<std::string> values(model.attrCount(), "0");
  REQUIRE(model.classify(values).size() == 2);
}

TEST_CASE("Predictor with a missing model is inert")
{
  tetris::C50Tools tools;
  std::string err;
  if (!tetris::findC50Tools(tools, err))
    SKIP("C5.0 binaries not found: " + err);

  tetris::Predictor pred(tools, "/tmp/aitetris-test-c50-nonexistent", "model");
  REQUIRE_FALSE(pred.alive());
  REQUIRE(pred.classify(tetris::FeatureRow{}).empty());
}