// ui.h — ncurses UI entry point (the only header-free-of-ncurses contract:
// ui.cpp is the ONLY file that includes ncurses).
#ifndef TETRIS_UI_H
#define TETRIS_UI_H

#include <string>

namespace tetris
{

class Game;

// Run the interactive play loop until the player quits.
void runPlayLoop(Game& game);

// retro startup shell: mode-select menu -> level picker -> game.
// Default entry point for a bare `aitetris` invocation.
void runShell();

// Training-record mode: normal play, but every locked piece appends a
// feature+label row to sessions/<name>/training.csv (SPEC §6).
void runTrainLoop(Game& game, const std::string& sessionName);

// Autoplay: batch-train from the session CSV, then drive the game
// autonomously. verbose (-v) dumps the rule set before play starts
// (tree backend only). searchActor=true selects the built-in perfect
// player (2-ply search over all placements). modelBackend selects the
// classifier seam: "tree" (C4.5, default) or "net" (hand-written MLP,
// docs/SPEC.md §11).
void runAutoplayLoop(Game& game, const std::string& sessionName,
                     bool verbose, bool searchActor = false,
                     const std::string& modelBackend = "tree");

}  // namespace tetris

#endif  // TETRIS_UI_H