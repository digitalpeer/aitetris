// ui.cpp — ncurses rendering + input mapping.
// This is the ONLY file in the project that includes ncurses.
#include "ui.h"

#include <ncurses.h>

#include <clocale>
#include <cstdio>

#include "game.h"

#include <cstring>

namespace tetris
{

namespace
{

// Frame period for the ~59.73 fps gravity clock (ms).
const int kFrameMs = 16;

// Right-panel geometry (GB layout: SCORE / LEVEL / LINES / NEXT).
// One gutter column after the 2x-wide board (cols 0..21).
const int kPanelX = kBoardWidth * 2 + 3;
const int kPanelW = 10;

// Filled block glyph (U+2588) doubled horizontally: every game cell
// occupies two terminal columns so cells render square. UTF-8 bytes;
// ncurses passes them through in the locale set by runPlayLoop().
const char kBlockWide[] = "\u2588\u2588";

// Right panel: four equal 4-row boxes, one blank gutter row between
// them (rows 0-3, 5-8, 10-13, 15-18), all left-aligned at kPanelX.
const int kBoxH = 4;
const int kBoxY[4] = {0, 5, 10, 15};

void drawBorder(int y, int x, int w, int h)
{
  mvaddch(y, x, ACS_ULCORNER);
  mvaddch(y, x + w - 1, ACS_URCORNER);
  mvaddch(y + h - 1, x, ACS_LLCORNER);
  mvaddch(y + h - 1, x + w - 1, ACS_LRCORNER);
  for (int i = 1; i < w - 1; i++)
  {
    mvaddch(y, x + i, ACS_HLINE);
    mvaddch(y + h - 1, x + i, ACS_HLINE);
  }
  for (int i = 1; i < h - 1; i++)
  {
    mvaddch(y + i, x, ACS_VLINE);
    mvaddch(y + i, x + w - 1, ACS_VLINE);
  }
}

void drawBox(int y, int x, int w, int h, const char* label,
             const char* value)
{
  drawBorder(y, x, w, h);
  // Label embedded in the top border row (centred); interior rows stay
  // free for the value/preview so nothing overwrites the label.
  if (label && *label)
  {
    int len = std::strlen(label);
    mvaddstr(y, x + (w - len) / 2, label);
  }
  mvaddstr(y + 1, x + 1, value);
}

void drawNextPiece(int y, int x, int piece)
{
  int cells[4][2];
  pieceCells(piece, 0, cells);
  for (int c = 0; c < 4; c++)
    mvaddstr(y + 1 + cells[c][1], x + 1 + cells[c][0] * 2, kBlockWide);
}

// Overlay line anchored at the same spot for every status message
// (PAUSED / QUIT? / GAME OVER), centered-ish over the playfield.
const int kOverlayY = 9;
const int kOverlayX = 2;

void drawOverlay(const char* line1, const char* line2 = nullptr)
{
  mvaddstr(kOverlayY, kOverlayX, line1);
  if (line2) mvaddstr(kOverlayY + 1, kOverlayX, line2);
}

void draw(const Game& game, bool paused, bool quitConfirm)
{
  erase();

  // Bordered playfield on the left; each game cell is two terminal
  // columns wide (board col x -> cols 2x+1..2x+2).
  drawBorder(0, 0, kBoardWidth * 2 + 2, kBoardHeight + 2);
  for (int y = 0; y < kBoardHeight; y++)
    for (int x = 0; x < kBoardWidth; x++)
      if (game.cellAt(y, x) != 0) mvaddstr(y + 1, x * 2 + 1, kBlockWide);

  int cells[4][2];
  pieceCells(game.currentPiece(), game.currentRotation(), cells);
  for (int c = 0; c < 4; c++)
    mvaddstr(game.currentRow() + 1 + cells[c][1],
             (game.currentCol() + cells[c][0]) * 2 + 1, kBlockWide);

  // Right panel, top to bottom: SCORE, LEVEL, LINES, NEXT — equal
  // 4-row boxes with a one-row gutter between them.
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%d", game.score());
  drawBox(kBoxY[0], kPanelX, kPanelW, kBoxH, "SCORE", buf);
  std::snprintf(buf, sizeof(buf), "%d", game.level());
  drawBox(kBoxY[1], kPanelX, kPanelW, kBoxH, "LEVEL", buf);
  std::snprintf(buf, sizeof(buf), "%d", game.lines());
  drawBox(kBoxY[2], kPanelX, kPanelW, kBoxH, "LINES", buf);
  drawBox(kBoxY[3], kPanelX, kPanelW, kBoxH, "NEXT", "");
  drawNextPiece(kBoxY[3], kPanelX, game.nextPiece());

  if (paused) drawOverlay("PAUSED");
  if (quitConfirm) drawOverlay("QUIT? (y/n)");
  refresh();
}

void drawGameOver(const Game& game)
{
  draw(game, false, false);
  drawOverlay("GAME OVER", "any key: restart, q/Esc: quit");
  refresh();
}

bool handleKey(Game& game, int ch, bool& paused, bool& quitConfirm,
               bool& quit)
{
  if (quitConfirm)
  {
    // Any key answers the quit prompt; only y/Y quits (SPEC §3).
    if (ch == 'y' || ch == 'Y') quit = true;
    quitConfirm = false;
    return quit;
  }
  // While paused, only the pause toggle is accepted (SPEC §3).
  if (paused && ch != 'p')
    return quit;
  switch (ch)
  {
    case KEY_LEFT:
    case 'h':
      game.moveLeft();
      break;
    case KEY_RIGHT:
    case 'l':
      game.moveRight();
      break;
    case KEY_DOWN:
    case 'j':
      game.softDrop();
      break;
    case 'a':
    case KEY_UP:
      game.rotateCW();
      break;
    case 'b':
    case 'z':
      game.rotateCCW();
      break;
    case 'p':
      paused = !paused;
      break;
    case 'q':
    case 27:  // Esc: quit with confirmation in play mode (SPEC §3).
      quitConfirm = true;
      break;
    default:
      break;  // Includes KEY_RESIZE: the loop redraws every frame.
  }
  return quit;
}

}  // namespace

void runPlayLoop(Game& game)
{
  setlocale(LC_ALL, "");  // UTF-8 locale so the block glyph renders.
  initscr();
  cbreak();
  noecho();
  keypad(stdscr, TRUE);
  curs_set(0);
  timeout(kFrameMs);  // ~60 fps frame loop drives the gravity clock.

  bool quit = false;
  bool paused = false;
  bool quitConfirm = false;
  while (!quit)
  {
    int ch = getch();
    while (ch != ERR)
    {
      quit = handleKey(game, ch, paused, quitConfirm, quit);
      if (quit) break;
      ch = getch();
    }
    if (quit) break;

    if (game.isGameOver())
    {
      drawGameOver(game);
      timeout(-1);  // Wait for a keypress: restart, or q/Esc to quit.
      int overKey = getch();
      timeout(kFrameMs);
      if (overKey == 'q' || overKey == 27)
      {
        quit = true;
        break;
      }
      game = Game(game.startLevel());  // Restart keeps the chosen level.
      paused = false;
      quitConfirm = false;
      continue;
    }

    if (!paused) game.tick();
    draw(game, paused, quitConfirm);
  }

  endwin();
}

}  // namespace tetris