// ui.h — ncurses UI entry point (the only header-free-of-ncurses contract:
// ui.cpp is the ONLY file that includes ncurses).
#ifndef TETRIS_UI_H
#define TETRIS_UI_H

namespace tetris
{

class Game;

// Run the interactive play loop until the player quits.
void runPlayLoop(Game& game);

// GB-style startup shell: mode-select menu -> level picker -> game.
// Default entry point for a bare `aitetris` invocation.
void runShell();

}  // namespace tetris

#endif  // TETRIS_UI_H