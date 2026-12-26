// c45.cpp — see c45.h.
#include "c45.h"

#include "feature_rows.h"
#include "runlog.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <sstream>
#include <vector>

namespace tetris
{

namespace
{

// Canonical feature-column order (also the .names/.data column order).
const char* kFeatureColNames[] = {"piece",
                                  "next",
                                  "h0",
                                  "h1",
                                  "h2",
                                  "h3",
                                  "h4",
                                  "h5",
                                  "h6",
                                  "h7",
                                  "h8",
                                  "h9",
                                  "holes",
                                  "bump"};
constexpr int kFeatureColCount = 14;

// Columns declared "continuous" in .names (schema: numeric, binned by
// C5.0; only when they vary — constant columns are dropped entirely).
// Derived schema features (maxH, sumH20, ...) are numeric like holes/bump.
bool isContinuousCol(const std::string& name)
{
  return name == "holes" || name == "bump" || name == "maxH" ||
         name == "minH" || name == "gap" || name == "sumH20" ||
         name == "meanH10" || name == "wells" || name == "wellDepth2" ||
         name == "danger12";
}

// Columns declared "[ordered]" in .names: the h0..h9 column heights are
// naturally ordinal, so C5.0 may use binary range splits (h4 <= 2) instead
// of set-membership tests. piece/next stay unordered (nominal codes).
bool isOrderedCol(const std::string& name)
{
  return name.size() == 2 && name[0] == 'h' && name[1] >= '0' &&
         name[1] <= '9';
}

int featureValue(const std::string& attr, const FeatureRow& row)
{
  if (attr == "piece") return row.piece;
  if (attr == "next") return row.next;
  if (attr == "holes") return row.holes;
  if (attr == "bump") return row.bump;
  if (attr.size() == 2 && attr[0] == 'h' && attr[1] >= '0' && attr[1] <= '9')
    return row.heights[attr[1] - '0'];
  // Derived schema features (measured by scripts/schema_probe.sh). They
  // are computed from the raw row so any schema is just a list of names;
  // training (trainC45) and inference (Predictor::valueFor) share this
  // function, so the two can never drift apart.
  if (attr == "maxH")
  {
    int m = 0;
    for (int i = 0; i < 10; i++)
      if (row.heights[i] > m) m = row.heights[i];
    return m;
  }

  if (attr == "sumH20" || attr == "meanH10")
  {
    int s = 0;
    for (int i = 0; i < 10; i++) s += row.heights[i];
    return attr == "sumH20" ? s / 20 : s / 10;
  }

  if (attr == "wells" || attr == "wellDepth2")
  {
    int wells = 0, wellDepth = 0;
    for (int i = 0; i < 10; i++)
    {
      int l = (i == 0) ? row.heights[0] : row.heights[i - 1];
      int r = (i == 9) ? row.heights[9] : row.heights[i + 1];
      int nb = (l < r) ? l : r;
      int d = nb - row.heights[i];
      if (d > 0)
      {
        wells++;
        if (d > wellDepth) wellDepth = d;
      }
    }

    return attr == "wells" ? wells : wellDepth / 2;
  }

  if (attr == "danger12")
  {
    int n = 0;
    for (int i = 0; i < 10; i++)
      if (row.heights[i] >= 12) n++;
    return n;
  }

  // Schema v2 (2026-12-26, option B): position-aware engineered features.
  // The raw h0..h9 block forces an axis-aligned tree to rediscover WHERE
  // the low/high/well columns are via pairwise splits; handing it argmin /
  // argmax / minH / gap exposes those quantities directly, which is the
  // only way an axis-aligned learner can cheaply express "place in the
  // lowest column" style policies.
  if (attr == "minH")
  {
    int m = row.heights[0];
    for (int i = 1; i < 10; i++)
      if (row.heights[i] < m) m = row.heights[i];
    return m;
  }

  if (attr == "gap")
  {
    int lo = row.heights[0], hi = row.heights[0];
    for (int i = 1; i < 10; i++)
    {
      if (row.heights[i] < lo) lo = row.heights[i];
      if (row.heights[i] > hi) hi = row.heights[i];
    }

    return hi - lo;
  }

  if (attr == "argmin" || attr == "argmax")
  {
    const bool wantMin = (attr[4] == 'i');
    int best = 0;
    for (int i = 1; i < 10; i++)
    {
      const bool better = wantMin ? (row.heights[i] < row.heights[best])
                                  : (row.heights[i] > row.heights[best]);
      if (better)
        best = i;
    }

    return best;
  }

  return -1;
}

// Schema projection (scripts/schema_probe.sh measured repeat/ceiling per
// candidate). The training CSV keeps every raw column, so the schema is
// applied at training time: any past session can be re-trained under a
// different schema without regenerating data. AITETRIS_SCHEMA selects;
// unset = s0 (all 14 raw columns, the legacy behaviour).
std::vector<std::string> schemaCols(const std::string& name)
{
  if (name == "s1")
    return {"piece", "next", "holes", "bump"};
  if (name == "s6")
    return {"piece", "next", "holes", "bump", "maxH"};
  if (name == "s7")
    return {"piece", "next", "holes", "bump", "maxH", "sumH20"};
  if (name == "s8")
    return {"piece", "next", "holes", "bump", "maxH", "sumH20", "wells",
            "wellDepth2"};
  if (name == "s9")
    return {"piece", "next", "holes", "bump", "maxH", "sumH20", "danger12",
            "wellDepth2"};
  // Schema v2 (option B, 2026-12-26): raw board block PLUS position-aware
  // engineered features. s10 keeps everything; s11 drops the raw h0..h9
  // block (coarse + engineered only) to test whether the engineered
  // columns alone carry the position signal.
  if (name == "s10")
    return {"piece",     "next",    "h0",       "h1",       "h2",
            "h3",         "h4",      "h5",       "h6",       "h7",
            "h8",         "h9",      "holes",    "bump",     "maxH",
            "minH",       "gap",     "argmin",   "argmax",   "sumH20",
            "wells",      "wellDepth2", "danger12"};
  if (name == "s11")
    return {"piece",   "next",   "holes",  "bump",  "maxH",
            "minH",    "gap",    "argmin", "argmax", "sumH20",
            "wells",   "wellDepth2", "danger12"};
  std::vector<std::string> cols(kFeatureColNames,
                                kFeatureColNames + kFeatureColCount);
  return cols;
}

std::string trimSpace(const std::string& s)
{
  size_t b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return "";
  size_t e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

bool execBit(const std::string& path)
{
  return access(path.c_str(), X_OK) == 0;
}

std::string exeDir()
{
  char buf[4096];
  ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (n <= 0) return "";
  buf[n] = '\0';
  std::string p(buf);
  size_t slash = p.rfind('/');
  if (slash == std::string::npos) return "";
  return p.substr(0, slash);
}

// Run exe with argv (argv[0] = "prog"), cwd = workdir, stdin = /dev/null,
// capture stdout+stderr. Returns exit status, or -1 on spawn failure.
int runCaptured(const std::string& exe, char* const argv[],
                 const std::string& workdir, std::string& captured)
{
  int pfd[2];
  if (pipe(pfd) != 0) return -1;
  pid_t pid = fork();
  if (pid < 0)
  {
    close(pfd[0]);
    close(pfd[1]);
    return -1;
  }

  if (pid == 0)
  {
    close(pfd[0]);
    dup2(pfd[1], STDOUT_FILENO);
    dup2(pfd[1], STDERR_FILENO);
    close(pfd[1]);
    int devnull = open("/dev/null", O_RDONLY);
    if (devnull >= 0)
    {
      dup2(devnull, STDIN_FILENO);
      close(devnull);
    }

    if (chdir(workdir.c_str()) != 0) _exit(127);
    execv(exe.c_str(), argv);
    _exit(127);
  }

  close(pfd[1]);
  char buf[8192];
  ssize_t n;
  while ((n = read(pfd[0], buf, sizeof(buf))) > 0)
    captured.append(buf, static_cast<size_t>(n));
  close(pfd[0]);
  int status = 0;
  if (waitpid(pid, &status, 0) < 0) return -1;
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  return -1;
}

void writeFile(const std::string& path, const std::string& content)
{
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << content;
}

bool fileExists(const std::string& path)
{
  struct stat st;
  return stat(path.c_str(), &st) == 0;
}

// Search $PATH for an executable named `name`; "" when absent.
std::string findInPath(const std::string& name)
{
  const char* path = getenv("PATH");
  if (path == nullptr) return "";
  std::istringstream ss(path);
  std::string entry;
  while (std::getline(ss, entry, ':'))
  {
    if (entry.empty()) continue;
    if (execBit(entry + "/" + name)) return entry + "/" + name;
  }

  return "";
}

// Two-tree target (2026-12-26 user directive: try splitting the OH label
// into two narrower trees). AITETRIS_TARGET=split trains model_o (orient
// digit) + model_h (hcol digit) from the SAME rows; the Predictor then
// classifies each tree independently and concatenates the digits, so the
// public 2-char OH class string (and every caller) is unchanged.
bool splitTargetEnabled()
{
  const char* t = std::getenv("AITETRIS_TARGET");
  return t != nullptr && std::string(t) == "split";
}

using ClassOf = std::string (*)(const FeatureRow&);

std::string classOh(const FeatureRow& r)
{
  return ohClass(r);
}

std::string classOrient(const FeatureRow& r)
{
  return std::to_string(r.orient);
}

std::string classHcol(const FeatureRow& r)
{
  return std::to_string(r.hcol);
}

}  // namespace

bool findC45Tools(C45Tools& tools, std::string& err)
{
  std::vector<std::string> dirs;
  std::string ed = exeDir();
  if (!ed.empty())
  {
    dirs.push_back(ed + "/c45/bin");
    // Repo layout: the R8 trainer is built from contrib source (not by
    // CMake); find it next to the source tree when running build/aitetris.
    dirs.push_back(ed + "/../contrib/c4.5r8/R8/Src");
  }

  const char* home = getenv("HOME");
  if (home != nullptr && home[0] != '\0')
    dirs.push_back(std::string(home) + "/.aitetris/c45/bin");

  for (const auto& d : dirs)
  {
    if (tools.c45trainer.empty() && execBit(d + "/c4.5"))
      tools.c45trainer = d + "/c4.5";
  }

  if (tools.c45trainer.empty()) tools.c45trainer = findInPath("c4.5");

  if (tools.c45trainer.empty())
  {
    err = "no C4.5 R8 trainer found (searched " + ed +
          "/c45/bin, contrib/c4.5r8/R8/Src, $HOME/.aitetris/c45/bin, "
          "$PATH); build contrib/c4.5r8/R8/Src/c4.5.";
    return false;
  }

  return true;
}

TrainResult trainOneModel(const C45Tools& tools, const std::vector<FeatureRow>& rows,
                          const std::string& dir, const std::string& stem,
                          ClassOf classOf)
{
  TrainResult res;
  res.rowsIn = static_cast<int>(rows.size());
  if (rows.empty())
  {
    res.err = "no training rows";
    return res;
  }

  res.trainer = "c4.5r8";
  runlog("trainer: %s", res.trainer.c_str());
  if (tools.c45trainer.empty())
  {
    res.err = "no C4.5 R8 trainer found";
    return res;
  }

  // 1) Every row is used: the R8 trainer has no case cap.
  std::vector<size_t> idx(rows.size());
  for (size_t i = 0; i < idx.size(); i++) idx[i] = i;
  res.casesUsed = static_cast<int>(idx.size());

  // 2) Class values: distinct OH strings, sorted.
  std::vector<std::string> classes;
  for (size_t i : idx)
    classes.push_back(classOf(rows[i]));
  std::sort(classes.begin(), classes.end());
  classes.erase(std::unique(classes.begin(), classes.end()), classes.end());
  if (classes.size() < 2)
  {
    res.err = "single class in training data - nothing to learn";
    return res;
  }

  // 3) Column inclusion: C5.0 rejects single-valued attributes, so only
  //    columns with >= 2 distinct values are declared/serialized. The
  //    column list comes from the selected schema (AITETRIS_SCHEMA).
  const char* schemaEnv = std::getenv("AITETRIS_SCHEMA");
  const std::string schemaName = schemaEnv ? schemaEnv : "s0";
  const std::vector<std::string> schemaAll = schemaCols(schemaName);
  runlog("schema '%s': %zu candidate columns",
         schemaName.c_str(), schemaAll.size());
  std::vector<std::string> cols;
  std::vector<std::vector<int>> colValues;
  for (const std::string& cname : schemaAll)
  {
    std::vector<int> vals;
    for (size_t i : idx) vals.push_back(featureValue(cname, rows[i]));
    std::sort(vals.begin(), vals.end());
    vals.erase(std::unique(vals.begin(), vals.end()), vals.end());
    if (vals.size() >= 2)
    {
      cols.push_back(cname);
      colValues.push_back(vals);
    }
  }

  if (cols.empty())
  {
    res.err = "no varying feature columns";
    return res;
  }

  // 4) Write .names + .data, run the trainer, capture its output.
  if (mkdir(dir.c_str(), 0755) != 0 && errno == ENOENT)
  {
    size_t slash = dir.rfind('/');
    if (slash != std::string::npos && slash > 0)
      mkdir(dir.substr(0, slash).c_str(), 0755);
    mkdir(dir.c_str(), 0755);  // ignore EEXIST
  }

  std::string namesPath = dir + "/" + stem + ".names";
  std::string dataPath = dir + "/" + stem + ".data";
  {
    std::ostringstream names;
    names << "| Generated by aitetris; do not edit. Class values first.\n";
    for (size_t i = 0; i < classes.size(); i++)
    {
      if (i) names << ',';
      names << classes[i];
    }

    names << "\n";
    for (size_t c = 0; c < cols.size(); c++)
    {
      names << cols[c] << ": ";
      // Ordinal columns: C4.5 has no [ordered] marker (ReadName would
      // fold it into the first value token) — declare them "continuous"
      // instead (same range-split behaviour).
      if (isContinuousCol(cols[c]) || isOrderedCol(cols[c]))
      {
        names << "continuous";
      }
      else
      {
        const auto& vals = colValues[c];
        for (size_t v = 0; v < vals.size(); v++)
        {
          if (v) names << ',';
          names << vals[v];
        }
      }

      names << "\n";
    }

    writeFile(namesPath, names.str());
  }

  {
    std::ostringstream data;
    for (size_t i : idx)
    {
      const FeatureRow& row = rows[i];
      for (size_t c = 0; c < cols.size(); c++)
      {
        if (c) data << ',';
        data << featureValue(cols[c], row);
      }

      data << ',' << classOf(row) << '\n';
    }

    writeFile(dataPath, data.str());
  }

  std::string captured;
  // Trainer options: AITETRIS_C45_OPTS (R8 trainer; space-separated,
  // e.g. "-t 10" trials, "-w N" windowing). Empty = trainer defaults.
  const char* optsEnv = "AITETRIS_C45_OPTS";
  std::vector<std::string> extraOpts;
  if (const char* opts = std::getenv(optsEnv))
  {
    std::istringstream ss(opts);
    std::string o;
    while (ss >> o)
      extraOpts.push_back(o);
  }

  std::vector<std::string> argvStore;
  argvStore.push_back("c4.5");
  argvStore.push_back("-f");
  argvStore.push_back(stem);
  for (auto& o : extraOpts)
    argvStore.push_back(o);
  std::vector<char*> argvVec;
  for (auto& s : argvStore)
    argvVec.push_back(const_cast<char*>(s.c_str()));
  argvVec.push_back(nullptr);
  const std::string trainerPath = tools.c45trainer;
  int status = runCaptured(trainerPath, argvVec.data(), dir, captured);
  runlog("trainer opts: [%s]", std::getenv(optsEnv) ? std::getenv(optsEnv) : "");

  std::string logPath = dir + "/" + stem + ".train.log";
  writeFile(logPath, captured);
  writeFile(dir + "/rules.txt", captured);
  res.logPath = logPath;

  std::string treePath = dir + "/" + stem + ".tree";
  if (status == 0 && fileExists(treePath))
  {
    res.ok = true;
  }
  else
  {
    res.err = res.trainer + " exit " + std::to_string(status) + " (see " + logPath + ")";
  }

  return res;
}

TrainResult trainC45(const C45Tools& tools, const std::vector<FeatureRow>& rows,
                     const std::string& dir, const std::string& stem)
{
  if (!splitTargetEnabled())
    return trainOneModel(tools, rows, dir, stem, classOh);

  // Split target: two narrower trees from the same rows (user directive
  // 2026-12-26). Both models see identical feature columns; only the
  // class string differs (orient digit vs hcol digit).
  TrainResult ro = trainOneModel(tools, rows, dir, stem + "_o", classOrient);
  TrainResult rh = trainOneModel(tools, rows, dir, stem + "_h", classHcol);
  TrainResult res = ro;
  res.ok = ro.ok && rh.ok;
  res.trainer = "c4.5r8-split";
  res.err = ro.err.empty() ? rh.err : (ro.err.empty() ? rh.err : ro.err + " | " + rh.err);
  res.logPath = rh.logPath.empty() ? ro.logPath : rh.logPath;
  runlog("target 'split': two trees %s_o / %s_h", stem.c_str(), stem.c_str());
  return res;
}

void dumpRules(const std::string& rulesPath, std::ostream& out)
{
  std::ifstream in(rulesPath);
  if (!in)
  {
    out << "(no rules yet: " << rulesPath << ")\n";
    return;
  }

  out << in.rdbuf();
}

std::string majorityClass(const std::vector<FeatureRow>& rows)
{
  std::map<std::string, int> counts;
  for (const auto& row : rows) counts[ohClass(row)]++;
  std::string best;
  int bestCount = 0;
  for (const auto& kv : counts)
  {
    if (kv.second > bestCount)
    {
      bestCount = kv.second;
      best = kv.first;
    }
  }

  return best;
}

std::string Predictor::valueFor(const std::string& attr, const FeatureRow& row) const
{
  int v = featureValue(attr, row);
  if (v < 0) return "";
  // Clamp to the model's declared domain: an out-of-domain discrete value
  // would make the classifier report BADATTVAL (and the vendored Error()
  // exits the process after 10 errors). Gameplay can exceed the training
  // range (e.g. a stack column deeper than any trained case); we snap to
  // the nearest declared value — "treat as deepest observed".
  auto it = domains_.find(attr);
  if (it != domains_.end())
  {
    const std::vector<int>& vals = it->second;
    if (!vals.empty())
    {
      if (v <= vals.front())
        v = vals.front();
      else if (v >= vals.back())
        v = vals.back();
      else
      {
        auto up = std::lower_bound(vals.begin(), vals.end(), v);
        const int lo = *std::prev(up), hi = *up;
        v = (v - lo <= hi - v) ? lo : hi;
      }
    }
  }

  return std::to_string(v);
}

Predictor::Predictor(const C45Tools&, const std::string& dir, const std::string& stem)
{
  // Attribute names come from the generated .names file (single source
  // of truth): skip comment lines, then the first content line is the
  // class-value list, the rest are "name: values" attribute lines.
  // Discrete value lists are kept for out-of-domain clamping (valueFor).
  // Split target: the orient tree's .names supplies the attribute list
  // (identical schema for both trees); the hcol tree is loaded alongside.
  split_ = splitTargetEnabled();
  const std::string stemO = split_ ? stem + "_o" : stem;
  {
    std::ifstream in(dir + "/" + stemO + ".names");
    std::string line;
    bool first = true;
    while (std::getline(in, line))
    {
      std::string t = trimSpace(line);
      if (t.empty() || t[0] == '|' || t[0] == '#') continue;
      if (first)
      {
        first = false;  // class values line
        continue;
      }

      size_t colon = t.find(':');
      if (colon == std::string::npos) continue;
      std::string name = trimSpace(t.substr(0, colon));
      std::string rest = trimSpace(t.substr(colon + 1));
      // C4.5's GetNames terminates every .names line with '.', so a
      // continuous column reads as "continuous." — strip the terminator
      // before classifying the rest (value lists are unaffected: their
      // tokens are integers, and a trailing '.' on the last token would
      // otherwise parse via atoi anyway).
      if (!rest.empty() && rest.back() == '.')
        rest.pop_back();
      attrs_.push_back(name);
      // Rest is "continuous" or a comma-separated value list, optionally
      // prefixed "[ordered] " (ordinal columns; see isOrderedCol).
      if (rest.rfind("[ordered]", 0) == 0)
        rest = trimSpace(rest.substr(std::string("[ordered]").size()));
      if (rest != "continuous" && !rest.empty())
      {
        std::vector<int> vals;
        std::istringstream vs(rest);
        std::string tok;
        while (std::getline(vs, tok, ','))
        {
          tok = trimSpace(tok);
          if (!tok.empty()) vals.push_back(std::atoi(tok.c_str()));
        }

        std::sort(vals.begin(), vals.end());
        if (!vals.empty()) domains_[name] = vals;
      }
    }
  }

  if (attrs_.empty()) return;

  if (!c45_.load(dir, stemO))
    markDead("c4.5 model load failed");
  if (split_ && !c45h_.load(dir, stem + "_h"))
    markDead("c4.5 hcol model load failed");
}

Predictor::~Predictor() = default;

void Predictor::markDead(const char* why)
{
  if (getenv("AITETRIS_AUTOPLAY_TRACE"))
    std::fprintf(stderr, "predictor: dead (%s)\n", why);
  c45_.release();  // idempotent; inert from here on
}

std::string Predictor::classify(const FeatureRow& row)
{
  if (!c45_.loaded()) return "";
  std::vector<std::string> vals;
  vals.reserve(attrs_.size());
  for (const auto& a : attrs_)
  {
    std::string v = valueFor(a, row);
    if (v.empty())
    {
      markDead("unmodeled attribute");  // tree asks for something we don't model
      return "";
    }

    vals.push_back(std::move(v));
  }

  if (split_)
  {
    const std::string o = c45_.classify(vals);
    const std::string h = c45h_.classify(vals);
    if (o.empty() || h.empty())
      return "";
    return o + h;
  }

  return c45_.classify(vals);
}

}  // namespace tetris