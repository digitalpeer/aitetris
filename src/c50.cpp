// c50.cpp — see c50.h.
#include "c50.h"

#include "feature_rows.h"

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
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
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
bool isContinuousCol(const std::string& name)
{
  return name == "holes" || name == "bump";
}

int featureValue(const std::string& attr, const FeatureRow& row)
{
  if (attr == "piece") return row.piece;
  if (attr == "next") return row.next;
  if (attr == "holes") return row.holes;
  if (attr == "bump") return row.bump;
  if (attr.size() == 2 && attr[0] == 'h' && attr[1] >= '0' && attr[1] <= '9')
    return row.heights[attr[1] - '0'];
  return -1;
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

}  // namespace

bool findC50Tools(C50Tools& tools, std::string& err)
{
  std::vector<std::string> dirs;
  const char* env = getenv("AITETRIS_C50_DIR");
  if (env != nullptr && env[0] != '\0') dirs.push_back(env);
  std::string ed = exeDir();
  if (!ed.empty()) dirs.push_back(ed + "/c50/bin");
  const char* home = getenv("HOME");
  if (home != nullptr && home[0] != '\0')
    dirs.push_back(std::string(home) + "/.aitetris/c50/bin");

  for (const auto& d : dirs)
  {
    if (execBit(d + "/c5.0demo") && execBit(d + "/predict"))
    {
      tools.c50demo = d + "/c5.0demo";
      tools.predict = d + "/predict";
      return true;
    }
  }

  // PATH search as a last resort.
  const char* path = getenv("PATH");
  if (path != nullptr)
  {
    std::string entry;
    std::istringstream ss(path);
    while (std::getline(ss, entry, ':'))
    {
      if (entry.empty()) continue;
      if (execBit(entry + "/c5.0demo") && execBit(entry + "/predict"))
      {
        tools.c50demo = entry + "/c5.0demo";
        tools.predict = entry + "/predict";
        return true;
      }
    }
  }

  err = "C5.0 binaries not found (searched $AITETRIS_C50_DIR, " + ed +
        "/c50/bin, $HOME/.aitetris/c50/bin, $PATH). Extract "
        "contrib/C50Demo_linux.tgz with --strip-components=2 into "
        "$HOME/.aitetris/c50.";
  return false;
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
  if (tools.c50demo.empty())
  {
    res.err = "c5.0demo binary not found";
    return res;
  }

  // 1) Sample down to the demo cap (uniform, reproducible).
  std::vector<size_t> idx(rows.size());
  for (size_t i = 0; i < idx.size(); i++) idx[i] = i;
  if (idx.size() > static_cast<size_t>(kC50MaxCases))
  {
    std::mt19937 rng(kSampleSeed);
    std::shuffle(idx.begin(), idx.end(), rng);
    idx.resize(static_cast<size_t>(kC50MaxCases));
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
  //    columns with >= 2 distinct values are declared/serialized.
  std::vector<std::string> cols;
  std::vector<std::vector<int>> colValues;
  for (int c = 0; c < kFeatureColCount; c++)
  {
    std::vector<int> vals;
    for (size_t i : idx) vals.push_back(featureValue(kFeatureColNames[c], rows[i]));
    std::sort(vals.begin(), vals.end());
    vals.erase(std::unique(vals.begin(), vals.end()), vals.end());
    if (vals.size() >= 2)
    {
      cols.push_back(kFeatureColNames[c]);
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
      if (isContinuousCol(cols[c]))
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
      data << ',' << ohClass(row) << '\n';
    }
    writeFile(dataPath, data.str());
  }

  std::string captured;
  char* argv[] = {const_cast<char*>("c5.0demo"),
                  const_cast<char*>("-f"),
                  const_cast<char*>(stem.c_str()),
                  nullptr};
  int status = runCaptured(tools.c50demo, argv, dir, captured);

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
    res.err = "c5.0demo exit " + std::to_string(status) + " (see " + logPath + ")";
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
  return std::to_string(v);
}

Predictor::Predictor(const C50Tools& tools, const std::string& dir, const std::string& stem)
{
  if (tools.predict.empty()) return;

  // Attribute names come from the generated .names file (single source
  // of truth): skip comment lines, then the first content line is the
  // class-value list, the rest are "name: values" attribute lines.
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
      attrs_.push_back(trimSpace(t.substr(0, colon)));
    }
  }
  if (attrs_.empty()) return;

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

void Predictor::markDead()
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
  buf_.clear();
}

std::string Predictor::classify(const FeatureRow& row)
{
  if (pid_ <= 0 || master_ < 0) return "";

  // Child died on its own?
  int status;
  if (waitpid(pid_, &status, WNOHANG) == pid_)
  {
    markDead();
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
      markDead();
      return "";
    }
    if (pr > 0)
    {
      char tmp[4096];
      ssize_t n = read(master_, tmp, sizeof(tmp));
      if (n <= 0)
      {
        markDead();  // EIO: the pty slave is gone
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
            markDead();  // tree asks for something we don't model
            return "";
          }
          value += '\n';
          ssize_t w = write(master_, value.data(), value.size());
          if (w < 0)
          {
            markDead();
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
              markDead();
              return "";
            }
            return cls;
          }
        }
      }
    }
  }

  markDead();  // stalled
  return "";
}

}  // namespace tetris