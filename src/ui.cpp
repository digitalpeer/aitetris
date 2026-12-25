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

// Monochrome LCD palette (user feedback round 3, authoritative):
// the original DMG screen was a greenish/grey monochrome LCD. Pair 1 is
// the ONE game colour pair (dark-greenish pixels on an LCD-green panel).
// Color pairs beyond 1 are reserved for future extra-stats UI only.
bool g_color = false;

void initColors()
{
  if (!has_colors())
    return;
  start_color();
  use_default_colors();
  const bool wide = COLORS >= 256;
  // DMG LCD approx: dark greenish-grey pixels on yellowish-green panel.
  init_pair(1, wide ? 22 : COLOR_GREEN, wide ? 100 : -1);
  g_color = true;
  // Tint the whole screen like an LCD panel: erase() then fills with it.
  bkgd(COLOR_PAIR(1) | ' ');
}

void drawBlock(int y, int x)
{
  if (g_color)
    attron(COLOR_PAIR(1));
  mvaddstr(y, x, kBlockWide);
  if (g_color)
    attroff(COLOR_PAIR(1));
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
    drawBlock(y + 1 + cells[c][1], x + 1 + cells[c][0] * 2);
}

// Overlay line anchored at the same spot for every status message
// (PAUSED / QUIT? / GAME OVER), centered-ish over the playfield.
const int kOverlayY = 9;
const int kOverlayX = 2;

