// runlog.cpp — per-run logging (see runlog.h).
#include "runlog.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#include <ctime>

namespace tetris
{

static std::string g_path;
static std::FILE* g_f = nullptr;
static std::string g_tag = "unnamed";

// mkdir -p for one path (the two levels we need: ~/.aitetris and .../logs).
static void mkdirP(const std::string& path)
{
  std::string acc;
  size_t i = 0;
  if (!path.empty() && path[0] == '/')
    acc = "/";
  while (i < path.size())
  {
    size_t slash = path.find('/', i);
    if (slash == std::string::npos)
      slash = path.size();
    if (slash > i)
    {
      acc += path.substr(i, slash - i);
      ::mkdir(acc.c_str(), 0755);  // EEXIST ignored on purpose
    }

    if (slash < path.size())
      acc += "/";
    i = slash + 1;
  }
}

static std::string logDir()
{
  if (const char* env = std::getenv("AITETRIS_LOG_DIR"))
    return std::string(env);
  const char* home = std::getenv("HOME");
  if (home == nullptr || *home == '\0')
    return std::string();
  return std::string(home) + "/.aitetris/logs";
}

static void openLog()
{
  if (g_f != nullptr)
    return;
  const std::string dir = logDir();
  if (dir.empty())
    return;
  mkdirP(dir);
  struct timeval tv;
  ::gettimeofday(&tv, nullptr);
  struct tm tmv;
  ::localtime_r(&tv.tv_sec, &tmv);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tmv);
  g_path = dir + "/run-" + std::string(stamp) + "-" +
           std::to_string(static_cast<long>(::getpid())) + ".log";
  g_f = std::fopen(g_path.c_str(), "a");
  if (g_f == nullptr)
    return;
  std::fprintf(g_f, "runlog v1 tag=%s pid=%d start=%s", g_tag.c_str(),
               static_cast<int>(::getpid()), stamp);
  std::fputc('\n', g_f);
  std::fflush(g_f);
}

void runlogInit(const std::string& tag)
{
  g_tag = tag;
  openLog();
  runlog("init tag=%s", tag.c_str());
}

void runlog(const char* fmt, ...)
{
  if (g_f == nullptr)
    openLog();
  if (g_f == nullptr)
    return;  // logging must never fail the caller
  struct timeval tv;
  ::gettimeofday(&tv, nullptr);
  struct tm tmv;
  ::localtime_r(&tv.tv_sec, &tmv);
  std::fprintf(g_f, "%02d:%02d:%02d.%03d ", tmv.tm_hour, tmv.tm_min,
               tmv.tm_sec, static_cast<int>(tv.tv_usec / 1000));
  va_list ap;
  va_start(ap, fmt);
  std::vfprintf(g_f, fmt, ap);
  va_end(ap);
  std::fputc('\n', g_f);
  std::fflush(g_f);
}

const std::string& runlogPath()
{
  return g_path;
}

}  // namespace tetris