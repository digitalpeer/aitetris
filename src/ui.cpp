// ui.cpp — ncurses rendering + input mapping.
// This is the ONLY file in the project that includes ncurses.
#include "ui.h"

#include <ncurses.h>

#include <clocale>
#include <cstdio>

#include "game.h"

namespace tetris {

namespace {

// Frame period for the ~59.73 fps gravity clock (ms).
const int kFrameMs = 16;

// Right-panel geometry (GB layout: SCORE / LEVEL / LINES / NEXT).
const int kPanelX = 13;
const int kPanelW = 10;

// Filled block glyph (U+2588): the one cell glyph used for the active
// piece, settled cells, and the NEXT preview. UTF-8 bytes; ncurses
// converts them in the UTF-8 locale set by runPlayLoop().
const char kBlock[] = "\u2588";

void drawBorder(int y, int x, int w, int h) {
  mvaddch(y, x, ACS_ULCORNER);
  mvaddch(y, x + w - 1, ACS_URCORNER);
  mvaddch(y + h - 1, x, ACS_LLCORNER);
  mvaddch(y + h - 1, x + w - 1, ACS_LRCORNER);
  for (int i = 1; i < w - 1; i++) {
    mvaddch(y, x + i, ACS_HLINE);
    mvaddch(y + h - 1, x + i, ACS_HLINE);
  }
  for (int i = 1; i < h - 1; i++) {
    mvaddch(y + i, x, ACS_VLINE);
    mvaddch(y + i, x + w - 1, ACS_VLINE);
  }
}

void drawBox(int y, int x, int w, int h, const char* label,
             const char* value) {
  drawBorder(y, x, w, h);
  mvaddstr(y + 1, x + 1, label);
  mvaddstr(y + 2, x + 1, value);
}

void drawNextPiece(int y, int x, int piece) {
  int cells[4][2];
  pieceCells(piece, 0, cells);
  for (int c = 0; c < 4; c++)
    mvaddstr(y + 1 + cells[c][1], x + 2 + cells[c][0], kBlock);
}

void draw(const Game& game, bool paused, bool quitConfirm) {
  erase();

  // Bordered 10-wide playfield on the left: settled cells, then the
  // active piece on top (same block glyph for both).
  drawBorder(0, 0, kBoardWidth + 2, kBoardHeight + 2);
  for (int y = 0; y < kBoardHeight; y++)
    for (int x = 0; x < kBoardWidth; x++)
      if (game.cellAt(y, x) != 0) mvaddstr(y + 1, x + 1, kBlock);

  int cells[4][2];
  pieceCells(game.currentPiece(), game.currentRotation(), cells);
  for (int c = 0; c < 4; c++)
    mvaddstr(game.currentRow() + 1 + cells[c][1],
             game.currentCol() + 1 + cells[c][0], kBlock);

  // Right panel, top to bottom: SCORE, LEVEL, LINES, NEXT.
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%d", game.score());
  drawBox(0, kPanelX, kPanelW, 4, "SCORE", buf);
  std::snprintf(buf, sizeof(buf), "%d", game.level());
  drawBox(5, kPanelX, kPanelW, 4, "LEVEL", buf);
  std::snprintf(buf, sizeof(buf), "%d", game.lines());
  drawBox(10, kPanelX, kPanelW, 4, "LINES", buf);
  drawBox(15, kPanelX, kPanelW, 6, "NEXT", "");
  drawNextPiece(15, kPanelX, game.nextPiece());

  if (paused) mvaddstr(9, 2, "PAUSED");
  if (quitConfirm) mvaddstr(9, 2, "QUIT? (y/n)");
  refresh();
}

void drawGameOver(const Game& game) {
  draw(game, false, false);
  mvaddstr(9, 2, "GAME OVER");
  mvaddstr(10, 2, "any key: restart, q/Esc: quit");
  refresh();
}

bool handleKey(Game& game, int ch, bool& paused, bool& quitConfirm,
               bool& quit) {
  if (quitConfirm) {
    // Any key answers the quit prompt; only y/Y quits (SPEC §3).
    if (ch == 'y' || ch == 'Y') quit = true;
    quitConfirm = false;
    return quit;
  }
  // While paused, only the pause toggle is accepted (SPEC §3).
  if (paused && ch != 'p')
    return quit;
  switch (ch) {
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

void runPlayLoop(Game& game) {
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
  while (!quit) {
    int ch = getch();
    while (ch != ERR) {
      quit = handleKey(game, ch, paused, quitConfirm, quit);
      if (quit) break;
      ch = getch();
    }
    if (quit) break;

    if (game.isGameOver()) {
      drawGameOver(game);
      timeout(-1);  // Wait for a keypress: restart, or q/Esc to quit.
      int overKey = getch();
      timeout(kFrameMs);
      if (overKey == 'q' || overKey == 27) {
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