// train_history.cpp — see train_history.h.
#include "train_history.h"

#include <sys/stat.h>
#include <sys/types.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <string>
#include <vector>

namespace tetris
{
namespace
{

// Records kept for the fit: the newest this many (the file is
// append-ordered, so the tail is the recent window).
constexpr size_t kMaxHist = 8;

// Extract "key":<number> from a record line written by this module.
bool fieldNum(const std::string& line, const char* key, long long& out)
{
  const std::string pat = std::string("\"") + key + "\":";
  const size_t p = line.find(pat);
  if (p == std::string::npos)
    return false;
  size_t i = p + pat.size();
  while (i < line.size() && (line[i] == ' ' || line[i] == '\t'))
    ++i;
  char* end = nullptr;
  const long long v = std::strtoll(line.c_str() + i, &end, 10);
  if (end == line.c_str() + i)
    return false;
  out = v;
  return true;
}

// Parse one history line. Only the fields the fit needs are required;
// anything else (or a malformed line) makes the record unusable and it
// is skipped. The lines are written by recordTrainHistory, so the shape
// is fixed: {"ts":N,"backend":"c45","rows":N,"epochs":N,"hidden":N,
// "threads":N,"ms":N}.
bool parseLine(const std::string& line, TrainHistoryRec& rec)
{
  const std::string pat = "\"backend\":\"";
  const size_t p = line.find(pat);
  if (p == std::string::npos)
    return false;
  const size_t q = line.find('"', p + pat.size());
  if (q == std::string::npos || q == p + pat.size())
    return false;
  rec.backend = line.substr(p + pat.size(), q - p - pat.size());
  if (!fieldNum(line, "rows", rec.rows))
    return false;
  if (!fieldNum(line, "ms", rec.ms))
    return false;
  fieldNum(line, "epochs", rec.epochs);   // optional
  fieldNum(line, "hidden", rec.hidden);   // optional
  {
    long long thr = 0;
    if (fieldNum(line, "threads", thr))
      rec.threads = static_cast<int>(thr);
  }

  fieldNum(line, "ts", rec.ts);            // optional
  return rec.rows > 0 && rec.ms > 0 && !rec.backend.empty();
}

}  // namespace

std::string trainHistoryPath()
{
  const char* env = std::getenv("AITETRIS_TRAIN_HISTORY");
  if (env != nullptr && env[0] != '\0')
    return env;
  const char* home = std::getenv("HOME");
  if (home == nullptr || home[0] == '\0')
    return std::string();
  return std::string(home) + "/.aitetris/train-history.jsonl";
}

void recordTrainHistory(const TrainHistoryRec& rec)
{
  const std::string path = trainHistoryPath();
  if (path.empty() || rec.rows <= 0 || rec.ms <= 0)
    return;  // best-effort: never fail a training run over bookkeeping
  // Ensure the parent directory exists (~/.aitetris by default).
  const size_t slash = path.find_last_of('/');
  if (slash != std::string::npos && slash > 0)
    ::mkdir(path.substr(0, slash).c_str(), 0755);  // EEXIST is fine
  std::ofstream out(path, std::ios::app);
  if (!out)
    return;
  long long ts = rec.ts;
  if (ts <= 0)
    ts = static_cast<long long>(std::time(nullptr));
  out << "{\"ts\":" << ts << ",\"backend\":\"" << rec.backend
      << "\",\"rows\":" << rec.rows << ",\"epochs\":" << rec.epochs
      << ",\"hidden\":" << rec.hidden << ",\"threads\":" << rec.threads
      << ",\"ms\":" << rec.ms << "}\n";
}

double predictTrainMs(const std::string& backend, long long rows,
                      long long epochs, std::string& provenance)
{
  provenance = "no training history yet";
  if (rows <= 0)
    return 0.0;

  // Load this backend's records, in file order (oldest first).
  std::vector<TrainHistoryRec> hist;
  std::ifstream in(trainHistoryPath());
  if (in)
  {
    std::string line;
    while (std::getline(in, line))
    {
      TrainHistoryRec r;
      if (parseLine(line, r) && r.backend == backend)
        hist.push_back(r);
    }
  }

  if (hist.empty())
    return 0.0;

  // Keep only the newest kMaxHist records.
  if (hist.size() > kMaxHist)
    hist.erase(hist.begin(), hist.end() - kMaxHist);

  // Least-squares fit of log(ms-per-epoch) = b*log(rows) + a. The net
  // backend normalises by epochs so the fit transfers across epoch
  // counts; `epochs` is re-applied to the prediction afterwards.
  double sumX = 0.0, sumY = 0.0, sumXY = 0.0, sumXX = 0.0;
  const double n = static_cast<double>(hist.size());
  for (const TrainHistoryRec& r : hist)
  {
    const double x = std::log(static_cast<double>(r.rows));
    const double y =
        std::log(static_cast<double>(r.ms) / std::max(1LL, r.epochs));
    sumX += x;
    sumY += y;
    sumXY += x * y;
    sumXX += x * x;
  }

  double b = 1.0;  // fallback slope: linear in rows
  double a = 0.0;
  const double denom = sumXX - sumX * sumX / n;
  if (hist.size() >= 2 && denom > 1e-9)
  {
    b = (sumXY - sumX * sumY / n) / denom;
    // Trainer cost is at least linear in rows; the upper clamp keeps a
    // single wild record from producing absurd extrapolations. When the
    // slope is clamped, the intercept is recomputed so the line still
    // passes through the centroid of the log-log points.
    if (b < 1.0)
      b = 1.0;
    if (b > 4.0)
      b = 4.0;
  }

  a = sumY / n - b * sumX / n;

  const double perEpoch = std::exp(a) * std::pow(static_cast<double>(rows), b);
  if (!(perEpoch > 0.0))
    return 0.0;
  const double ms = perEpoch * static_cast<double>(std::max(1LL, epochs));

  char buf[80];
  if (hist.size() == 1)
    std::snprintf(buf, sizeof buf, "from 1 prior run (linear)");
  else if (b == 1.0)
    std::snprintf(buf, sizeof buf, "from %zu prior runs (linear)", hist.size());
  else
    std::snprintf(buf, sizeof buf, "from %zu prior runs, ~rows^%.1f",
                  hist.size(), b);
  provenance = buf;
  return ms;
}

}  // namespace tetris