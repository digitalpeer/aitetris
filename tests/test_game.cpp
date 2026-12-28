// test_game.cpp — CTest unit tests for the pure game logic (Catch2).
//
// REQUIRE macros keep assertions active even when the build defines
// NDEBUG (e.g. RelWithDebInfo).
#include "game.h"

#include <catch2/catch_test_macros.hpp>

namespace
{


// Tick away any pending line-flash (completed rows blink for
// kFlashFrames engine frames before they actually clear).
void settleFlash(tetris::Game& game)
{
  while (game.flashing())
    game.tick();
}

// Drop the current piece straight down until it locks.
void dropToBottom(tetris::Game& game)
{
  while (game.softDrop())
  {
  }

  // The flash pause defers the clear; settle it so assertions on
  // lines()/score()/board state see the post-clear state.
  settleFlash(game);
}

// Clear one line: fill the bottom row except cols 3..6, drop a horizontal I.
void clearOneLine(tetris::Game& game)
{
  for (int x = 0; x < tetris::kBoardWidth; x++)
    if (x < 3 || x > 6) game.debugSetCell(17, x, 1);
  game.debugSetCurrent(tetris::PieceI, 3, 0, 0);
  dropToBottom(game);
}

int maxCellX(const tetris::Game& game)
{
  int cells[4][2];
  tetris::pieceCells(game.currentPiece(), game.currentRotation(), cells);
  int maxX = 0;
  for (int c = 0; c < 4; c++)
    if (cells[c][0] > maxX) maxX = cells[c][0];
  return maxX;
}

// Fill the bottom `rows` rows of the board except one column.
void fillBottomRowsExceptCol(tetris::Game& game, int rows, int col)
{
  for (int y = tetris::kBoardHeight - rows; y < tetris::kBoardHeight; y++)
    for (int x = 0; x < tetris::kBoardWidth; x++)
      if (x != col) game.debugSetCell(y, x, 1);
}

TEST_CASE("movement bounds")
{
  tetris::Game game;
  game.setSeed(1);
  REQUIRE(game.currentRow() == 0);  // Pieces spawn at the top.

  for (int i = 0; i < 20; i++) game.moveLeft();
  REQUIRE(game.currentCol() == 0);
  REQUIRE(!game.moveLeft());  // Wall stops further moves.

  for (int i = 0; i < 20; i++) game.moveRight();
  REQUIRE(game.currentCol() + maxCellX(game) == tetris::kBoardWidth - 1);
  REQUIRE(!game.moveRight());
}

TEST_CASE("rotation")
{
  tetris::Game game;
  game.setSeed(2);
  game.debugSetCurrent(tetris::PieceT, 3, 0, 0);

  // Four CW rotations return to the original orientation.
  for (int i = 0; i < 4; i++) REQUIRE(game.rotateCW());
  REQUIRE(game.currentRotation() == 0);
  REQUIRE(game.rotateCCW());
  REQUIRE(game.currentRotation() == 3);

  // Rotation blocked on collision: T at (col 3, row 0) rotates CW into
  // cells including board (row 1, col 5); fill that cell first.
  game.debugSetCell(1, 5, 1);
  REQUIRE(!game.rotateCW());
  REQUIRE(game.currentRotation() == 3);
}

TEST_CASE("line clear")
{
  // 1-line clear: fill the bottom row except cols 3..6, drop an I piece.
  {
    tetris::Game game;
    game.setSeed(3);
    for (int x = 0; x < tetris::kBoardWidth; x++)
      if (x < 3 || x > 6) game.debugSetCell(17, x, 1);
    game.debugSetCurrent(tetris::PieceI, 3, 0, 0);
    dropToBottom(game);
    REQUIRE(game.lines() == 1);
    // 40 * (level+1) = 40, plus 16 soft-dropped rows = 56.
    REQUIRE(game.score() == 56);
    for (int x = 0; x < tetris::kBoardWidth; x++)
      REQUIRE(game.cellAt(17, x) == 0);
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
    REQUIRE(game.lines() == 4);
    // 1200 * (level+1) = 1200, plus 14 soft-dropped rows = 1214.
    REQUIRE(game.score() == 1214);
  }
}

TEST_CASE("scoring")
{
  // classic table: 40 * (level+1) per line; start level 9 -> 400 per line.
  tetris::Game game(9);
  REQUIRE(game.level() == 9);
  for (int x = 0; x < tetris::kBoardWidth; x++)
    if (x < 3 || x > 6) game.debugSetCell(17, x, 1);
  game.debugSetCurrent(tetris::PieceI, 3, 0, 0);
  dropToBottom(game);
  REQUIRE(game.lines() == 1);
  REQUIRE(game.score() == 400 + 16);  // 40 * 10 + 16 soft-drop rows.

  // Level up every 10 lines: ten single-line clears -> level 1.
  tetris::Game game2;
  for (int i = 0; i < 10; i++) clearOneLine(game2);
  REQUIRE(game2.lines() == 10);
  REQUIRE(game2.level() == 1);
  // Score-before-level-up ordering: the 10th line (which triggers the
  // level-up) must score at the OLD level: 10 clears * (40 + 16 soft-drop
  // rows) = 560. If the level were bumped before scoring, this would be 616.
  REQUIRE(game2.score() == 560);
}

TEST_CASE("training mode pins the level")
{
  // Default (play mode): level climbs every 10 lines.
  tetris::Game autoGame;
  for (int i = 0; i < 10; i++) clearOneLine(autoGame);
  REQUIRE(autoGame.level() == 1);

  // Auto-level off (training mode): 20 line clears leave the level
  // pinned at the start level; manual changeLevel() moves it, and the
  // move sticks across further clears (startLevel_ follows so the
  // restart path keeps it).
  tetris::Game train;
  train.setAutoLevel(false);
  for (int i = 0; i < 20; i++) clearOneLine(train);
  REQUIRE(train.lines() == 20);
  REQUIRE(train.level() == 0);

  train.changeLevel(5);
  REQUIRE(train.level() == 5);
  REQUIRE(train.startLevel() == 5);
  for (int i = 0; i < 10; i++) clearOneLine(train);
  REQUIRE(train.level() == 5);

  // changeLevel clamps at both ends of 0..kMaxLevel.
  tetris::Game clamp;
  clamp.changeLevel(-1);
  REQUIRE(clamp.level() == 0);
  for (int i = 0; i < 25; i++) clamp.changeLevel(1);
  REQUIRE(clamp.level() == tetris::kMaxLevel);
}

TEST_CASE("score table")
{
  // classic table for 1..4 lines at levels 0 and 9: table[n] * (level+1),
  // plus 1 point per soft-dropped row. A vertical I dropped down a
  // prepared well always lands with its bottom on the last row: 14 drops.
  const int expectedPoints[5] = {0, 40, 100, 300, 1200};
  const int startLevels[2] = {0, 9};
  for (int s = 0; s < 2; s++)
  {
    for (int rows = 1; rows <= 4; rows++)
    {
      tetris::Game game(startLevels[s]);
      fillBottomRowsExceptCol(game, rows, 5);
      game.debugSetCurrent(tetris::PieceI, 3, 0, 1);  // Vertical I at col 5.
      int drops = 0;
      while (game.softDrop()) drops++;
      settleFlash(game);
      REQUIRE(game.lines() == rows);
      REQUIRE(drops == 14);
      REQUIRE(game.score() == expectedPoints[rows] * (startLevels[s] + 1) + drops);
    }
  }
}

TEST_CASE("start level clamp")
{
  // Player-chosen start level is clamped to the supported start-level range 0..9.
  REQUIRE(tetris::Game(-3).level() == 0);
  REQUIRE(tetris::Game(0).level() == 0);
  REQUIRE(tetris::Game(9).level() == 9);
  REQUIRE(tetris::Game(15).level() == tetris::kMaxStartLevel);
  REQUIRE(tetris::Game(99).level() == tetris::kMaxStartLevel);

  // Level cap: start 9 + 120 lines -> 9 + 12 = 21 uncapped, clamped to 20.
  // (120, not 110: 110 lines would give exactly 20 even without the cap,
  // so the cap itself would go untested.)
  tetris::Game game(9);
  for (int i = 0; i < 120; i++) clearOneLine(game);
  REQUIRE(game.lines() == 120);
  REQUIRE(game.level() == tetris::kMaxLevel);
}

TEST_CASE("score cap")
{
  // Score clamps at 999999 (classic max).
  tetris::Game game;
  for (int i = 0; i < 900; i++)
  {
    for (int y = 14; y < 18; y++)
      for (int x = 0; x < tetris::kBoardWidth; x++)
        if (x != 5) game.debugSetCell(y, x, 1);
    game.debugSetCurrent(tetris::PieceI, 3, 0, 1);
    dropToBottom(game);
  }

  REQUIRE(game.score() == tetris::kScoreCap);
}

TEST_CASE("gravity table")
{
  const int expected[21] = {53, 49, 45, 41, 37, 33, 28, 22, 17, 11,
                            10, 9, 8, 7, 6, 6, 5, 5, 4, 4, 3};
  for (int i = 0; i <= tetris::kMaxLevel; i++)
    REQUIRE(tetris::kGravityFrames[i] == expected[i]);
  // Monotonic non-increasing: higher level is never slower.
  for (int i = 1; i <= tetris::kMaxLevel; i++)
    REQUIRE(tetris::kGravityFrames[i] <= tetris::kGravityFrames[i - 1]);
}

TEST_CASE("gravity timing")
{
  // Level 0: one row per 53 frames.
  tetris::Game game;
  game.setSeed(5);
  game.debugSetCurrent(tetris::PieceO, 4, 0, 0);
  for (int i = 0; i < 53; i++) game.tick();
  REQUIRE(game.currentRow() == 1);
  for (int i = 0; i < 52; i++) game.tick();
  REQUIRE(game.currentRow() == 1);  // Not yet: 53 frames per row.
  game.tick();
  REQUIRE(game.currentRow() == 2);

  // Level 20 (reached via 110 line clears; start levels clamp to 0..9):
  // one row per 3 frames.
  tetris::Game game20(9);
  for (int i = 0; i < 110; i++) clearOneLine(game20);
  REQUIRE(game20.level() == tetris::kMaxLevel);
  game20.debugSetCurrent(tetris::PieceO, 4, 0, 0);
  for (int i = 0; i < 3; i++) game20.tick();
  REQUIRE(game20.currentRow() == 1);
}

TEST_CASE("spawn and game over")
{
  // Fill every cell except column 0: no row can clear, and the next
  // spawn must collide -> game over.
  tetris::Game game;
  game.setSeed(6);
  for (int y = 0; y < tetris::kBoardHeight; y++)
    for (int x = 1; x < tetris::kBoardWidth; x++) game.debugSetCell(y, x, 1);
  dropToBottom(game);  // Locks immediately; spawn then collides.
  REQUIRE(game.isGameOver());
  REQUIRE(game.lines() == 0);

  // A fresh game is playable again.
  tetris::Game fresh;
  REQUIRE(!fresh.isGameOver());
  REQUIRE(fresh.currentRow() == 0);
}

}  // namespace


