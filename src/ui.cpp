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

// Outer margin: the UI never touches the terminal edge (user play-test
// 2026-12-25: "needs more spacing").
const int kMarginY = 1;
const int kMarginX = 2;

// Right-panel geometry (GB layout: SCORE / LEVEL / LINES / NEXT).
// Two blank columns between the board border and the panel.
const int kPanelX = kMarginX + kBoardWidth * 2 + 4;
const int kPanelW = 10;

// Filled block glyph (U+2588) doubled horizontally: every game cell
// occupies two terminal columns so cells render square. UTF-8 bytes;
// ncurses passes them through in the locale set by runPlayLoop().
const char kBlockWide[] = "\u2588\u2588";

// Classic Tetris piece palette (user request 2026-12-25: "give me some
// color"). Pair index = piece enum value + 1; board cells already store
// piece+1, so settled cells map directly. Pairs 8/9: overlay warning
// (PAUSED/QUIT?) and game-over. No-ops on monochrome terminals.
bool g_color = false;

void initColors()
{
  if (!has_colors())
    return;
  start_color();
  use_default_colors();
  const bool wide = COLORS >= 256;
  const int fg[7] = {wide ? 51 : COLOR_CYAN,     // I  cyan
                     wide ? 220 : COLOR_YELLOW,   // O  yellow
                     wide ? 170 : COLOR_MAGENTA,  // T  purple
                     wide ? 46 : COLOR_GREEN,     // S  green
                     wide ? 196 : COLOR_RED,      // Z  red
                     wide ? 27 : COLOR_BLUE,      // J  blue
                     wide ? 208 : COLOR_WHITE};   // L  orange
  for (int i = 0; i < 7; i++)
    init_pair(i + 1, fg[i], -1);
  init_pair(8, wide ? 220 : COLOR_YELLOW, -1);
  init_pair(9, wide ? 196 : COLOR_RED, -1);
  g_color = true;
}

void drawBlock(int y, int x, int pair)
{
  if (g_color)
    attron(COLOR_PAIR(pair));
  mvaddstr(y, x, kBlockWide);
  if (g_color)
    attroff(COLOR_PAIR(pair));
}

// Right panel: four equal 4-row boxes, one blank gutter row between
// them (rows 0-3, 5-8, 10-13, 15-18), all left-aligned at kPanelX.
const int kBoxH = 4;
const int kBoxY[4] = {0, 5, 10, 15};

void drawBorder(int y, int x, int w, int h)
{
  if (g_color)
    attron(A_DIM);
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
  if (g_color)
    attroff(A_DIM);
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
    attron(A_BOLD);
    mvaddstr(y, x + (w - len) / 2, label);
    attroff(A_BOLD);
  }
  mvaddstr(y + 1, x + 1, value);
}

void drawNextPiece(int y, int x, int piece)
{
  int cells[4][2];
  pieceCells(piece, 0, cells);
  for (int c = 0; c < 4; c++)
    drawBlock(y + 1 + cells[c][1], x + 1 + cells[c][0] * 2, piece + 1);
}

// Overlay line anchored at the same spot for every status message
// (PAUSED / QUIT? / GAME OVER), centered-ish over the playfield.
const int kOverlayY = 9;
const int kOverlayX = 2;

void drawOverlay(const char* line1, const char* line2 = nullptr,
                 int pair = 0)
{
  if (g_color && pair != 0)
    attron(COLOR_PAIR(pair) | A_BOLD);
  mvaddstr(kMarginY + kOverlayY, kMarginX + kOverlayX, line1);
  if (line2)
    mvaddstr(kMarginY + kOverlayY + 1, kMarginX + kOverlayX, line2);
  if (g_color && pair != 0)
    attroff(COLOR_PAIR(pair) | A_BOLD);
}

void draw(const Game& game, bool paused, bool quitConfirm)
{
  erase();

  // Bordered playfield on the left; each game cell is two terminal
  // columns wide (board col x -> cols 2x+1..2x+2).
  drawBorder(kMarginY, kMarginX, kBoardWidth * 2 + 2, kBoardHeight + 2);
  for (int y = 0; y < kBoardHeight; y++)
    for (int x = 0; x < kBoardWidth; x++)
      if (game.cellAt(y, x) != 0)
        drawBlock(kMarginY + y + 1, kMarginX + x * 2 + 1, game.cellAt(y, x));

  int cells[4][2];
  pieceCells(game.currentPiece(), game.currentRotation(), cells);
  for (int c = 0; c < 4; c++)
    drawBlock(kMarginY + game.currentRow() + 1 + cells[c][1],
              kMarginX + (game.currentCol() + cells[c][0]) * 2 + 1,
              game.currentPiece() + 1);

  // Right panel, top to bottom: SCORE, LEVEL, LINES, NEXT — equal
  // 4-row boxes with a one-row gutter between them.
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%d", game.score());
  drawBox(kMarginY + kBoxY[0], kPanelX, kPanelW, kBoxH, "SCORE", buf);
  std::snprintf(buf, sizeof(buf), "%d", game.level());
  drawBox(kMarginY + kBoxY[1], kPanelX, kPanelW, kBoxH, "LEVEL", buf);
  std::snprintf(buf, sizeof(buf), "%d", game.lines());
  drawBox(kMarginY + kBoxY[2], kPanelX, kPanelW, kBoxH, "LINES", buf);
  drawBox(kMarginY + kBoxY[3], kPanelX, kPanelW, kBoxH, "NEXT", "");
  drawNextPiece(kMarginY + kBoxY[3], kPanelX, game.nextPiece());

  if (paused) drawOverlay("PAUSED", nullptr, 8);
  if (quitConfirm) drawOverlay("QUIT? (y/n)", nullptr, 8);
  refresh();
}

void drawGameOver(const Game& game)
{
  draw(game, false, false);
  drawOverlay("GAME OVER", "any key: restart, q/Esc: quit", 9);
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
  initColors();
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