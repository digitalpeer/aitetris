// game.cpp — pure game logic implementation (no I/O).
#include "game.h"

namespace tetris
{

// classic gravity: frames per row of fall at 59.73 fps, levels 0..20 (SPEC §3).
const int kGravityFrames[kMaxLevel + 1] = {
    53, 49, 45, 41, 37, 33, 28, 22, 17, 11,
    10, 9, 8, 7, 6, 6, 5, 5, 4, 4, 3};

namespace
{

// classic scoring table: points for clearing 0..4 lines, times (level+1).
const int kLinePoints[5] = {0, 40, 100, 300, 1200};

// Bounding-box size per piece (I is 4x4, O is 2x2, the rest 3x3).
const int kBoxSize[kPieceCount] = {4, 2, 3, 3, 3, 3, 3};

// Base cells (rotation 0) in box coords: {x, y}.
const int kBaseCells[kPieceCount][4][2] = {
    {{0, 1}, {1, 1}, {2, 1}, {3, 1}},  // I
    {{0, 0}, {1, 0}, {0, 1}, {1, 1}},  // O
    {{1, 0}, {0, 1}, {1, 1}, {2, 1}},  // T
    {{1, 0}, {2, 0}, {0, 1}, {1, 1}},  // S
    {{0, 0}, {1, 0}, {1, 1}, {2, 1}},  // Z
    {{0, 0}, {0, 1}, {1, 1}, {2, 1}},  // J
    {{2, 0}, {0, 1}, {1, 1}, {2, 1}},  // L
};

// [piece][rotation][cell] = {x, y}; built once on first use.
int gRotCells[kPieceCount][4][4][2];
bool gRotReady = false;

// Rotate a cell clockwise within an n x n box: (x, y) -> (n-1-y, x).
void buildRotationTable()
{
  for (int p = 0; p < kPieceCount; p++)
  {
    int n = kBoxSize[p];
    for (int r = 0; r < 4; r++)
    {
      for (int c = 0; c < 4; c++)
      {
        int x = kBaseCells[p][c][0];
        int y = kBaseCells[p][c][1];
        for (int i = 0; i < r; i++)
        {
          int nx = n - 1 - y;
          y = x;
          x = nx;
        }

        gRotCells[p][r][c][0] = x;
        gRotCells[p][r][c][1] = y;
      }
    }
  }

  gRotReady = true;
}

}  // namespace

void pieceCells(int piece, int rotation, int out[4][2])
{
  if (!gRotReady) buildRotationTable();
  for (int c = 0; c < 4; c++)
  {
    out[c][0] = gRotCells[piece][rotation][c][0];
    out[c][1] = gRotCells[piece][rotation][c][1];
  }
}

Game::Game(int startLevel) : Game(startLevel, std::random_device{}())
{
}

Game::Game(int startLevel, unsigned seed)
    : currentPiece_(PieceI),
      currentCol_(0),
      currentRow_(0),
      currentRotation_(0),
      nextPiece_(PieceI),
      score_(0),
      lines_(0),
      startLevel_(clampStartLevel(startLevel)),
      level_(clampStartLevel(startLevel)),
      autoLevel_(true),
      frameCounter_(0),
      gameOver_(false),
      flashPending_(false),
      flashTimer_(0),
      flashCount_(0),
      rng_(seed)
{
  for (int y = 0; y < kBoardHeight; y++)
    for (int x = 0; x < kBoardWidth; x++) board_[y][x] = 0;
  if (!gRotReady) buildRotationTable();
  spawnPiece();
}

void Game::setSeed(unsigned seed)
{
  rng_.seed(seed);
}

void Game::debugSetCurrent(int piece, int col, int row, int rotation)
{
  currentPiece_ = piece;
  currentCol_ = col;
  currentRow_ = row;
  currentRotation_ = rotation;
}

bool Game::fits(int piece, int col, int row, int rotation) const {
  int cells[4][2];
  pieceCells(piece, rotation, cells);
  for (int c = 0; c < 4; c++)
  {
    int bx = col + cells[c][0];
    int by = row + cells[c][1];
    if (bx < 0 || bx >= kBoardWidth || by < 0 || by >= kBoardHeight)
      return false;
    if (board_[by][bx] != 0) return false;
  }

  return true;
}

bool Game::tryMove(int dCol, int dRow)
{
  if (gameOver_ || flashPending_) return false;
  if (!fits(currentPiece_, currentCol_ + dCol, currentRow_ + dRow,
             currentRotation_))
    return false;
  currentCol_ += dCol;
  currentRow_ += dRow;
  return true;
}

bool Game::tryRotate(int direction)
{
  if (gameOver_ || flashPending_) return false;
  int rot = (currentRotation_ + direction + 4) % 4;
  if (!fits(currentPiece_, currentCol_, currentRow_, rot)) return false;
  currentRotation_ = rot;
  return true;
}

bool Game::moveLeft()
{
  return tryMove(-1, 0);
}

bool Game::moveRight()
{
  return tryMove(1, 0);
}

bool Game::rotateCW()
{
  return tryRotate(1);
}

bool Game::rotateCCW()
{
  return tryRotate(-1);
}

bool Game::softDrop()
{
  if (gameOver_ || flashPending_) return false;
  if (tryMove(0, 1))
  {
    addScore(1);  // classic rule: 1 point per soft-dropped row.
    return true;
  }

  lockPiece();
  return false;
}

void Game::tick()
{
  if (gameOver_) return;
  if (flashPending_)
  {
    // flash pause: count down, then clear the completed rows.
    if (--flashTimer_ <= 0)
    {
      flashPending_ = false;
      clearFullRows();
    }

    return;
  }

  frameCounter_++;
  if (frameCounter_ < kGravityFrames[level_]) return;
  frameCounter_ = 0;
  if (!tryMove(0, 1)) lockPiece();
}

void Game::addScore(int points)
{
  score_ += points;
  if (score_ > kScoreCap) score_ = kScoreCap;
}

void Game::updateLevel()
{
  if (!autoLevel_) return;  // training mode: level is player-controlled
  level_ = startLevel_ + lines_ / 10;
  if (level_ > kMaxLevel) level_ = kMaxLevel;
}

void Game::changeLevel(int delta)
{
  int lv = level_ + delta;
  if (lv < 0) lv = 0;
  if (lv > kMaxLevel) lv = kMaxLevel;
  level_ = lv;
  startLevel_ = lv;  // restarts keep the manually chosen level
}

int Game::randomPiece()
{
  std::uniform_int_distribution<int> dist(0, kPieceCount - 1);
  return dist(rng_);
}

void Game::spawnPiece()
{
  currentPiece_ = nextPiece_;
  currentCol_ = (kBoardWidth - kBoxSize[currentPiece_]) / 2;
  currentRow_ = 0;
  currentRotation_ = 0;
  nextPiece_ = randomPiece();
  if (!fits(currentPiece_, currentCol_, currentRow_, currentRotation_))
    gameOver_ = true;
  if (onSpawn) onSpawn(*this);
}

void Game::lockPiece()
{
  // Train-mode undo: snapshot the state facing this piece before the
  // board is written (one push per lock; the UI pairs each pop with
  // removing the session's last training row).
  if (undoEnabled_)
    pushUndo();

  int cells[4][2];
  pieceCells(currentPiece_, currentRotation_, cells);
  for (int c = 0; c < 4; c++)
    board_[currentRow_ + cells[c][1]][currentCol_ + cells[c][0]] =
        currentPiece_ + 1;

  // classic behaviour: completed rows flash before they clear. Detect them
  // here; the actual clear (scoring, level, spawn) happens when the
  // flash countdown expires in tick().
  flashCount_ = 0;
  for (int y = 0; y < kBoardHeight; y++)
  {
    bool full = true;
    for (int x = 0; x < kBoardWidth; x++)
      if (board_[y][x] == 0)
      {
        full = false;
        break;
      }

    if (full && flashCount_ < 4) flashRows_[flashCount_++] = y;
  }

  if (onLock) onLock(currentPiece_, currentCol_, currentRotation_, flashCount_);
  if (flashCount_ > 0)
  {
    flashPending_ = true;
    flashTimer_ = kFlashFrames;
    return;
  }

  spawnPiece();
}

void Game::clearFullRows()
{
  // Clear full rows, shifting everything above down.
  int cleared = 0;
  for (int y = kBoardHeight - 1; y >= 0; y--)
  {
    bool full = true;
    for (int x = 0; x < kBoardWidth; x++)
      if (board_[y][x] == 0)
      {
        full = false;
        break;
      }

    if (!full) continue;
    cleared++;
    for (int yy = y; yy > 0; yy--)
      for (int x = 0; x < kBoardWidth; x++) board_[yy][x] = board_[yy - 1][x];
    for (int x = 0; x < kBoardWidth; x++) board_[0][x] = 0;
    y++;  // Re-check this row: it now holds the row from above.
  }

  if (cleared > 0)
  {
    addScore(kLinePoints[cleared] * (level_ + 1));
    lines_ += cleared;
    updateLevel();
  }

  spawnPiece();
}

void Game::setUndoEnabled(bool enabled)
{
  undoEnabled_ = enabled;
  if (!enabled)
    undoStack_.clear();
}

bool Game::canUndo() const
{
  return !undoStack_.empty();
}

void Game::clearUndo()
{
  undoStack_.clear();
}

void Game::pushUndo()
{
  UndoState st{};
  for (int y = 0; y < kBoardHeight; y++)
    for (int x = 0; x < kBoardWidth; x++)
      st.board[y][x] = board_[y][x];
  st.piece = currentPiece_;
  st.col = currentCol_;
  st.row = currentRow_;
  st.rotation = currentRotation_;
  st.nextPiece = nextPiece_;
  st.score = score_;
  st.lines = lines_;
  st.level = level_;
  undoStack_.push_back(st);
}

bool Game::popUndo()
{
  if (undoStack_.empty())
    return false;
  const UndoState st = undoStack_.back();
  undoStack_.pop_back();
  for (int y = 0; y < kBoardHeight; y++)
    for (int x = 0; x < kBoardWidth; x++)
      board_[y][x] = st.board[y][x];
  currentPiece_ = st.piece;
  // Respawn the undone piece at the top (its spawn spot), NOT at the
  // resting row it occupied when it locked: restoring it in place made
  // the next gravity tick re-lock it instantly, so to the player the
  // dropped piece never seemed to leave the board (user report
  // 2026-12-26: "undo doesn't actually remove the dropped piece").
  // Undo now rewinds a whole turn: board restored, piece back at top.
  currentCol_ = (kBoardWidth - kBoxSize[currentPiece_]) / 2;
  currentRow_ = 0;
  currentRotation_ = 0;
  nextPiece_ = st.nextPiece;
  score_ = st.score;
  lines_ = st.lines;
  level_ = st.level;
  // Defensive: undo resumes play from a clean, non-flashing state.
  frameCounter_ = 0;
  gameOver_ = false;
  flashPending_ = false;
  flashCount_ = 0;
  flashTimer_ = 0;
  if (!fits(currentPiece_, currentCol_, currentRow_, currentRotation_))
    gameOver_ = true;  // stack reaches the spawn row: undo ends the run
  return true;
}

}  // namespace tetris