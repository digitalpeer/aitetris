#define CATCH_CONFIG_MAIN
#include "catch.hpp"

#include "score_history.h"

#include <filesystem>
#include <fstream>

TEST_CASE("ScoreHistory loads empty when file doesn't exist", "[score_history]")
{
  auto hist = tetris::ScoreHistory::load("/nonexistent/path/scores.json");
  REQUIRE(hist.entries().empty());
}

TEST_CASE("ScoreHistory appends and saves entries", "[score_history]")
{
  const std::string path = "/tmp/test_scores_" + std::to_string(std::rand()) + ".json";

  tetris::ScoreHistory hist;
  tetris::ScoreEntry e1{100, 1, "2026-12-25T12:00:00Z", "human", ""};
  tetris::ScoreEntry e2{200, 2, "2026-12-25T12:01:00Z", "human", ""};
  hist.append(e1);
  hist.append(e2);
  hist.save(path);

  auto loaded = tetris::ScoreHistory::load(path);
  REQUIRE(loaded.entries().size() == 2);
  REQUIRE(loaded.entries()[0].score == 100);
  REQUIRE(loaded.entries()[1].score == 200);

  std::filesystem::remove(path);
}

TEST_CASE("ScoreHistory top() returns highest scores", "[score_history]")
{
  tetris::ScoreHistory hist;
  for (int i = 1; i <= 10; ++i)
  {
    tetris::ScoreEntry e{i * 100, i, "", "human", ""};
    hist.append(e);
  }

  auto top3 = hist.top(3);
  REQUIRE(top3.size() == 3);
  REQUIRE(top3[0].score == 1000);
  REQUIRE(top3[1].score == 900);
  REQUIRE(top3[2].score == 800);
}