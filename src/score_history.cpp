// Score history: persistent top-scores list for human vs. AI comparison.
#include "score_history.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace tetris
{

static std::string iso8601_now()
{
  auto now = std::chrono::system_clock::now();
  auto t = std::chrono::system_clock::to_time_t(now);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
  return buf;
}

static std::string escape_json(const std::string& s)
{
  std::string out;
  out.reserve(s.size());
  for (char c : s)
  {
    if (c == '"' || c == '\\')
      out.push_back('\\');
    out.push_back(c);
  }

  return out;
}

ScoreHistory ScoreHistory::load(const std::string& path)
{
  ScoreHistory hist;
  std::ifstream file(path);
  if (!file.is_open())
    return hist;  // File doesn't exist or can't be opened.

  // Simple JSON parser for our specific format (no external deps).
  std::string content((std::istreambuf_iterator<char>(file)),
                      std::istreambuf_iterator<char>());
  file.close();

  // Find the "scores" array.
  size_t arr_start = content.find("\"scores\"");
  if (arr_start == std::string::npos)
    return hist;

  arr_start = content.find('[', arr_start);
  if (arr_start == std::string::npos)
    return hist;

  size_t arr_end = content.find(']', arr_start);
  if (arr_end == std::string::npos)
    return hist;

  // Parse each entry object between the brackets.
  std::string arr_content = content.substr(arr_start + 1, arr_end - arr_start - 1);
  size_t pos = 0;
  while (pos < arr_content.size())
  {
    size_t obj_start = arr_content.find('{', pos);
    if (obj_start == std::string::npos)
      break;
    size_t obj_end = arr_content.find('}', obj_start);
    if (obj_end == std::string::npos)
      break;

    std::string obj = arr_content.substr(obj_start + 1, obj_end - obj_start - 1);

    ScoreEntry entry;
    entry.timestamp = iso8601_now();  // Fallback.
    entry.player_type = "human";

    // Parse score (integer).
    size_t score_pos = obj.find("\"score\"");
    if (score_pos != std::string::npos)
    {
      score_pos = obj.find(':', score_pos);
      if (score_pos != std::string::npos)
      {
        size_t val_start = obj.find_first_not_of(" \t\n\r", score_pos + 1);
        size_t val_end = obj.find_first_of(",}", val_start);
        if (val_start != std::string::npos && val_end != std::string::npos)
        {
          entry.score = std::stoi(obj.substr(val_start, val_end - val_start));
        }
      }
    }

    // Parse level (integer).
    size_t level_pos = obj.find("\"level\"");
    if (level_pos != std::string::npos)
    {
      level_pos = obj.find(':', level_pos);
      if (level_pos != std::string::npos)
      {
        size_t val_start = obj.find_first_not_of(" \t\n\r", level_pos + 1);
        size_t val_end = obj.find_first_of(",}", val_start);
        if (val_start != std::string::npos && val_end != std::string::npos)
        {
          entry.level = std::stoi(obj.substr(val_start, val_end - val_start));
        }
      }
    }

    // Parse timestamp (string).
    size_t ts_pos = obj.find("\"timestamp\"");
    if (ts_pos != std::string::npos)
    {
      ts_pos = obj.find(':', ts_pos);
      if (ts_pos != std::string::npos)
      {
        size_t val_start = obj.find('"', ts_pos);
        size_t val_end = obj.find('"', val_start + 1);
        if (val_start != std::string::npos && val_end != std::string::npos)
        {
          entry.timestamp = obj.substr(val_start + 1, val_end - val_start - 1);
        }
      }
    }

    // Parse player_type (string).
    size_t pt_pos = obj.find("\"player_type\"");
    if (pt_pos != std::string::npos)
    {
      pt_pos = obj.find(':', pt_pos);
      if (pt_pos != std::string::npos)
      {
        size_t val_start = obj.find('"', pt_pos);
        size_t val_end = obj.find('"', val_start + 1);
        if (val_start != std::string::npos && val_end != std::string::npos)
        {
          entry.player_type = obj.substr(val_start + 1, val_end - val_start - 1);
        }
      }
    }

    // Parse dataset (string, may be null).
    size_t ds_pos = obj.find("\"dataset\"");
    if (ds_pos != std::string::npos)
    {
      ds_pos = obj.find(':', ds_pos);
      if (ds_pos != std::string::npos)
      {
        size_t val_start = obj.find('"', ds_pos);
        size_t val_end = obj.find('"', val_start + 1);
        if (val_start != std::string::npos && val_end != std::string::npos)
        {
          entry.dataset = obj.substr(val_start + 1, val_end - val_start - 1);
        }
        else
        {
          // null or missing.
          entry.dataset = "";
        }
      }
    }

    hist.entries_.push_back(entry);
    pos = obj_end + 1;
  }

  return hist;
}

void ScoreHistory::append(ScoreEntry entry)
{
  if (entry.timestamp.empty())
    entry.timestamp = iso8601_now();
  entries_.push_back(entry);
}

void ScoreHistory::save(const std::string& path) const
{
  // Create parent directories if needed.
  std::filesystem::path p(path);
  std::filesystem::create_directories(p.parent_path());

  std::ofstream file(path);
  if (!file.is_open())
  {
    std::cerr << "Warning: cannot open " << path << " for writing\n";
    return;
  }

  file << "{\n  \"scores\": [\n";
  for (size_t i = 0; i < entries_.size(); ++i)
  {
    const auto& e = entries_[i];
    file << "    {\n";
    file << "      \"score\": " << e.score << ",\n";
    file << "      \"level\": " << e.level << ",\n";
    file << "      \"timestamp\": \"" << escape_json(e.timestamp) << "\",\n";
    file << "      \"player_type\": \"" << escape_json(e.player_type) << "\",\n";
    if (e.dataset.empty())
    {
      file << "      \"dataset\": null\n";
    }
    else
    {
      file << "      \"dataset\": \"" << escape_json(e.dataset) << "\"\n";
    }

    file << "    }";
    if (i + 1 < entries_.size())
      file << ",";
    file << "\n";
  }

  file << "  ]\n}\n";
  file.close();
}

std::vector<ScoreEntry> ScoreHistory::top(int n) const
{
  std::vector<ScoreEntry> sorted = entries_;
  std::sort(sorted.begin(), sorted.end(),
            [](const ScoreEntry& a, const ScoreEntry& b) { return a.score > b.score; });
  if (static_cast<int>(sorted.size()) > n)
    sorted.resize(n);
  return sorted;
}

}  // namespace tetris