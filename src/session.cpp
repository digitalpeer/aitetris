// session.cpp — see session.h.
#include "session.h"

#include "feature_rows.h"
#include "game.h"
#include "runlog.h"

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <sstream>

namespace tetris
{

namespace
{

std::string join(const std::string& a, const std::string& b)
{
  if (a.empty()) return b;
  return a + "/" + b;
}

// mkdir -p for one level of nesting is enough (sessions/<name>).
bool mkdirOne(const std::string& path)
{
  if (mkdir(path.c_str(), 0755) == 0) return true;
  return errno == EEXIST;
}

bool isDir(const std::string& path)
{
  struct stat st;
  if (stat(path.c_str(), &st) != 0) return false;
  return S_ISDIR(st.st_mode);
}

bool isFile(const std::string& path)
{
  struct stat st;
  if (stat(path.c_str(), &st) != 0) return false;
  return S_ISREG(st.st_mode);
}

// Recursive remove (POSIX, no <filesystem> dependency).
bool removeTree(const std::string& path)
{
  DIR* d = opendir(path.c_str());
  if (d == nullptr)
    return errno == ENOENT;
  bool ok = true;
  struct dirent* ent;
  while ((ent = readdir(d)) != nullptr)
  {
    std::string name = ent->d_name;
    if (name == "." || name == "..") continue;
    std::string full = join(path, name);
    if (isDir(full))
    {
      if (!removeTree(full)) ok = false;
    }
    else if (unlink(full.c_str()) != 0 && errno != ENOENT)
    {
      ok = false;
    }
  }

  closedir(d);
  if (rmdir(path.c_str()) != 0 && errno != ENOENT) ok = false;
  return ok;
}

}  // namespace

std::string sessionsRoot()
{
  const char* env = getenv("AITETRIS_SESSIONS");
  if (env != nullptr && env[0] != '\0') return env;
  return "sessions";
}

bool isValidSessionName(const std::string& name)
{
  if (name.empty() || name.size() > 64) return false;
  for (char c : name)
  {
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-';
    if (!ok) return false;
  }

  return true;
}

std::string activeSessionPath()
{
  return join(sessionsRoot(), "active");
}

std::string activeSessionName()
{
  std::ifstream in(activeSessionPath());
  std::string line;
  if (!std::getline(in, line)) return "";
  // Trim whitespace/CR.
  while (!line.empty() && (line.back() == '\r' || line.back() == ' ' ||
                           line.back() == '\t'))
    line.pop_back();
  size_t start = line.find_first_not_of(" \t");
  if (start == std::string::npos) return "";
  line = line.substr(start);
  return isValidSessionName(line) ? line : std::string();
}

void setActiveSession(const std::string& name)
{
  ensureSession(name.empty() ? std::string() : name);
  std::ofstream out(activeSessionPath(), std::ios::trunc);
  if (!name.empty()) out << name << "\n";
}

std::string sessionDir(const std::string& name)
{
  return join(sessionsRoot(), name);
}

std::string trainingCsvPath(const std::string& name)
{
  return join(sessionDir(name), "training.csv");
}

std::string rulesTxtPath(const std::string& name)
{
  return join(sessionDir(name), "rules.txt");
}

std::string topScoresPath(const std::string& name)
{
  return join(sessionDir(name), "top-scores");
}

// Legacy pre-2026-12-29 format: one integer, no policy key. Merged on
// read and migrated (then removed) by the first noteTopScore write.
std::string legacyTopScorePath(const std::string& name)
{
  return join(sessionDir(name), "top-score");
}

void ensureSession(const std::string& name)
{
  if (!isValidSessionName(name)) return;
  mkdirOne(sessionsRoot());
  mkdirOne(sessionDir(name));
}

void appendTrainingRow(const std::string& name, const FeatureRow& row)
{
  ensureSession(name);
  std::FILE* f = std::fopen(trainingCsvPath(name).c_str(), "a");
  if (f == nullptr) return;
  std::fprintf(f, "%s\n", rowToCsv(row).c_str());
  std::fclose(f);  // closes + flushes: crash-safe per row
}

bool truncateLastTrainingRow(const std::string& name)
{
  const std::string path = trainingCsvPath(name);
  std::ifstream in(path);
  std::vector<std::string> lines;
  std::string line;
  while (std::getline(in, line))
    if (!line.empty())
      lines.push_back(line);
  if (lines.empty())
    return false;
  lines.pop_back();
  std::ofstream out(path, std::ios::trunc);
  if (!out)
    return false;
  for (const auto& l : lines)
    out << l << "\n";
  const bool ok = static_cast<bool>(out);
  if (ok)
    runlog("truncate: dropped last training row of '%s' (%zu rows left)",
           name.c_str(), lines.size());
  return ok;
}

std::vector<FeatureRow> loadTrainingRows(const std::string& name)
{
  std::vector<FeatureRow> rows;
  std::ifstream in(trainingCsvPath(name));
  std::string line;
  while (std::getline(in, line))
  {
    if (line.empty()) continue;
    if (line[0] == '#' || line[0] == '|') continue;
    FeatureRow row;
    if (csvToRow(line, row)) rows.push_back(row);
  }

  return rows;
}

// Parse "<policy> <score>" lines of a top-scores file; unknown policies
// and malformed lines are skipped, duplicate policy lines max-merge.
TopScores parseTopScoresFile(const std::string& path)
{
  TopScores tops;
  std::ifstream in(path);
  std::string line;
  while (std::getline(in, line))
  {
    std::istringstream ls(line);
    std::string policy;
    long long score = -1;
    if (!(ls >> policy >> score) || score < 0) continue;
    if (policy == "search")
      tops.search = std::max(tops.search, score);
    else if (policy == "tree")
      tops.tree = std::max(tops.tree, score);
    else if (policy == "net")
      tops.net = std::max(tops.net, score);
  }
  return tops;
}

// Serialize in fixed search/tree/net order, skipping unrecorded policies.
void writeTopScoresFile(const std::string& path, const TopScores& tops)
{
  std::ofstream out(path, std::ios::trunc);
  if (!out) return;
  const char* order[] = {"search", "tree", "net"};
  const long long values[] = {tops.search, tops.tree, tops.net};
  for (int i = 0; i < 3; i++)
    if (values[i] >= 0)
      out << order[i] << ' ' << values[i] << '\n';
}

// Which policy a legacy single-integer top-score file is attributed to:
// the session's current model type — tree wins when both models exist
// (tree autoplay was the historical default). "" when the session holds
// no model: nothing to attribute to, the legacy value is dropped.
std::string legacyTopScorePolicy(const std::string& name)
{
  if (isFile(join(sessionDir(name), "model.tree"))) return "tree";
  if (isFile(join(sessionDir(name), "model.net"))) return "net";
  return "";
}

long long readLegacyTopScore(const std::string& name)
{
  std::ifstream in(legacyTopScorePath(name));
  long long value = -1;
  // Scores are never negative; anything missing/corrupt reads as -1.
  if (in >> value && value >= 0) return value;
  return -1;
}

TopScores topScores(const std::string& name)
{
  if (!isValidSessionName(name)) return TopScores{};
  TopScores tops = parseTopScoresFile(topScoresPath(name));
  // Pre-migration view: fold a still-present legacy file into the policy
  // its model type implies (read-only; noteTopScore performs the actual
  // migration and removes the legacy file).
  const std::string policy = legacyTopScorePolicy(name);
  const long long legacy = policy.empty() ? -1 : readLegacyTopScore(name);
  if (policy == "search")
    tops.search = std::max(tops.search, legacy);
  else if (policy == "tree")
    tops.tree = std::max(tops.tree, legacy);
  else if (policy == "net")
    tops.net = std::max(tops.net, legacy);
  return tops;
}

void noteTopScore(const std::string& name, const std::string& policy,
                  long long score)
{
  if (!isValidSessionName(name)) return;
  if (policy != "search" && policy != "tree" && policy != "net") return;
  ensureSession(name);

  TopScores tops = parseTopScoresFile(topScoresPath(name));

  // One-time legacy migration: the old single-integer file does not
  // record which policy produced it; fold it into the policy its model
  // type implies (dropped when the session holds no model) and remove it.
  const std::string legacyPath = legacyTopScorePath(name);
  const bool hadLegacy = isFile(legacyPath);
  if (hadLegacy)
  {
    const long long legacy = readLegacyTopScore(name);
    const std::string attr = legacyTopScorePolicy(name);
    if (attr == "search")
      tops.search = std::max(tops.search, legacy);
    else if (attr == "tree")
      tops.tree = std::max(tops.tree, legacy);
    else if (attr == "net")
      tops.net = std::max(tops.net, legacy);
    unlink(legacyPath.c_str());
  }

  long long& cur = (policy == "search")   ? tops.search
                   : (policy == "tree")    ? tops.tree
                   : /* "net" */             tops.net;
  const bool improved = (cur < 0 || score > cur);  // keep the maximum
  if (improved) cur = score;

  // Leave the file untouched when nothing changed (keeps the old
  // skip-write behaviour for non-improving scores).
  if (!hadLegacy && !improved) return;
  writeTopScoresFile(topScoresPath(name), tops);
}

// True when training.csv is older than the session's current model file
// of the selected backend: the model already reflects every recorded
// row, so autoplay can reuse it instead of retraining (user question
// 2026-12-26: "why is training running when entering autoplay?").
// For the net backend, a model.opts newer than the model also marks it
// stale: editing the hyperparameters must not be silently ignored.
bool modelFresh(const std::string& sessionName,
                const std::string& modelFile)
{
  const std::string csv = trainingCsvPath(sessionName);
  struct stat csvSt {};
  if (stat(csv.c_str(), &csvSt) != 0)
    return false;  // no rows yet: nothing to be fresh about

  struct stat st {};
  if (stat((sessionDir(sessionName) + "/" + modelFile).c_str(), &st) != 0)
    return false;  // no model of this backend yet

  if (modelFile == "model.net")
  {
    struct stat optsSt {};
    if (stat((sessionDir(sessionName) + "/model.opts").c_str(), &optsSt) == 0 &&
        optsSt.st_mtime > st.st_mtime)
      return false;  // hyperparameters changed since training
  }

  return st.st_mtime >= csvSt.st_mtime;
}

std::vector<SessionInfo> listSessions()
{
  std::vector<SessionInfo> out;
  DIR* d = opendir(sessionsRoot().c_str());
  if (d == nullptr) return out;
  const std::string active = activeSessionName();
  struct dirent* ent;
  while ((ent = readdir(d)) != nullptr)
  {
    std::string name = ent->d_name;
    if (!isValidSessionName(name)) continue;
    if (!isDir(join(sessionsRoot(), name))) continue;
    SessionInfo info;
    info.name = name;
    info.active = (name == active);
    info.topScores = topScores(name);  // -1 per policy: never recorded
    // Which backends does this session hold? (both may coexist)
    {
      std::string types;
      if (isFile(join(sessionDir(name), "model.tree")))
        types = "tree";
      if (isFile(join(sessionDir(name), "model.net")))
        types += types.empty() ? "net" : "+net";
      info.modelType = types;
    }

    // Last-activity stamp: newest mtime of training.csv / model files.
    {
      time_t mt = 0;
      const std::string csv = trainingCsvPath(name);
      const std::string tree = join(sessionDir(name), "model.tree");
      const std::string net = join(sessionDir(name), "model.net");
      const std::string* paths[3] = {&csv, &tree, &net};
      for (const std::string* p : paths)
      {
        struct stat st;
        if (stat(p->c_str(), &st) == 0)
          mt = std::max(mt, st.st_mtime);
      }

      if (mt > 0)
      {
        char buf[32];
        const time_t t = mt;
        struct tm tmv;
        localtime_r(&t, &tmv);
        if (std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tmv) != 0)
          info.lastModified = buf;
      }
    }

    std::ifstream in(trainingCsvPath(name));
    std::string line;
    long long linesSum = 0;
    while (std::getline(in, line))
    {
      if (line.empty() || line[0] == '#' || line[0] == '|') continue;
      FeatureRow row;
      if (csvToRow(line, row))
      {
        info.rows++;
        linesSum += row.lines;
      }
    }

    if (info.rows > 0)
      info.linesPerPiece = static_cast<double>(linesSum) /
                           static_cast<double>(info.rows);

    out.push_back(info);
  }

