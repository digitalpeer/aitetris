// main.cpp — command-line entry point and mode dispatch.
#include "game.h"
#include "ui.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace
{

// Parse the optional start-level argument; clamp to the GB A-TYPE range.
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

}  // namespace

int main(int argc, char** argv)
{
  if (argc >= 2 && std::strcmp(argv[1], "play") == 0)
  {
    int startLevel = 0;
    if (argc >= 3) startLevel = parseStartLevel(argv[2]);
    tetris::Game game(startLevel);
    tetris::runPlayLoop(game);
    return 0;
  }
  if (argc >= 2 && std::strcmp(argv[1], "menu") == 0)
  {
    tetris::runShell();
    return 0;
  }
  if (argc == 1)
  {
    // Bare launch: GB-style startup shell (WP7).
    tetris::runShell();
    return 0;
  }
  std::cerr << "usage: aitetris [menu]\n"
            << "       aitetris play [start-level 0-"
            << tetris::kMaxStartLevel << "]\n";
  return 1;
}
