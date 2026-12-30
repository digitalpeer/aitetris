// test_session.cpp — session management + recording round-trip (Catch2).
//
// AITETRIS_SESSIONS is re-pointed per TEST_CASE so the on-disk layout is
// hermetic (sessionsRoot() reads the env var on every call).
#include "feature_rows.h"
#include "game.h"
#include "session.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <cstddef>
#include <ctime>
#include <fstream>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>

namespace
{

std::string freshRoot(const std::string& tag)
{
  std::string path = "/tmp/aitetris-test-session-" + tag;
  std::string cmd = "rm -rf '" + path + "'";
  if (system(cmd.c_str()) != 0)
  {
    // Tolerate a stale dir; assertions below still catch breakage.
  }

  return path;
}

}  // namespace

TEST_CASE("session name validation")
{
  REQUIRE(tetris::isValidSessionName("abc"));
  REQUIRE(tetris::isValidSessionName("a-b_C9"));
  REQUIRE_FALSE(tetris::isValidSessionName(""));
  REQUIRE_FALSE(tetris::isValidSessionName("a b"));
  REQUIRE_FALSE(tetris::isValidSessionName("../evil"));
  REQUIRE_FALSE(tetris::isValidSessionName("a/b"));
  REQUIRE_FALSE(tetris::isValidSessionName(std::string(65, 'a')));
}

TEST_CASE("rows append and load back")
{
  setenv("AITETRIS_SESSIONS", freshRoot("rows").c_str(), 1);

  tetris::ensureSession("s1");
  std::vector<tetris::FeatureRow> expected;
  for (int i = 0; i < 10; i++)
  {
    tetris::FeatureRow row{};
    row.piece = i % 7;
    row.next = (i + 1) % 7;
    row.holes = i % 3;
    row.bump = i;
    row.level = i % (tetris::kMaxLevel + 1);
    row.orient = i % 4;
    row.hcol = i % tetris::kBoardWidth;
    row.lines = i % 5;
    tetris::appendTrainingRow("s1", row);
    expected.push_back(row);
  }

  auto rows = tetris::loadTrainingRows("s1");
  REQUIRE(rows.size() == expected.size());
  for (size_t i = 0; i < rows.size(); i++)
  {
    REQUIRE(rows[i].piece == expected[i].piece);
    REQUIRE(rows[i].next == expected[i].next);
    REQUIRE(rows[i].holes == expected[i].holes);
    REQUIRE(rows[i].bump == expected[i].bump);
    REQUIRE(rows[i].level == expected[i].level);
    REQUIRE(rows[i].orient == expected[i].orient);
    REQUIRE(rows[i].hcol == expected[i].hcol);
    REQUIRE(rows[i].lines == expected[i].lines);
  }
}

TEST_CASE("legacy over-wide hcol labels clamp on load")
{
  setenv("AITETRIS_SESSIONS", freshRoot("clamp").c_str(), 1);

  // Legacy label bug: horizontal alignment was prompted 0-14 on a 10-wide
  // board. csvToRow must clamp to 0..9 (docs/training-schema.md §1).
  tetris::ensureSession("legacy");
  {
    tetris::FeatureRow row{};
    row.hcol = 14;  // written verbatim by rowToCsv
    tetris::appendTrainingRow("legacy", row);
  }

  auto rows = tetris::loadTrainingRows("legacy");
  REQUIRE(rows.size() == 1);
  REQUIRE(rows[0].hcol == tetris::kBoardWidth - 1);
}

TEST_CASE("active session, list, delete")
{
  setenv("AITETRIS_SESSIONS", freshRoot("mgmt").c_str(), 1);

  REQUIRE(tetris::activeSessionName().empty());

  tetris::ensureSession("alpha");
  tetris::setActiveSession("alpha");
  REQUIRE(tetris::activeSessionName() == "alpha");

  tetris::ensureSession("beta");
  tetris::setActiveSession("beta");
  REQUIRE(tetris::activeSessionName() == "beta");
  REQUIRE(tetris::sessionExists("alpha"));
  REQUIRE(tetris::sessionExists("beta"));
  REQUIRE_FALSE(tetris::sessionExists("gamma"));

  auto infos = tetris::listSessions();
  REQUIRE(infos.size() == 2);
  bool sawActive = false;
  for (const auto& info : infos)
  {
    if (info.name == "beta")
    {
      REQUIRE(info.active);
      sawActive = true;
    }
    else if (info.name == "alpha")
    {
      REQUIRE_FALSE(info.active);
    }
  }

  REQUIRE(sawActive);

  // Delete refuses the active set without --force.
  std::string err;
  REQUIRE_FALSE(tetris::deleteSession("beta", false, err));
  REQUIRE(tetris::deleteSession("beta", true, err));
  REQUIRE_FALSE(tetris::sessionExists("beta"));
}

