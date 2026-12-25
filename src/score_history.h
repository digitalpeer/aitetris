// Score history: persistent top-scores list for human vs. AI comparison.
#pragma once

#include <string>
#include <vector>

namespace tetris
{

struct ScoreEntry
{
  int score;
  int level;
  std::string timestamp;  // ISO 8601 UTC
  std::string player_type;  // "human" or "autoplay"
  std::string dataset;      // training dataset name (or empty)
};

class ScoreHistory
{
public:
  // Load from file (returns empty list if file doesn't exist or is corrupt).
  static ScoreHistory load(const std::string& path);

  // Append a new score entry and save to disk. Stamps the timestamp
  // when the entry leaves it empty.
  void append(ScoreEntry entry);

  // Save to disk (creates parent directories if needed).
  void save(const std::string& path) const;

  // Get all entries, sorted by score descending.
  const std::vector<ScoreEntry>& entries() const { return entries_; }

  // Get top N entries.
  std::vector<ScoreEntry> top(int n) const;

private:
  std::vector<ScoreEntry> entries_;
};

}  // namespace tetris