  closedir(d);
  return out;
}

bool sessionExists(const std::string& name)
{
  return isValidSessionName(name) && isDir(sessionDir(name));
}

bool deleteSession(const std::string& name, bool force, std::string& err)
{
  if (!isValidSessionName(name))
  {
    err = "invalid session name";
    return false;
  }

  if (name == activeSessionName() && !force)
  {
    err = "session is active (use --force to delete anyway)";
    return false;
  }

  std::string path = sessionDir(name);
  if (!isDir(path))
  {
    err = "no such session";
    return false;
  }

  if (!removeTree(path))
  {
    err = "removal failed";
    return false;
  }

  return true;
}

SessionRecorder::SessionRecorder(const std::string& name) : name_(name)
{
  ensureSession(name_);
}

void SessionRecorder::attach(Game& game)
{
  game.onSpawn = [this](const Game& g) { this->onSpawn(g); };
  game.onLock = [this](int piece, int col, int rotation, int rows) {
    this->onLock(piece, col, rotation, rows);
  };

  // Seed the pending row for the piece that spawned before the hooks
  // existed (the Game constructor's first spawn).
  onSpawn(game);
}

void SessionRecorder::onSpawn(const Game& game)
{
  FeatureRow row;
  extractSpawnFeatures(game, row);
  pending_ = row;
  hasPending_ = true;
}

void SessionRecorder::onLock(int piece, int col, int rotation, int rowsCleared)
{
  if (!hasPending_) return;
  FeatureRow row = pending_;
  lockLabel(piece, col, rotation, row);
  row.lines = rowsCleared;
  appendTrainingRow(name_, row);
  rowsWritten_++;
  hasPending_ = false;
}

}  // namespace tetris