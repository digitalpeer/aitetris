// main.cpp — command-line entry point and mode dispatch.
#include "c45.h"
#include "feature_rows.h"
#include "game.h"
#include "net_model.h"
#include "runlog.h"
#include "session.h"
#include "train_history.h"
#include "ui.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

namespace
{

// Calibration bookkeeping (src/train_history.h): record a successful
// CLI retrain so future runs can predict training time. Best effort —
// recordTrainHistory() no-ops silently when the history file is unusable.
void recordCliTrain(const std::chrono::steady_clock::time_point& t0,
                    const char* backend, size_t rows, long long epochs,
                    long long hidden)
{
  tetris::TrainHistoryRec rec;
  rec.backend = backend;
  rec.rows = static_cast<long long>(rows);
  rec.epochs = epochs;
  rec.hidden = hidden;
  const char* ompEnv = std::getenv("OMP_NUM_THREADS");
  rec.threads = (ompEnv != nullptr) ? std::atoi(ompEnv) : 0;
  rec.ms = static_cast<long long>(std::chrono::duration<double, std::milli>(
                                      std::chrono::steady_clock::now() - t0)
                                      .count());
  tetris::recordTrainHistory(rec);
}

// Parse the optional start-level argument; clamp to the supported start-level range.
int parseStartLevel(const char* text)
{
  char* end = nullptr;
  long value = std::strtol(text, &end, 10);
  if (end == text || *end != '\0')
  {
    std::cerr << "error: start level must be an integer 0-"
              << tetris::kMaxStartLevel << "\n";
    std::exit(1);
  }

  return tetris::clampStartLevel(static_cast<int>(value));
}

// --session NAME from the argument list (empty when absent).
std::string extractSessionArg(int argc, char** argv, int from)
{
  for (int i = from; i < argc; i++)
  {
    if (std::strcmp(argv[i], "--session") == 0 && i + 1 < argc)
      return argv[++i];
  }

  return "";
}

// Resolve the session name for train/autoplay: --session flag, then the
// active set (sessions/active), then "default". Validates the name.
std::string resolveSession(int argc, char** argv, int from)
{
  std::string name = extractSessionArg(argc, argv, from);
  if (name.empty())
    name = tetris::activeSessionName();
  if (name.empty())
    name = "default";
  if (!tetris::isValidSessionName(name))
  {
    std::cerr << "error: invalid session name '" << name << "'\n";
    std::exit(1);
  }

  return name;
}

// Autoplay needs a session that actually carries training data. A missing
// or empty session would otherwise run with a null predictor and silently
// drop every piece at spawn (user report 2026-12-26); error out instead.
// Train mode deliberately keeps accepting new names (that is how sessions
// are created), so this guard is autoplay-only.
void requireTrainingRows(const std::string& name)
{
  std::ifstream in(tetris::trainingCsvPath(name), std::ios::binary);
  if (!in)
  {
    std::cerr << "error: session '" << name
              << "' does not exist; see 'session list' or create it with"
              << " 'train --session " << name << "'\n";
    std::exit(1);
  }

  in.seekg(0, std::ios::end);
  if (in.tellg() == 0)
  {
    std::cerr << "error: session '" << name << "' has no training rows\n";
    std::exit(1);
  }
}

// First non-flag argument (the --session value and its flag are skipped);
// nullptr when there is none.
char* firstPositional(int argc, char** argv, int from)
{
  for (int i = from; i < argc; i++)
  {
    if (std::strcmp(argv[i], "--session") == 0)
    {
      i++;  // skip the value
      continue;
    }

    if (argv[i][0] == '-')
      continue;
    return argv[i];
  }

  return nullptr;
}

void usage()
{
  std::cerr
      << "usage: aitetris [menu]\n"
      << "       aitetris play [start-level 0-" << tetris::kMaxStartLevel << "]\n"
      << "       aitetris train [--session NAME] [start-level 0-"
      << tetris::kMaxStartLevel << "]\n"
      << "       aitetris autoplay [--session NAME] [-v] [--seed N] "
      << "[start-level 0-" << tetris::kMaxStartLevel << "] "
      << "[--policy search|tree|net | --actor tree|search --model tree|net]\n"
      << "       aitetris session new|use|list|delete|retrain ... "
      << "[retrain NAME --model tree|net]\n"
      << "\nstart-level is clamped to 0-" << tetris::kMaxStartLevel << ".\n"
      << "--policy picks the autoplay actor in one flag: search = built-in\n"
      << "perfect player (needs no session or model), tree = C4.5 policy,\n"
      << "net = MLP policy. --actor/--model are accepted aliases; --model\n"
      << "selects the learned actor's weight source (so it only applies to\n"
      << "a learned actor), and session retrain uses --model to pick the\n"
      << "trainer instead.\n"
      << "\nsound is off by default; --sound (or -s) enables it, and the\n"
      << "'s' key toggles sound during play.\n";
}

}  // namespace