void drawOverlay(const char* line1, const char* line2 = nullptr)
{
  attron(A_BOLD | A_REVERSE);
  mvaddstr(kMarginY + kOverlayY, kMarginX + kOverlayX, line1);
  if (line2)
    mvaddstr(kMarginY + kOverlayY + 1, kMarginX + kOverlayX, line2);
  attroff(A_BOLD | A_REVERSE);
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
        drawBlock(kMarginY + y + 1, kMarginX + x * 2 + 1);

  int cells[4][2];
  pieceCells(game.currentPiece(), game.currentRotation(), cells);
  for (int c = 0; c < 4; c++)
    drawBlock(kMarginY + game.currentRow() + 1 + cells[c][1],
              kMarginX + (game.currentCol() + cells[c][0]) * 2 + 1);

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

namespace
{

// Bring the terminal up for gameplay/menu rendering. Shared by the CLI
// play path and the startup shell so both look identical.
void initTerminal()
{
  setlocale(LC_ALL, "");  // UTF-8 locale so the block glyph renders.
  initscr();
  initColors();
  cbreak();
  noecho();
  keypad(stdscr, TRUE);
  curs_set(0);
}

// Interactive play loop; assumes the terminal is already initialised.
// Returns when the player quits (q + y, or Esc + y at the prompt).
void playSession(Game& game)
{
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
}

// ---- GB-style startup shell (WP7) ----

enum class MenuScreen
{
  kMain,
  kLevel,
};

// Main-menu entries. NEW GAME leads to the level picker; EXIT leaves.
const char* const kMainItems[] = {"NEW GAME", "EXIT"};
const int kMainItemCount = 2;

// Level picker: 0-9 laid out two rows of five (GB A-TYPE convention).
const int kLevelCols = 5;

// Geometry helpers: centre a w x h box in the current terminal.
void boxOrigin(int maxy, int maxx, int w, int h, int& y, int& x)
{
  y = (maxy - h) / 2;
  x = (maxx - w) / 2;
  if (y < 0) y = 0;
  if (x < 0) x = 0;
}

void drawMainMenu(int selected)
{
  erase();
  const int maxy = getmaxy(stdscr), maxx = getmaxx(stdscr);
  const int w = 30, h = 9;
  int y, x;
  boxOrigin(maxy, maxx, w, h, y, x);
  drawBorder(y, x, w, h);

  // Title row, blocky GB feel.
  const char* title = "T E T R I S";
  attron(A_BOLD);
  mvaddstr(y, x + (w - static_cast<int>(std::strlen(title))) / 2, title);
  attroff(A_BOLD);

  for (int i = 0; i < kMainItemCount; i++)
  {
    const int iy = y + 2 + i * 2;
    attron(A_REVERSE | A_BOLD);
    if (i != selected)
      attroff(A_REVERSE);
    const int len = static_cast<int>(std::strlen(kMainItems[i]));
    mvaddstr(iy, x + (w - len) / 2, kMainItems[i]);
    attroff(A_REVERSE | A_BOLD);
  }

  const char* help = "arrows:move  Enter:ok  q:quit";
  attron(A_DIM);
  mvaddstr(y + h - 2, x + (w - static_cast<int>(std::strlen(help))) / 2,
           help);
  attroff(A_DIM);
  refresh();
}

void drawLevelMenu(int selected)
{
  erase();
  const int maxy = getmaxy(stdscr), maxx = getmaxx(stdscr);
  const int w = 34, h = 9;
  int y, x;
  boxOrigin(maxy, maxx, w, h, y, x);
  drawBorder(y, x, w, h);

  const char* title = "START LEVEL";
  attron(A_BOLD);
  mvaddstr(y, x + (w - static_cast<int>(std::strlen(title))) / 2, title);
  attroff(A_BOLD);

  for (int i = 0; i <= 9; i++)
  {
    const int row = i / kLevelCols, col = i % kLevelCols;
    const int iy = y + 2 + row * 2;
    const int ix = x + 3 + col * 6;
    attron(A_BOLD);
    if (i == selected)
      attron(A_REVERSE);
    mvprintw(iy, ix, " %d ", i);
    attroff(A_REVERSE | A_BOLD);
  }

  const char* help = "arrows:move  Enter:start  q:back";
  attron(A_DIM);
  mvaddstr(y + h - 2, x + (w - static_cast<int>(std::strlen(help))) / 2,
           help);
  attroff(A_DIM);
  refresh();
}

}  // namespace

void runPlayLoop(Game& game)
{
  initTerminal();
  playSession(game);
  endwin();
}

void runShell()
{
  initTerminal();

  MenuScreen screen = MenuScreen::kMain;
  int selected = 0;   // main-menu cursor
  int startLevel = 0; // GB default: level 0
  bool quit = false;

  bool mouseOk = false;
#ifdef NCURSES_MOUSE_VERSION
  mousemask(BUTTON1_PRESSED, nullptr);
  mouseOk = true;
#endif

  while (!quit)
  {
    if (screen == MenuScreen::kMain)
      drawMainMenu(selected);
    else
      drawLevelMenu(selected);

    int ch = getch();
    if (ch == KEY_MOUSE)
    {
      if (!mouseOk)
        continue;
      MEVENT me;
      if (getmouse(&me) != OK)
        continue;
      // Click mapping: recompute the same geometry the draw uses.
      const int maxy = getmaxy(stdscr), maxx = getmaxx(stdscr);
      if (screen == MenuScreen::kMain)
      {
        const int w = 30, h = 9;
        int y, x;
        boxOrigin(maxy, maxx, w, h, y, x);
        for (int i = 0; i < kMainItemCount; i++)
          if (me.y == y + 2 + i * 2)
          {
            selected = i;
            ch = '\n';  // activate as if Enter was pressed
          }
      }
      else
      {
        const int w = 34, h = 9;
        int y, x;
        boxOrigin(maxy, maxx, w, h, y, x);
        for (int i = 0; i <= 9; i++)
        {
          const int row = i / kLevelCols, col = i % kLevelCols;
          if (me.y == y + 2 + row * 2 &&
              me.x >= x + 3 + col * 6 && me.x < x + 3 + col * 6 + 3)
          {
            selected = i;
            ch = '\n';
          }
        }
      }
    }

    switch (ch)
    {
      case KEY_UP:
      case KEY_LEFT:
      case 'k':
      case 'h':
        if (screen == MenuScreen::kMain)
          selected = (selected + kMainItemCount - 1) % kMainItemCount;
        else
          selected = (selected + 9) % 10;
        break;
      case KEY_DOWN:
      case KEY_RIGHT:
      case 'j':
      case 'l':
        if (screen == MenuScreen::kMain)
          selected = (selected + 1) % kMainItemCount;
        else
          selected = (selected + 1) % 10;
        break;
      case 'q':
      case 27:  // Esc
        if (screen == MenuScreen::kLevel)
        {
          screen = MenuScreen::kMain;
          selected = 0;
        }
        else
          quit = true;
        break;
      case '\n':
      case '\r':
      case KEY_ENTER:
      case 'a':  // GB A-button convention
        if (screen == MenuScreen::kMain)
        {
          if (selected == 0)  // NEW GAME
          {
            screen = MenuScreen::kLevel;
            selected = startLevel;
          }
          else
            quit = true;  // EXIT
        }
        else
        {
          // Level chosen: enter gameplay, return to menu on quit.
          Game game(startLevel);
          playSession(game);
          screen = MenuScreen::kMain;
          selected = 0;
        }
        break;
      default:
        break;  // KEY_RESIZE and anything else: redraw.
    }
  }

  endwin();
}

}  // namespace tetris
