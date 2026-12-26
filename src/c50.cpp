// c50.cpp — see c50.h.
#include "c50.h"

#include "feature_rows.h"
#include "runlog.h"

#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#if defined(__linux__)
#include <pty.h>
#include <utmp.h>  // login_tty (glibc keeps it here, not in pty.h)
#else
#include <util.h>
#endif

#include <fcntl.h>
#include <poll.h>
#include <signal.h>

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

// Fixed seed: retraining the same session yields the same 400-case sample.
constexpr unsigned kSampleSeed = 20261225;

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
         name == "sumH20" || name == "meanH10" || name == "wells" ||
         name == "wellDepth2" || name == "danger12";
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
  // training (trainC50) and inference (Predictor::valueFor) share this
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

// True when the file exists and its first byte equals b. Used to
// auto-detect the .tree format: C4.5 R8 binary trees start with '\n'
// (OutTree), See5 text trees with 'i' ("id=..."). Missing file: false.
bool firstByteIs(const std::string& path, unsigned char b)
{
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  const int c = in.get();
  return c == static_cast<int>(b);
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

}  // namespace

bool findC50Tools(C50Tools& tools, std::string& err)
{
  std::vector<std::string> dirs;
  const char* env = getenv("AITETRIS_C50_DIR");
  if (env != nullptr && env[0] != '\0') dirs.push_back(env);
  std::string ed = exeDir();
  if (!ed.empty())
  {
    dirs.push_back(ed + "/c50/bin");
    // Repo layout: the R8 trainer is built from contrib source (not by
    // CMake); find it next to the source tree when running build/aitetris.
    dirs.push_back(ed + "/../contrib/c4.5r8/R8/Src");
  }
  const char* home = getenv("HOME");
  if (home != nullptr && home[0] != '\0')
    dirs.push_back(std::string(home) + "/.aitetris/c50/bin");

  // Both trainers are optional here: trainC50 prefers the uncapped
  // C4.5 R8 trainer and falls back to c5.0demo (400-case cap).
  for (const auto& d : dirs)
  {
    if (tools.c50demo.empty() && execBit(d + "/c5.0demo"))
      tools.c50demo = d + "/c5.0demo";
    if (tools.c45trainer.empty() && execBit(d + "/c4.5"))
      tools.c45trainer = d + "/c4.5";
  }
  if (tools.c50demo.empty()) tools.c50demo = findInPath("c5.0demo");
  if (tools.c45trainer.empty()) tools.c45trainer = findInPath("c4.5");

  // predict is optional: only the legacy pty backend uses it, and only
  // meaningfully alongside a demo-trained (See5-format) tree.
  if (!tools.c50demo.empty())
  {
    const std::string d =
        tools.c50demo.substr(0, tools.c50demo.find_last_of('/'));
    if (execBit(d + "/predict")) tools.predict = d + "/predict";
    else tools.predict = findInPath("predict");
  }

  if (tools.c50demo.empty() && tools.c45trainer.empty())
  {
    err = "no trainer found (c5.0demo / c4.5; searched $AITETRIS_C50_DIR, " +
          ed + "/c50/bin, contrib/c4.5r8/R8/Src, $HOME/.aitetris/c50/bin, "
          "$PATH). Extract contrib/C50Demo_linux.tgz with "
          "--strip-components=2 into $HOME/.aitetris/c50, or build "
          "contrib/c4.5r8/R8/Src/c4.5.";
    return false;
  }
  return true;
}

