// test_game.cpp — CTest unit tests for the pure game logic.
//
// Uses a CHECK macro (not assert) so tests stay active even when the
// build defines NDEBUG (e.g. RelWithDebInfo).
#include "game.h"

#include <cstdio>
#include <cstdlib>

namespace {

#define CHECK(cond)                                                      \
  do {                                                                     \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
      std::exit(1);                                                             \
    }                                                                              \
  } while (0)

// Drop the current piece straight down until it locks.
void dropToBottom(tetris::Game& game) {
  while (game.softDrop()) {
  }
}

int maxCellX(const tetris::Game& game) {
  int cells[4][2];
  tetris::pieceCells(game.currentPiece(), game.currentRotation(), cells);
  int maxX = 0;
  for (int c = 0; c < 4; c++)
    if (cells[c][0] > maxX) maxX = cells[c][0];
  return maxX;
}

void testMovementBounds() {
  tetris::Game game;
  game.setSeed(1);
  CHECK(game.currentRow() == 0);  // Pieces spawn at the top.

  for (int i = 0; i < 20; i++) game.moveLeft();
  CHECK(game.currentCol() == 0);
  CHECK(!game.moveLeft());  // Wall stops further moves.

  for (int i = 0; i < 20; i++) game.moveRight();
  CHECK(game.currentCol() + maxCellX(game) == tetris::kBoardWidth - 1);
  CHECK(!game.moveRight());
}

void testRotation() {
  tetris::Game game;
  game.setSeed(2);
  game.debugSetCurrent(tetris::PieceT, 3, 0, 0);

  // Four CW rotations return to the original orientation.
  for (int i = 0; i < 4; i++) CHECK(game.rotateCW());
  CHECK(game.currentRotation() == 0);
  CHECK(game.rotateCCW());
  CHECK(game.currentRotation() == 3);

  // Rotation blocked on collision: T at (col 3, row 0) rotates CW into
  // cells including board (row 1, col 5); fill that cell first.
  game.debugSetCell(1, 5, 1);
  CHECK(!game.rotateCW());
  CHECK(game.currentRotation() == 3);
}

void testLineClear() {
  // 1-line clear: fill the bottom row except cols 3..6, drop an I piece.
  {
    tetris::Game game;
    game.setSeed(3);
    for (int x = 0; x < tetris::kBoardWidth; x++)
      if (x < 3 || x > 6) game.debugSetCell(17, x, 1);
    game.debugSetCurrent(tetris::PieceI, 3, 0, 0);
    dropToBottom(game);
    CHECK(game.lines() == 1);
    // 40 * (level+1) = 40, plus 16 soft-dropped rows = 56.
    CHECK(game.score() == 56);
    for (int x = 0; x < tetris::kBoardWidth; x++)
      CHECK(game.cellAt(17, x) == 0);
  }

  // 4-line clear: fill rows 14..17 except col 5, drop a vertical I there.
  {
    tetris::Game game;
    game.setSeed(4);
    for (int y = 14; y < 18; y++)
      for (int x = 0; x < tetris::kBoardWidth; x++)
        if (x != 5) game.debugSetCell(y, x, 1);
    game.debugSetCurrent(tetris::PieceI, 3, 0, 1);  // Vertical I at col 5.
    dropToBottom(game);
    CHECK(game.lines() == 4);
    // 1200 * (level+1) = 1200, plus 14 soft-dropped rows = 1214.
    CHECK(game.score() == 1214);
  }
}

void testScoring() {
  // GB table: 40 * (level+1) per line; start level 9 -> 400 per line.
  tetris::Game game(9);
  CHECK(game.level() == 9);
  for (int x = 0; x < tetris::kBoardWidth; x++)
    if (x < 3 || x > 6) game.debugSetCell(17, x, 1);
  game.debugSetCurrent(tetris::PieceI, 3, 0, 0);
  dropToBottom(game);
  CHECK(game.lines() == 1);
  CHECK(game.score() == 400 + 16);  // 40 * 10 + 16 soft-drop rows.

  // Level up every 10 lines: ten single-line clears -> level 1.
  tetris::Game game2;
  for (int i = 0; i < 10; i++) {
    for (int x = 0; x < tetris::kBoardWidth; x++)
      if (x < 3 || x > 6) game2.debugSetCell(17, x, 1);
    game2.debugSetCurrent(tetris::PieceI, 3, 0, 0);
    dropToBottom(game2);
  }
  CHECK(game2.lines() == 10);
  CHECK(game2.level() == 1);
  // Score-before-level-up ordering: the 10th line (which triggers the
  // level-up) must score at the OLD level: 10 clears * (40 + 16 soft-drop
  // rows) = 560. If the level were bumped before scoring, this would be 616.
  CHECK(game2.score() == 560);
}

void testScoreCap() {
  // Score clamps at 999999 (GB max).
  tetris::Game game;
  for (int i = 0; i < 900; i++) {
    for (int y = 14; y < 18; y++)
      for (int x = 0; x < tetris::kBoardWidth; x++)
        if (x != 5) game.debugSetCell(y, x, 1);
    game.debugSetCurrent(tetris::PieceI, 3, 0, 1);
    dropToBottom(game);
  }
  CHECK(game.score() == tetris::kScoreCap);
}

void testGravityTable() {
  const int expected[21] = {53, 49, 45, 41, 37, 33, 28, 22, 17, 11,
                            10, 9, 8, 7, 6, 6, 5, 5, 4, 4, 3};
  for (int i = 0; i <= tetris::kMaxLevel; i++)
    CHECK(tetris::kGravityFrames[i] == expected[i]);
  // Monotonic non-increasing: higher level is never slower.
  for (int i = 1; i <= tetris::kMaxLevel; i++)
    CHECK(tetris::kGravityFrames[i] <= tetris::kGravityFrames[i - 1]);
}

void testGravityTiming() {
  // Level 0: one row per 53 frames.
  tetris::Game game;
  game.setSeed(5);
  game.debugSetCurrent(tetris::PieceO, 4, 0, 0);
  for (int i = 0; i < 53; i++) game.tick();
  CHECK(game.currentRow() == 1);
  for (int i = 0; i < 52; i++) game.tick();
  CHECK(game.currentRow() == 1);  // Not yet: 53 frames per row.
  game.tick();
  CHECK(game.currentRow() == 2);

  // Level 20: one row per 3 frames.
  tetris::Game game20(20);
  game20.debugSetCurrent(tetris::PieceO, 4, 0, 0);
  for (int i = 0; i < 3; i++) game20.tick();
  CHECK(game20.currentRow() == 1);
}

void testSpawnAndGameOver() {
  // Fill every cell except column 0: no row can clear, and the next
  // spawn must collide -> game over.
  tetris::Game game;
  game.setSeed(6);
  for (int y = 0; y < tetris::kBoardHeight; y++)
    for (int x = 1; x < tetris::kBoardWidth; x++) game.debugSetCell(y, x, 1);
  dropToBottom(game);  // Locks immediately; spawn then collides.
  CHECK(game.isGameOver());
  CHECK(game.lines() == 0);

  // A fresh game is playable again.
  tetris::Game fresh;
  CHECK(!fresh.isGameOver());
  CHECK(fresh.currentRow() == 0);
}

}  // namespace

int main() {
  testMovementBounds();
  testRotation();
  testLineClear();
  testScoring();
  testScoreCap();
  testGravityTable();
  testGravityTiming();
  testSpawnAndGameOver();
  std::printf("test_game: all tests passed\n");
  return 0;
}