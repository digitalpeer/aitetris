// game.h — pure game logic for AITetris (no I/O, no ncurses).
//
// classic rules per docs/SPEC.md §3: 10x18 board, all 7
// tetrominoes, classic gravity frame table, classic scoring, score clamp 999999.
#ifndef TETRIS_GAME_H
#define TETRIS_GAME_H

#include <functional>
#include <random>
#include <vector>

namespace tetris
{

constexpr int kBoardWidth = 10;
constexpr int kBoardHeight = 18;
constexpr int kPieceCount = 7;
constexpr int kMaxLevel = 20;
constexpr int kMaxStartLevel = 9;  // player picks 0..9.
constexpr long kScoreCap = 999999;
// line-clear flash: completed rows blink for this many engine frames
// (~59.73 fps) before they actually clear. The game is paused meanwhile.
constexpr int kFlashFrames = 12;

// Clamp a player-chosen start level to the supported start-level range 0..9.
inline int clampStartLevel(int level)
{
  if (level < 0) return 0;
  if (level > kMaxStartLevel) return kMaxStartLevel;
  return level;
}

// gravity table: frames per row of fall at 59.73 fps, levels 0..20.
// Source: tetris.wiki ROM table (SPEC §3).
extern const int kGravityFrames[kMaxLevel + 1];

enum PieceType
{
  PieceI = 0,
  PieceO,
  PieceT,
  PieceS,
  PieceZ,
  PieceJ,
  PieceL
};

// Cells of a piece at a given rotation: out[c] = {x, y} in box coords.
void pieceCells(int piece, int rotation, int out[4][2]);

class Game
{
 public:
  explicit Game(int startLevel = 0);
  // Deterministic-rng construction (tests/tools): the rng is seeded
  // before the first piece is drawn, so the whole piece sequence is
  // reproducible. The one-arg form seeds from random_device (gameplay).
  Game(int startLevel, unsigned seed);

  // Deterministic RNG for unit tests.
  void setSeed(unsigned seed);

  bool moveLeft();
  bool moveRight();
  bool rotateCW();
  bool rotateCCW();
  // Soft drop one row (+1 score per row, classic rule). Locks the piece on landing.
  bool softDrop();
  // Advance gravity by one frame (call once per frame, ~59.73 Hz).
  void tick();

  bool isGameOver() const
  {
    return gameOver_;
  }

  // line-clear flash: completed rows blink before they clear.
  // True while a flash pause is active (no active piece, input ignored).
  bool flashing() const
  {
    return flashPending_;
  }

  bool rowFlashing(int row) const
  {
    for (int i = 0; i < flashCount_; i++)
      if (flashRows_[i] == row)
        return true;
    return false;
  }

  int cellAt(int row, int col) const
  {
    return board_[row][col];
  }

  int score() const
  {
    return score_;
  }

  int lines() const
  {
    return lines_;
  }

  int level() const
  {
    return level_;
  }

  int currentPiece() const
  {
    return currentPiece_;
  }

  int nextPiece() const
  {
    return nextPiece_;
  }

  int currentCol() const
  {
    return currentCol_;
  }

  int currentRow() const
  {
    return currentRow_;
  }

  int currentRotation() const
  {
    return currentRotation_;
  }

  int startLevel() const
  {
    return startLevel_;
  }

  // Training mode pins the level (user request 2026-12-27): with
  // auto-level off, line clears never speed the game up; the player
  // moves levels manually with changeLevel().
  void setAutoLevel(bool on)
  {
    autoLevel_ = on;
  }

  // Move the level by delta, clamped to 0..kMaxLevel. Also moves
  // startLevel_ so the restart path (`game = Game(startLevel())`)
  // keeps the manually chosen level.
  void changeLevel(int delta);

  // Training observers (WP4): set by the session recorder; invoked
  // synchronously from spawnPiece()/lockPiece(). Game logic itself stays
  // I/O-free — callbacks are owned by the recording layer. Empty by
  // default. NOTE: move-assignment of Game (restart path `game = Game(...)`)
  // clears them; re-attach after every restart.
  std::function<void(const Game&)> onSpawn;
  std::function<void(int piece, int col, int rotation, int rowsCleared)> onLock;

  // Test hooks: direct board/piece setup for unit tests.
  void debugSetCell(int row, int col, int value)
  {
    board_[row][col] = value;
  }

  void debugSetCurrent(int piece, int col, int row, int rotation);

  // Train-mode undo (user request 2026-12-25): while enabled, every
  // locked piece pushes a state snapshot (board, active piece, next
  // piece, score/lines/level) taken before the board is written. The
  // stack is unbounded (user request 2026-12-27: undo to any point in
  // the session). The UI enables this in train mode only and pairs each
  // successful popUndo() with removing the session's last training row,
  // so an undone placement never enters the dataset — including across
  // game over, where 'u' rewinds into the lost game.
  void setUndoEnabled(bool enabled);
  bool canUndo() const;
  bool popUndo();
  void clearUndo();

 private:
  void spawnPiece();
  void lockPiece();
  void clearFullRows();
  void pushUndo();
  bool fits(int piece, int col, int row, int rotation) const;
  bool tryMove(int dCol, int dRow);
  bool tryRotate(int direction);
  void addScore(int points);
  void updateLevel();
  int randomPiece();

  int board_[kBoardHeight][kBoardWidth];
  int currentPiece_;
  int currentCol_;
  int currentRow_;
  int currentRotation_;
  int nextPiece_;
  int score_;
  int lines_;
  int startLevel_;
  int level_;
  bool autoLevel_ = true;
  int frameCounter_;
  bool gameOver_;
  bool flashPending_;
  int flashTimer_;
  int flashRows_[4];
  int flashCount_;
  std::mt19937 rng_;

  // Train-mode undo (see setUndoEnabled).
  struct UndoState
  {
    int board[kBoardHeight][kBoardWidth];
    int piece, col, row, rotation;
    int nextPiece;
    int score, lines, level;
  };

  std::vector<UndoState> undoStack_;
  bool undoEnabled_ = false;
};

}  // namespace tetris

#endif  // TETRIS_GAME_H