TrainResult trainC50(const C50Tools& tools, const std::vector<FeatureRow>& rows,
                     const std::string& dir, const std::string& stem)
{
  TrainResult res;
  res.rowsIn = static_cast<int>(rows.size());
  if (rows.empty())
  {
    res.err = "no training rows";
    return res;
  }
  // Trainer selection: the native C4.5 R8 trainer (no case cap) is
  // preferred when present. AITETRIS_C50_TRAINER=demo forces the C5.0
  // demo trainer (400-case cap), =r8 forces the R8 trainer.
  const char* trainerWant = std::getenv("AITETRIS_C50_TRAINER");
  const std::string want = trainerWant != nullptr ? trainerWant : "";
  bool r8Path = (want != "demo");
  if (want == "r8" && tools.c45trainer.empty())
  {
    res.err = "AITETRIS_C50_TRAINER=r8 but no c4.5 R8 trainer found";
    return res;
  }
  if (r8Path && tools.c45trainer.empty()) r8Path = false;
  if (!r8Path && tools.c50demo.empty())
  {
    res.err = "c5.0demo binary not found";
    return res;
  }
  res.trainer = r8Path ? "c4.5r8" : "c5.0demo";
  runlog("trainer: %s", res.trainer.c_str());

  // 1) Sample down to the demo cap (demo trainer only; the R8 path uses
  // every row), stratified by (piece, orient class) so every label
  // stratum is represented. Uniform sampling left coverage to chance (the
  // golden dataset never exercised orient classes 2/3 of T/J/L).
  // Reproducible: fixed seed, std::map's ordered strata.
  std::vector<size_t> idx(rows.size());
  for (size_t i = 0; i < idx.size(); i++) idx[i] = i;
  if (!r8Path && idx.size() > static_cast<size_t>(kC50MaxCases))
  {
    std::map<std::pair<int, int>, std::vector<size_t>> strata;
    for (size_t i : idx)
      strata[std::make_pair(rows[i].piece, rows[i].orient)].push_back(i);
    std::mt19937 rng(kSampleSeed);
    for (auto& kv : strata)
      std::shuffle(kv.second.begin(), kv.second.end(), rng);
    const size_t N = static_cast<size_t>(kC50MaxCases);
    if (strata.size() > N)
    {
      // More strata than cases: full coverage impossible; uniform fallback.
      runlog("strata %zu exceed cap %d: uniform sampling fallback",
             strata.size(), kC50MaxCases);
      std::shuffle(idx.begin(), idx.end(), rng);
      idx.resize(N);
    }
    else
    {
      // >=1 case per stratum, then distribute the remainder proportionally
      // to stratum size (largest-remainder; ties by stratum key order).
      std::vector<std::pair<std::pair<int, int>, std::vector<size_t>>>
          entries(strata.begin(), strata.end());
      std::vector<size_t> alloc(entries.size(), 1);
      std::vector<size_t> frac(entries.size(), 0);
      const size_t R = N - entries.size();
      const size_t total = rows.size();
      size_t given = 0;
      for (size_t s = 0; s < entries.size(); s++)
      {
        const size_t prod = R * entries[s].second.size();
        alloc[s] += prod / total;
        frac[s] = prod % total;
        given += prod / total;
      }
      // Hand out the leftover (R - given) one-by-one, largest remainder
      // first; stable_sort keeps stratum-key order for ties.
      std::vector<size_t> order(entries.size());
      for (size_t s = 0; s < order.size(); s++) order[s] = s;
      std::stable_sort(order.begin(), order.end(),
                       [&](size_t a, size_t b) { return frac[a] > frac[b]; });
      const size_t leftover = R - given;
      for (size_t k = 0; k < leftover; k++) alloc[order[k % order.size()]]++;
      std::vector<size_t> sampled;
      sampled.reserve(N);
      for (size_t s = 0; s < entries.size(); s++)
        for (size_t k = 0; k < alloc[s]; k++)
          sampled.push_back(entries[s].second[k]);
      runlog("stratified sample: %zu strata over %zu rows -> %zu cases",
             entries.size(), rows.size(), sampled.size());
      idx.swap(sampled);
    }
  }
  res.casesUsed = static_cast<int>(idx.size());

  // 2) Class values: distinct OH strings, sorted.
  std::vector<std::string> classes;
  for (size_t i : idx) classes.push_back(ohClass(rows[i]));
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
      // Ordinal columns get C5.0's [ordered] marker (range splits);
      // C4.5 has no such marker — ReadName would fold "[ordered]" into
      // the first value token — so the R8 path declares them
      // "continuous" instead (same range-split behaviour).
      if (isContinuousCol(cols[c]) || (r8Path && isOrderedCol(cols[c])))
      {
        names << "continuous";
      }
      else
      {
        if (!r8Path && isOrderedCol(cols[c])) names << "[ordered] ";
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
      data << ',' << ohClass(row) << '\n';
    }
    writeFile(dataPath, data.str());
  }

  std::string captured;
  // Trainer options: AITETRIS_C50_OPTS (demo trainer; space-separated,
  // e.g. "-g" disables global tree pruning, "-b -t 10" boosts) /
  // AITETRIS_C45_OPTS (R8 trainer; e.g. "-t 10" trials, "-w N"
  // windowing). Empty = trainer defaults (demo: pruned tree — measured
  // 40% in-sample error on the 400-case cap; see docs/TODO.md).
  const char* optsEnv = r8Path ? "AITETRIS_C45_OPTS" : "AITETRIS_C50_OPTS";
  std::vector<std::string> extraOpts;
  if (const char* opts = std::getenv(optsEnv))
  {
    std::istringstream ss(opts);
    std::string o;
    while (ss >> o)
      extraOpts.push_back(o);
  }
  std::vector<std::string> argvStore;
  argvStore.push_back(r8Path ? "c4.5" : "c5.0demo");
  argvStore.push_back("-f");
  argvStore.push_back(stem);
  for (auto& o : extraOpts)
    argvStore.push_back(o);
  std::vector<char*> argvVec;
  for (auto& s : argvStore)
    argvVec.push_back(const_cast<char*>(s.c_str()));
  argvVec.push_back(nullptr);
  const std::string trainerPath = r8Path ? tools.c45trainer : tools.c50demo;
  int status = runCaptured(trainerPath, argvVec.data(), dir, captured);
  runlog("trainer opts: [%s]", std::getenv(optsEnv) ? std::getenv(optsEnv) : "");

  std::string logPath = dir + "/" + stem + ".train.log";
  writeFile(logPath, captured);
  writeFile(dir + "/rules.txt", captured);
  res.logPath = logPath;

  std::string treePath = dir + "/" + stem + ".tree";
  if (status == 0 && fileExists(treePath))
  {
    // c5.0demo leaves an intermediate .tmp behind; remove on success.
    unlink((dir + "/" + stem + ".tmp").c_str());
    res.ok = true;
  }
  else
  {
    res.err = res.trainer + " exit " + std::to_string(status) + " (see " + logPath + ")";
  }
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