TEST_CASE("autoplay top score per session")
{
  setenv("AITETRIS_SESSIONS", freshRoot("topscore").c_str(), 1);
  const std::string root = tetris::sessionsRoot();

  tetris::ensureSession("alpha");
  tetris::ensureSession("beta");

  // No autoplay yet: -1 sentinel everywhere.
  {
    const auto tops = tetris::topScores("alpha");
    REQUIRE(tops.search == -1);
    REQUIRE(tops.tree == -1);
    REQUIRE(tops.net == -1);
    auto infos = tetris::listSessions();
    REQUIRE(infos.size() == 2);
    for (const auto& info : infos)
    {
      REQUIRE(info.topScores.search == -1);
      REQUIRE(info.topScores.tree == -1);
      REQUIRE(info.topScores.net == -1);
    }
  }

  // noteTopScore keeps the historical maximum per policy; policies are
  // independent axes.
  tetris::noteTopScore("alpha", "tree", 100);
  REQUIRE(tetris::topScores("alpha").tree == 100);
  tetris::noteTopScore("alpha", "tree", 50);  // lower score: no regression
  REQUIRE(tetris::topScores("alpha").tree == 100);
  tetris::noteTopScore("alpha", "tree", 250);
  REQUIRE(tetris::topScores("alpha").tree == 250);
  tetris::noteTopScore("alpha", "net", 180);
  REQUIRE(tetris::topScores("alpha").net == 180);
  REQUIRE(tetris::topScores("alpha").tree == 250);
  REQUIRE(tetris::topScores("alpha").search == -1);

  // Unknown policies and invalid names are ignored, not crashed on.
  tetris::noteTopScore("alpha", "evaltree", 999);
  REQUIRE(tetris::topScores("alpha").tree == 250);
  REQUIRE(tetris::topScores("alpha").net == 180);
  tetris::noteTopScore("", "tree", 999);
  tetris::noteTopScore("../evil", "tree", 999);
  REQUIRE(tetris::topScores("").tree == -1);

  // listSessions surfaces the per-policy tops.
  auto infos = tetris::listSessions();
  REQUIRE(infos.size() == 2);
  for (const auto& info : infos)
  {
    if (info.name == "alpha")
    {
      REQUIRE(info.topScores.tree == 250);
      REQUIRE(info.topScores.net == 180);
      REQUIRE(info.topScores.search == -1);
    }
    else if (info.name == "beta")
    {
      REQUIRE(info.topScores.tree == -1);
      REQUIRE(info.topScores.net == -1);
      REQUIRE(info.topScores.search == -1);
    }
  }

  // Legacy migration: a single-integer top-score file with no model
  // files behind it is unattributable and dropped on the first write.
  {
    std::ofstream legacy(root + "/beta/top-score");
    legacy << "777\n";
    legacy.close();
    REQUIRE(tetris::topScores("beta").tree == -1);
    REQUIRE(tetris::topScores("beta").net == -1);
    tetris::noteTopScore("beta", "net", 42);
    REQUIRE(tetris::topScores("beta").net == 42);
    REQUIRE(tetris::topScores("beta").tree == -1);
    struct stat st;
    REQUIRE(stat((root + "/beta/top-score").c_str(), &st) != 0);
  }

  // Legacy migration: with model.tree present the legacy value
  // attributes to the tree policy (tree autoplay was the default).
  {
    std::ofstream model(root + "/beta/model.tree");
    model << "x\n";
    model.close();
    std::ofstream legacy(root + "/beta/top-score");
    legacy << "999\n";
    legacy.close();
    REQUIRE(tetris::topScores("beta").tree == 999);  // read-path merge
    tetris::noteTopScore("beta", "search", 7);
    REQUIRE(tetris::topScores("beta").tree == 999);  // migrated + kept
    REQUIRE(tetris::topScores("beta").search == 7);
    struct stat st;
    REQUIRE(stat((root + "/beta/top-score").c_str(), &st) != 0);
  }

  // listSessions surfaces lines/piece (sum(lines)/rows), the quality axis.
  {
    tetris::FeatureRow r;
    r.lines = 0;
    tetris::appendTrainingRow("alpha", r);
    r.lines = 4;
    tetris::appendTrainingRow("alpha", r);
    r.lines = 2;
    tetris::appendTrainingRow("alpha", r);
    auto infos2 = tetris::listSessions();
    REQUIRE(infos2.size() == 2);
    for (const auto& info : infos2)
    {
      if (info.name == "alpha")
        REQUIRE(info.linesPerPiece == Catch::Approx(2.0));
      else if (info.name == "beta")
        REQUIRE(info.linesPerPiece == 0.0);
    }
  }
}