TEST_CASE("train-mode undo restores board and counters")
{
  tetris::Game game(0, 987654321u);  // seeded ctor: reproducible pieces
  game.setUndoEnabled(true);
  REQUIRE_FALSE(game.canUndo());

  // Drop pieces by spawn-count: each lock spawns exactly one successor.
  int spawns = 0;
  game.onSpawn = [&](const tetris::Game&) { spawns++; };
  auto dropOne = [&]() {
    const int before = spawns;
    int guard = 0;
    while (!game.isGameOver() && spawns == before && guard++ < 64)
    {
      if (game.flashing())
      {
        game.tick();
        continue;
      }

      game.softDrop();
    }
  };

  for (int i = 0; i < 3; i++)
    dropOne();
  REQUIRE(spawns == 3);
  REQUIRE(game.canUndo());

  // Snapshot the state facing piece #4, then lock piece #4 and undo it.
  std::vector<std::vector<int>> board;
  for (int y = 0; y < tetris::kBoardHeight; y++)
  {
    std::vector<int> row;
    for (int x = 0; x < tetris::kBoardWidth; x++)
      row.push_back(game.cellAt(y, x));
    board.push_back(row);
  }

  const int scoreBefore = game.score();
  const int linesBefore = game.lines();

  dropOne();
  REQUIRE(spawns == 4);
  REQUIRE(game.popUndo());
  for (int y = 0; y < tetris::kBoardHeight; y++)
    for (int x = 0; x < tetris::kBoardWidth; x++)
      REQUIRE(game.cellAt(y, x) == board[static_cast<size_t>(y)][static_cast<size_t>(x)]);
  // Score: the undone piece's soft-drop points were earned while it
  // fell, so they legitimately remain (score is not a training
  // feature). Lines and the board roll back exactly.
  REQUIRE(game.score() >= scoreBefore);
  // The undone piece respawns at the top of the board (a whole turn is
  // rewound); it must not sit at its resting row, where gravity would
  // re-lock it on the next tick (user report 2026-12-26).
  REQUIRE(game.currentRow() == 0);
  REQUIRE(game.lines() == linesBefore);
  REQUIRE_FALSE(game.isGameOver());

  // The stack drains to empty (4 locks pushed 4 snapshots; one was
  // popped above); popUndo() then reports false.
  REQUIRE(game.popUndo());
  REQUIRE(game.popUndo());
  REQUIRE(game.popUndo());
  REQUIRE_FALSE(game.canUndo());
  REQUIRE_FALSE(game.popUndo());

  // Undo disabled: no snapshots are ever taken.
  tetris::Game plain(0, 1u);
  plain.setUndoEnabled(false);
  int pSpawns = 0;
  plain.onSpawn = [&](const tetris::Game&) { pSpawns++; };
  int guard = 0;
  while (!plain.isGameOver() && pSpawns == 0 && guard++ < 64)
  {
    if (plain.flashing())
    {
      plain.tick();
      continue;
    }

    plain.softDrop();
  }

  REQUIRE(pSpawns == 1);
  REQUIRE_FALSE(plain.canUndo());
  REQUIRE_FALSE(plain.popUndo());
}