int main(int argc, char** argv)
{
  tetris::runlogInit("aitetris");
  {
    std::string args;
    for (int i = 1; i < argc; i++)
    {
      args += argv[i];
      if (i + 1 < argc)
        args += " ";
    }

    tetris::runlog("argv: %s", args.c_str());
  }

  // --sound / -s anywhere on the command line opts into sound for this
  // run (user rule 2026-12-26: sound is off by default). Implemented
  // as AITETRIS_SOUND=1 so every mode that calls audio::initFromEnv()
  // picks it up; the in-game 's' key can still toggle at runtime.
  for (int i = 1; i < argc; i++)
    if (std::strcmp(argv[i], "--sound") == 0 ||
        std::strcmp(argv[i], "-s") == 0)
    {
      setenv("AITETRIS_SOUND", "1", 1);
      break;
    }

  if (argc >= 2 && std::strcmp(argv[1], "play") == 0)
  {
    int startLevel = 0;
    char* pos = firstPositional(argc, argv, 2);
    if (pos != nullptr)
      startLevel = parseStartLevel(pos);
    tetris::Game game(startLevel);
    tetris::runPlayLoop(game);
    return 0;
  }

  if (argc >= 2 && std::strcmp(argv[1], "menu") == 0)
  {
    tetris::runShell();
    return 0;
  }

  if (argc >= 2 && std::strcmp(argv[1], "train") == 0)
  {
    std::string session = resolveSession(argc, argv, 2);
    int startLevel = 0;
    char* pos = firstPositional(argc, argv, 2);
    if (pos != nullptr) startLevel = parseStartLevel(pos);
    tetris::Game game(startLevel);
    tetris::runTrainLoop(game, session);
    return 0;
  }

  if (argc >= 2 && std::strcmp(argv[1], "autoplay") == 0)
  {
    bool searchActor = false;
    bool verbose = false;
    std::string modelBackend = "tree";  // "tree" | "net"
    int startLevel = 0;
    unsigned seed = 0;
    bool haveSeed = false;
    for (int i = 2; i < argc; i++)
    {
      if (std::strcmp(argv[i], "--policy") == 0 && i + 1 < argc)
      {
        // Unified one-flag actor selector; --actor/--model remain as
        // aliases. Flags parse left-to-right, so the last one wins.
        const std::string p = argv[++i];
        if (p == "search")
          searchActor = true;
        else if (p == "tree")
        {
          searchActor = false;
          modelBackend = "tree";
        }
        else if (p == "net")
        {
          searchActor = false;
          modelBackend = "net";
        }
        else
        {
          std::cerr << "error: --policy must be 'search', 'tree', or 'net'\n";
          return 1;
        }

        continue;
      }

      if (std::strcmp(argv[i], "--actor") == 0 && i + 1 < argc)
      {
        const std::string a = argv[++i];
        if (a == "search")
          searchActor = true;
        else if (a == "tree")
          searchActor = false;
        else
        {
          std::cerr << "error: --actor must be 'tree' or 'search'\n";
          return 1;
        }

        continue;
      }

      if (std::strcmp(argv[i], "--model") == 0 && i + 1 < argc)
      {
        const std::string m = argv[++i];
        if (m == "tree" || m == "net")
          modelBackend = m;
        else
        {
          std::cerr << "error: --model must be 'tree' or 'net'\n";
          return 1;
        }

        continue;
      }

      if (std::strcmp(argv[i], "--session") == 0)
      {
        i++;
        continue;
      }

      if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
      {
        seed = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        haveSeed = true;
        continue;
      }

      if (std::strcmp(argv[i], "-v") == 0)
      {
        verbose = true;
        continue;
      }

      if (std::strcmp(argv[i], "--sound") == 0 ||
          std::strcmp(argv[i], "-s") == 0)
        continue;  // sound flag: handled globally in main()

      startLevel = parseStartLevel(argv[i]);
    }

    // The search actor (built-in perfect player) needs no session/model.
    std::string session =
        searchActor ? std::string() : resolveSession(argc, argv, 2);
    if (!searchActor)
      requireTrainingRows(session);
    tetris::runlog("autoplay session=%s level=%d seed=%u verbose=%d "
                   "actor=%s model=%s",
                   session.c_str(), startLevel, haveSeed ? seed : 0u,
                   verbose ? 1 : 0, searchActor ? "search" : "model",
                   searchActor ? "-" : modelBackend.c_str());
    tetris::Game game = haveSeed ? tetris::Game(startLevel, seed)
                                 : tetris::Game(startLevel);
    tetris::runAutoplayLoop(game, session, verbose, searchActor,
                            modelBackend);
    return 0;
  }

  if (argc >= 3 && std::strcmp(argv[1], "session") == 0)
  {
    const std::string sub = argv[2];
    if (sub == "new" && argc >= 4)
    {
      const std::string name = argv[3];
      if (!tetris::isValidSessionName(name))
      {
        std::cerr << "error: invalid session name '" << name << "'\n";
        return 1;
      }

      tetris::ensureSession(name);
      tetris::setActiveSession(name);
      std::cout << "session '" << name << "' created and active\n";
      return 0;
    }

    if (sub == "use" && argc >= 4)
    {
      const std::string name = argv[3];
      if (!tetris::isValidSessionName(name))
      {
        std::cerr << "error: invalid session name '" << name << "'\n";
        return 1;
      }

      if (!tetris::sessionExists(name))
      {
        std::cerr << "error: no such session '" << name << "'\n";
        return 1;
      }

      tetris::setActiveSession(name);
      std::cout << "active session: " << name << "\n";
      return 0;
    }

    if (sub == "list")
    {
      const auto infos = tetris::listSessions();
      if (infos.empty())
      {
        std::cout << "(no sessions)\n";
        return 0;
      }

      // Table with column headers; the name column is sized to the
      // longest session name so everything lines up. Top scores are keyed
      // by autoplay policy (user request 2026-12-29: a single "top"
      // column conflated the tree and net actors); the top-search column
      // appears only when some session has a search-actor top recorded.
      size_t nameW = 4; // header word "name"
      bool showSearch = false;
      for (const auto& info : infos)
      {
        if (info.name.size() > nameW)
          nameW = info.name.size();
        if (info.topScores.search >= 0)
          showSearch = true;
      }

      auto fmtTop = [](long long v, char* buf, std::size_t n) {
        if (v >= 0)
          std::snprintf(buf, n, "%lld", v);
        else
          std::snprintf(buf, n, "-");
      };

      if (showSearch)
        std::printf("%-2s %-*s %10s %10s %10s %10s %8s %5s  %s\n", "",
                    static_cast<int>(nameW), "name", "rows", "top-tree",
                    "top-net", "top-search", "lines/pc", "model", "modified");
      else
        std::printf("%-2s %-*s %10s %10s %10s %8s %5s  %s\n", "",
                    static_cast<int>(nameW), "name", "rows", "top-tree",
                    "top-net", "lines/pc", "model", "modified");
      for (const auto& info : infos)
      {
        char tree[32], net[32], search[32];
        fmtTop(info.topScores.tree, tree, sizeof(tree));
        fmtTop(info.topScores.net, net, sizeof(net));
        fmtTop(info.topScores.search, search, sizeof(search));
        char eff[32];
        if (info.rows > 0)
          std::snprintf(eff, sizeof(eff), "%8.3f", info.linesPerPiece);
        else
          std::snprintf(eff, sizeof(eff), "%8s", "-");
        const char* model =
            info.modelType.empty() ? "-" : info.modelType.c_str();
        if (showSearch)
          std::printf("%-2s %-*s %10zu %10s %10s %10s %s %7s  %s\n",
                      info.active ? "*" : "", static_cast<int>(nameW),
                      info.name.c_str(), info.rows, tree, net, search, eff,
                      model, info.lastModified.c_str());
        else
          std::printf("%-2s %-*s %10zu %10s %10s %s %7s  %s\n",
                      info.active ? "*" : "", static_cast<int>(nameW),
                      info.name.c_str(), info.rows, tree, net, eff,
                      model, info.lastModified.c_str());
      }

      return 0;
    }

    if (sub == "delete" && argc >= 4)
    {
      bool force = false;
      for (int i = 4; i < argc; i++)
        if (std::strcmp(argv[i], "--force") == 0)
          force = true;
      std::string err;
      if (!tetris::deleteSession(argv[3], force, err))
      {
        std::cerr << "error: " << err << "\n";
        return 1;
      }

      std::cout << "session '" << argv[3] << "' deleted\n";
      if (tetris::activeSessionName() == argv[3])
        tetris::setActiveSession("");
      return 0;
    }

    if (sub == "retrain" && argc >= 4)
    {
      const std::string name = argv[3];
      if (!tetris::isValidSessionName(name))
      {
        std::cerr << "error: invalid session name '" << name << "'\n";
        return 1;
      }

      // Optional backend selector (docs/SPEC.md §11): --model net trains
      // the MLP in-process; --model tree (default) uses the C4.5 tools.
      std::string modelBackend = "tree";
      for (int i = 4; i < argc; i++)
      {
        if (std::strcmp(argv[i], "--model") == 0 && i + 1 < argc)
        {
          const std::string m = argv[++i];
          if (m == "tree" || m == "net")
            modelBackend = m;
          else
          {
            std::cerr << "error: --model must be 'tree' or 'net'\n";
            return 1;
          }
        }
      }

      const auto rows = tetris::loadTrainingRows(name);
      const auto trainT0 = std::chrono::steady_clock::now();
      if (modelBackend == "net")
      {
        const tetris::NetTrainOptions opts =
            tetris::netOptionsForSession(name);
        const tetris::NetTrainResult res =
            tetris::trainNet(rows, tetris::sessionDir(name), "model", opts);
        if (res.ok)
          recordCliTrain(trainT0, "net", rows.size(), res.epochsDone,
                         opts.hidden);
        std::cout << (res.ok ? "trained: " : "FAILED: ") << res.rowsIn
                  << " rows (backend=net); log: " << res.logPath
                  << (res.ok ? "" : "; " + res.err) << "\n";
        return res.ok ? 0 : 1;
      }

      tetris::C45Tools tools;
      std::string err;
      if (!tetris::findC45Tools(tools, err))
      {
        std::cerr << "error: " << err << "\n";
        return 1;
      }

      const tetris::TrainResult res =
          tetris::trainC45(tools, rows, tetris::sessionDir(name), "model");
      if (res.ok)
        recordCliTrain(trainT0, "c45", rows.size(), 0, 0);
      std::cout << (res.ok ? "trained: " : "FAILED: ") << res.rowsIn
                << " rows, " << res.casesUsed << " cases; log: " << res.logPath
                << (res.ok ? "" : "; " + res.err) << "\n";
      return res.ok ? 0 : 1;
    }

    std::cerr << "usage: aitetris session new <name>\n"
              << "       aitetris session use <name>\n"
              << "       aitetris session list\n"
              << "       aitetris session delete <name> [--force]\n"
              << "       aitetris session retrain <name>\n";
    return 1;
  }

  if (argc == 1)
  {
    // Bare launch: retro startup shell (WP7).
    tetris::runShell();
    return 0;
  }

  usage();
  return 1;
}