TEST_CASE("recorder appends one row per locked piece")
{
  setenv("AITETRIS_SESSIONS", freshRoot("rec").c_str(), 1);

  tetris::Game game(0);
  game.setSeed(42);
  tetris::SessionRecorder rec("rec-test");
  rec.attach(game);

  // Each soft-drop burst locks exactly one piece. Count locks via the
  // recorder: the Game constructor spawns piece #1 before setSeed(42),
  // so counting piece-identity changes would be nondeterministic.
  const std::size_t want = 5;
  int guard = 0;
  while (rec.rowsWritten() < want && !game.isGameOver() && guard++ < 10000)
  {
    while (game.softDrop())
    {
    }

    while (game.flashing())
      game.tick();
  }

  REQUIRE(rec.rowsWritten() == want);

  auto rows = tetris::loadTrainingRows("rec-test");
  REQUIRE(rows.size() == want);
  for (const auto& row : rows)
  {
    REQUIRE(row.piece >= 0);
    REQUIRE(row.piece < tetris::kPieceCount);
    REQUIRE(row.next >= 0);
    REQUIRE(row.next < tetris::kPieceCount);
    REQUIRE(row.orient >= 0);
    REQUIRE(row.orient <= 3);
    REQUIRE(row.hcol >= 0);
    REQUIRE(row.hcol < tetris::kBoardWidth);
    REQUIRE(row.lines >= 0);
    REQUIRE(row.lines <= 4);
  }
}

TEST_CASE("truncateLastTrainingRow removes the newest row")
{
  setenv("AITETRIS_SESSIONS", freshRoot("truncate").c_str(), 1);

  // Empty session: nothing to remove.
  REQUIRE_FALSE(tetris::truncateLastTrainingRow("trunc"));

  for (int i = 0; i < 3; i++)
  {
    tetris::FeatureRow row;
    row.piece = i;
    row.next = i + 1;
    row.hcol = i;
    tetris::appendTrainingRow("trunc", row);
  }

  REQUIRE(tetris::loadTrainingRows("trunc").size() == 3);

  REQUIRE(tetris::truncateLastTrainingRow("trunc"));
  auto rows = tetris::loadTrainingRows("trunc");
  REQUIRE(rows.size() == 2);
  REQUIRE(rows.back().piece == 1);  // the piece==2 row is gone

  REQUIRE(tetris::truncateLastTrainingRow("trunc"));
  REQUIRE(tetris::loadTrainingRows("trunc").size() == 1);
  REQUIRE(tetris::truncateLastTrainingRow("trunc"));
  REQUIRE(tetris::loadTrainingRows("trunc").empty());
  REQUIRE_FALSE(tetris::truncateLastTrainingRow("trunc"));
}

TEST_CASE("modelFresh gates on csv and opts mtimes", "[session]")
{
  setenv("AITETRIS_SESSIONS", freshRoot("fresh").c_str(), 1);
  tetris::ensureSession("s1");

  const std::string dir = tetris::sessionDir("s1");
  const std::string csv = tetris::trainingCsvPath("s1");
  const std::string net = dir + "/model.net";
  const std::string tree = dir + "/model.tree";
  const std::string opts = dir + "/model.opts";

  auto setMtime = [](const std::string& path, time_t t)
  {
    struct timespec times[2];
    times[0].tv_sec = t;
    times[0].tv_nsec = 0;
    times[1].tv_sec = t;
    times[1].tv_nsec = 0;
    REQUIRE(utimensat(AT_FDCWD, path.c_str(), times, 0) == 0);
  };
  auto write = [](const std::string& path)
  {
    std::ofstream f(path);
    REQUIRE(f.good());
    f << "x\n";
  };

  write(csv);
  write(net);
  write(tree);

  setMtime(csv, 1000);
  setMtime(net, 2000);
  setMtime(tree, 2000);
  REQUIRE(tetris::modelFresh("s1", "model.net"));
  REQUIRE(tetris::modelFresh("s1", "model.tree"));

  // New rows recorded since training -> stale for both backends.
  setMtime(csv, 3000);
  REQUIRE_FALSE(tetris::modelFresh("s1", "model.net"));
  REQUIRE_FALSE(tetris::modelFresh("s1", "model.tree"));

  // csv old again; editing model.opts invalidates only the net.
  setMtime(csv, 1000);
  write(opts);
  setMtime(opts, 4000);
  REQUIRE_FALSE(tetris::modelFresh("s1", "model.net"));
  REQUIRE(tetris::modelFresh("s1", "model.tree"));

  // Retrained net (newer than opts) is fresh again.
  setMtime(net, 5000);
  REQUIRE(tetris::modelFresh("s1", "model.net"));
}