TEST_CASE("undo past game over resumes play")
{
  // User request 2026-12-27: losing a game during training must be
  // undoable. Engine half: popUndo() clears gameOver_ and play resumes
  // (the UI pairs 'u' at the game-over screen with a truncation of the
  // last training row).
  tetris::Game game(0, 20261227u);  // seeded ctor: reproducible pieces
  game.setUndoEnabled(true);

  // Spam soft-drops until the game ends.
  int guard = 0;
  while (!game.isGameOver() && guard++ < 10000)
  {
    if (game.flashing())
    {
      game.tick();
      continue;
    }

    game.softDrop();
  }
  REQUIRE(game.isGameOver());
  REQUIRE(game.canUndo());

  // Rewinding resumes play: pop until the game is no longer over. The
  // earliest snapshots face a low board, so the spawn fits again well
  // before the stack empties.
  bool resumed = false;
  while (game.canUndo())
  {
    game.popUndo();
    if (!game.isGameOver())
    {
      resumed = true;
      break;
    }
  }
  REQUIRE(resumed);
  REQUIRE_FALSE(game.isGameOver());

  // The resumed game keeps playing: the next lock spawns a successor.
  int spawns = 0;
  game.onSpawn = [&](const tetris::Game&) { spawns++; };
  guard = 0;
  while (spawns == 0 && guard++ < 10000)
  {
    if (game.flashing())
    {
      game.tick();
      continue;
    }

    game.softDrop();
  }
  REQUIRE(spawns == 1);
}