Predictor::Predictor(const C50Tools& tools, const std::string& dir, const std::string& stem)
{
  // Attribute names come from the generated .names file (single source
  // of truth): skip comment lines, then the first content line is the
  // class-value list, the rest are "name: values" attribute lines.
  // Discrete value lists are kept for out-of-domain clamping (valueFor).
  {
    std::ifstream in(dir + "/" + stem + ".names");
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

  // Backend selection: the .tree format on disk decides. The C4.5 R8
  // trainer writes a binary tree whose first byte is '\n' (OutTree);
  // the C5.0 demo writes a text tree starting with 'id='. Auto-detect
  // picks the matching reader; AITETRIS_C50_BACKEND=pty forces the
  // legacy pty-driven `predict` subprocess path (needs a See5 tree),
  // =c45 forces the native reader.
  const char* be = getenv("AITETRIS_C50_BACKEND");
  usePty_ = (be != nullptr && std::string(be) == "pty");
  useC45_ = (be != nullptr && std::string(be) == "c45") ||
            firstByteIs(dir + "/" + stem + ".tree", '\n');

  if (useC45_)
  {
    if (!c45_.load(dir, stem))
      markDead("c4.5 model load failed");
    return;
  }

  if (!usePty_)
  {
    if (!inproc_.load(dir, stem))
      markDead("in-proc model load failed");
    return;
  }

  if (tools.predict.empty()) return;

  int master = -1, slave = -1;
  if (openpty(&master, &slave, nullptr, nullptr, nullptr) != 0) return;
  pid_t pid = fork();
  if (pid < 0)
  {
    close(master);
    close(slave);
    return;
  }
  if (pid == 0)
  {
    // Child: make the pty our controlling terminal, then exec predict.
    if (login_tty(slave) != 0) _exit(127);
    if (chdir(dir.c_str()) != 0) _exit(127);
    char* argv[] = {const_cast<char*>("predict"),
                    const_cast<char*>("-f"),
                    const_cast<char*>(stem.c_str()),
                    nullptr};
    execv(tools.predict.c_str(), argv);
    _exit(127);
  }

  close(slave);
  master_ = master;
  pid_ = pid;

  // Echo is a property of the shared line discipline; turn it off so our
  // written values don't pollute the read buffer.
  struct termios tio;
  if (tcgetattr(master_, &tio) == 0)
  {
    tio.c_lflag &= static_cast<tcflag_t>(~ECHO);
    tcsetattr(master_, TCSANOW, &tio);
  }
}

Predictor::~Predictor()
{
  if (pid_ > 0)
  {
    kill(pid_, SIGKILL);
    int status;
    waitpid(pid_, &status, 0);
  }
  pid_ = -1;
  if (master_ >= 0) close(master_);
  master_ = -1;
}

void Predictor::markDead(const char* why)
{
  if (getenv("AITETRIS_AUTOPLAY_TRACE"))
    std::fprintf(stderr, "predictor: dead (%s)\n", why);
  if (!usePty_)
  {
    if (useC45_) c45_.release();
    else inproc_.release();  // idempotent; inert from here on
    return;
  }
  if (pid_ > 0)
  {
    kill(pid_, SIGKILL);
    int status;
    waitpid(pid_, &status, 0);
  }
  pid_ = -1;
  if (master_ >= 0) close(master_);
  master_ = -1;
  buf_.clear();
}

std::string Predictor::classify(const FeatureRow& row)
{
  if (!usePty_)
  {
    // In-process backend: build the case line in .names attribute order.
    if (useC45_) 
    {
      if (!c45_.loaded()) return "";
    }
    else if (!inproc_.loaded()) return "";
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
    return useC45_ ? c45_.classify(vals) : inproc_.classify(vals);
  }

  if (pid_ <= 0 || master_ < 0) return "";

  // Child died on its own?
  int status;
  if (waitpid(pid_, &status, WNOHANG) == pid_)
  {
    markDead("child exited");
    return "";
  }

  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (std::chrono::steady_clock::now() < deadline)
  {
    struct pollfd pfd;
    pfd.fd = master_;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int pr = poll(&pfd, 1, 20);
    if (pr < 0)
    {
      markDead("poll error");
      return "";
    }
    if (pr > 0)
    {
      char tmp[4096];
      ssize_t n = read(master_, tmp, sizeof(tmp));
      if (n <= 0)
      {
        int st = 0;
        if (waitpid(pid_, &st, WNOHANG) == pid_ &&
            getenv("AITETRIS_AUTOPLAY_TRACE"))
        {
          if (WIFSIGNALED(st))
            std::fprintf(stderr, "predictor: child killed by signal %d\n",
                         WTERMSIG(st));
          else if (WIFEXITED(st))
            std::fprintf(stderr, "predictor: child exit code %d\n",
                         WEXITSTATUS(st));
        }
        markDead("pty EIO");  // EIO: the pty slave is gone
        return "";
      }
      buf_.append(tmp, static_cast<size_t>(n));
    }

    // Answer prompts until the case completes. Prompts arrive one at a
    // time (predict blocks on stdin after each), so an attribute prompt
    // is always at the buffer end when pending.
    bool progressed = true;
    while (progressed)
    {
      progressed = false;

      // Attribute prompt "<name>: " at buffer end?
      for (const auto& a : attrs_)
      {
        std::string prompt = a + ": ";
        if (buf_.size() >= prompt.size() &&
            memcmp(buf_.data() + buf_.size() - prompt.size(),
                   prompt.data(), prompt.size()) == 0)
        {
          std::string value = valueFor(a, row);
          if (value.empty())
          {
            markDead("unmodeled attribute");  // tree asks for something we don't model
            return "";
          }
          value += '\n';
          ssize_t w = write(master_, value.data(), value.size());
          if (w < 0)
          {
            markDead("write error");
            return "";
          }
          buf_.clear();  // prompt consumed
          progressed = true;
          break;
        }
      }

      // Retry prompt -> case complete. Keep any bytes that arrived after
      // the prompt (next case's first prompt may already be in the
      // buffer); they belong to the next classify() call.
      if (!progressed)
      {
        size_t pos = buf_.find("Retry, new case or quit");
        if (pos != std::string::npos)
        {
          size_t tail = buf_.find("[r,n,q]: ", pos);
          if (tail != std::string::npos)
          {
            std::string cls;
            size_t arrow = buf_.find("->");
            if (arrow != std::string::npos)
            {
              size_t p = arrow + 2;
              while (p < buf_.size() &&
                     (buf_[p] == ' ' || buf_[p] == '\t' || buf_[p] == '\r' ||
                      buf_[p] == '\n'))
                p++;
              size_t s = p;
              while (p < buf_.size() && buf_[p] != ' ' && buf_[p] != '\t' &&
                     buf_[p] != '\r' && buf_[p] != '\n')
                p++;
              cls = buf_.substr(s, p - s);
            }
            buf_.erase(0, tail + 9);  // consume through "[r,n,q]: "
            if (write(master_, "n\n", 2) < 0)
            {
              markDead("retry write failed");
              return "";
            }
            return cls;
          }
        }
      }
    }
  }

  markDead("5s stall");  // stalled
  return "";
}

}  // namespace tetris