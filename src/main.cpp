// main.cpp — command-line entry point and mode dispatch.
#include "game.h"
#include "ui.h"

#include <cstring>
#include <iostream>

int main(int argc, char** argv) {
  if (argc == 2 && std::strcmp(argv[1], "play") == 0) {
    tetris::Game game;
    tetris::runPlayLoop(game);
    return 0;
  }
  std::cerr << "usage: aitetris play\n";
  return 1;
}