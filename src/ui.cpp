// ui.cpp — ncurses rendering + input mapping.
// This is the ONLY file in the project that includes ncurses.
#include "ui.h"

#include <ncurses.h>

#include <algorithm>
#include <atomic>
#include <clocale>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "audio.h"
#include "c45.h"
#include "classify.h"
#include "feature_rows.h"
#include "game.h"
#include "net_model.h"
#include "placement.h"
#include "runlog.h"
#include "score_history.h"
#include "session.h"
#include "train_history.h"

#include <cstring>
#include <dirent.h>
#include <iostream>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace tetris
{

namespace
{

// Frame period for the ~59.73 fps gravity clock (ms).
const int kFrameMs = 16;

// Training-time estimates are NOT hard-coded constants: they come from
// the machine-level calibration history (src/train_history.h). Every
// successful run appends its wall time to ~/.aitetris/train-history.jsonl
// and the next run predicts from that (log-log power-law fit). The old
// fixed ms-per-case constants lied by 100x+ on real datasets (user
// complaint 2026-12-30: "~60s estimated", ~9000s actual) because the
// trainer's cost is superlinear in rows and machine-dependent.

// Right-panel geometry (panel layout: SCORE / LEVEL / LINES / NEXT).
// The whole play layout — bordered board (kBoardWidth*2 + 2 cols),
// a 2-col gutter, then the kPanelW-wide panel — is centred in the
// terminal every frame (user feedback 2026-12-25: gameplay was not
// centred like the menus).
const int kPanelW = 10;
const int kPlayTotalW = kBoardWidth * 2 + 2 + 2 + kPanelW;  // 34 cols
const int kPlayTotalH = kBoardHeight + 2;                   // 20 rows

// Per-piece dithered textures (user feedback 2026-12-25: classic pieces have
// a per-type "rock" characteristic — they are not plain solid fill).
// Every game cell occupies two terminal columns so cells render square;
// each glyph pair repeats for every cell of its piece. Indexed by
// PieceType (game.h enum order: I, O, T, S, Z, J, L).
// Per-piece cell textures. Each game cell is two terminal columns wide,
// so a "rock" is a two-char pair. User feedback 2026-12-26 (round 2):
// matching the reference ncurses-tetris look means a dark screen with
// COLOURED checkerboard pieces, so cells are drawn as ACS_CKBOARD pairs
// tinted per type on black (see drawPieceCell); the solid-glyph strings
// below remain only as the no-colour fallback path.
const char* const kPieceGlyphs[kPieceCount] = {
    "\u2588\u2588",  // I
    "\u2588\u2588",  // O
    "\u2588\u2588",  // T
    "\u2588\u2588",  // S
    "\u2588\u2588",  // Z
    "\u2588\u2588",  // J
    "\u2588\u2588",  // L
};

// Dark-screen palette (user request 2026-12-26: look like the reference
// ncurses-tetris screenshot — black screen, coloured pieces). Pair 1 is
// the text pair (light glyphs on black); pairs 2..8 tint the seven piece
// types the way the reference tints its board.
bool g_color = false;

// Current-mode label (user request 2026-12-25): drawn embedded in the
// board's top border during train/autoplay modes; empty = normal play
// (nothing shown). Set by runTrainLoop/runAutoplayLoop, cleared after.
std::string g_modeLabel;

// Sound-toggle flash (user rule 2026-12-26): pressing 's' briefly shows
// a centred "SOUND ON/OFF" confirmation over the board; empty or
// expired = nothing drawn.
std::string g_soundFlash;
std::chrono::steady_clock::time_point g_soundFlashUntil{};

// The 's' key (user rule 2026-12-26: sound off by default) works in every
// interactive mode: play/train reach it through handleKey, autoplay through
// its own key loop. Toggling on (re)starts the theme; off stops it and
// silences SFX; a brief centred flash confirms the new state.
void toggleSoundFromKey()
{
  const bool on = audio::toggle();
  if (on)
    audio::musicStart();
  else
    audio::musicStop();
  g_soundFlash = on ? "SOUND ON" : "SOUND OFF";
  g_soundFlashUntil =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
}

void initColors()
{
  if (!has_colors())
    return;
  start_color();
  use_default_colors();
  const bool wide = COLORS >= 256;
  (void)wide;
  // Text pair: light glyphs on black (reference: plain light text on a
  // dark screen). User rule (2026-12-25): the app MUST control both
  // glyph and background colors — do not leave either to the theme.
  init_pair(1, COLOR_WHITE, COLOR_BLACK);
  // Piece pairs 2..8, indexed PieceI..PieceL: classic tetris hues on the
  // black background, mirroring the reference's coloured cells.
  init_pair(2, COLOR_CYAN, COLOR_BLACK);    // I
  init_pair(3, COLOR_YELLOW, COLOR_BLACK);  // O
  init_pair(4, COLOR_MAGENTA, COLOR_BLACK); // T
  init_pair(5, COLOR_GREEN, COLOR_BLACK);   // S
  init_pair(6, COLOR_RED, COLOR_BLACK);     // Z
  init_pair(7, COLOR_BLUE, COLOR_BLACK);    // J
  init_pair(8, COLOR_WHITE, COLOR_BLACK);   // L (light grey in the ref)
  g_color = true;
  // Dark screen: erase() fills the whole terminal with this background.
  bkgd(COLOR_PAIR(1) | ' ');
}

// Colour pair for a piece type (2..8); pair 1 (plain text) when no colour.
int piecePair(int piece)
{
  return g_color ? (2 + (piece % kPieceCount)) : 1;
}

// Attribute set for ALL drawn text (user feedback 2026-12-25: the app
// must guarantee text differs from the background, not invert it). Pair 1
// pins dark-on-white regardless of the terminal theme, so visibility never
// depends on the terminal's default foreground; bold/dim/reverse are then
// pure hierarchy accents. Without colors the accents are all that remain.
int textAttr(int accents = 0)
{
  return g_color ? (COLOR_PAIR(1) | accents) : accents;
}

// One piece cell = two terminal columns of checkerboard texture, tinted
// with the piece's colour pair — the reference's draw loop (KX=2, KY=1,
// ACS_CKBOARD, per-piece colour).
void drawPieceCell(int y, int x, int piece)
{
  if (!g_color)
  {
    mvaddstr(y, x, kPieceGlyphs[piece % kPieceCount]);
    return;
  }

  attron(COLOR_PAIR(piecePair(piece)));
  mvaddch(y, x, ACS_CKBOARD);
  mvaddch(y, x + 1, ACS_CKBOARD);
  attroff(COLOR_PAIR(piecePair(piece)));
}

// Right panel: four equal 4-row boxes, one blank gutter row between
// them (rows 0-3, 5-8, 10-13, 15-18), left-aligned at the panel X.
const int kBoxH = 4;
const int kBoxY[4] = {0, 5, 10, 15};

void drawBorder(int y, int x, int w, int h)
{
  attron(textAttr(A_DIM));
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

  attroff(textAttr(A_DIM));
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
    attron(textAttr(A_BOLD));
    mvaddstr(y, x + (w - len) / 2, label);
    attroff(textAttr(A_BOLD));
  }

  attron(textAttr());
  mvaddstr(y + 1, x + 1, value);
  attroff(textAttr());
}

void drawNextPiece(int y, int x, int piece)
{
  int cells[4][2];
  pieceCells(piece, 0, cells);
  for (int c = 0; c < 4; c++)
    drawPieceCell(y + 1 + cells[c][1], x + 1 + cells[c][0] * 2, piece);
}

// Overlay status lines (PAUSED / QUIT? / GAME OVER) centred over the
// board interior: (bx, by) is its top-left cell, interiorW its width.
void drawOverlay(int bx, int by, int interiorW, const char* line1,
                 const char* line2 = nullptr)
{
  attron(textAttr(A_BOLD));
  const int len1 = static_cast<int>(std::strlen(line1));
  mvaddstr(by + kBoardHeight / 2 - 1,
           bx + (interiorW - len1) / 2, line1);
  if (line2)
  {
    const int len2 = static_cast<int>(std::strlen(line2));
    mvaddstr(by + kBoardHeight / 2,
             bx + (interiorW - len2) / 2, line2);
  }

  attroff(textAttr(A_BOLD));
}

// Top-left corner of the centred play layout (clamped to 0,0).
void playOrigin(int& ox, int& oy)
{
  const int maxy = getmaxy(stdscr), maxx = getmaxx(stdscr);
  ox = (maxx - kPlayTotalW) / 2;
  oy = (maxy - kPlayTotalH) / 2;
  if (ox < 0) ox = 0;
  if (oy < 0) oy = 0;
}

void draw(const Game& game, bool paused, bool quitConfirm)
{
  erase();

  // Centre the whole play layout in the terminal (recomputed every
  // frame, so KEY_RESIZE just works).
  int ox, oy;
  playOrigin(ox, oy);
  const int panelX = ox + kBoardWidth * 2 + 4;

  // line-flash: completed rows blink before they clear. Toggle with
  // the frame counter (~30 Hz at the ~60 fps frame loop).
  static int frameCount = 0;
  frameCount++;
  const bool flashOn = (frameCount & 1) == 0;

  // Bordered playfield on the left; each game cell is two terminal
  // columns wide (board col x -> cols 2x+1..2x+2). Board cells store
  // piece+1, so every piece type keeps its own dithered texture.
  drawBorder(oy, ox, kBoardWidth * 2 + 2, kBoardHeight + 2);

  // Title row (user request 2026-12-27: play mode gets the title
  // back, "A I T E T R I S"). Mode labels (train etc.) override it.
  std::string label = g_modeLabel.empty() ? std::string("A I T E T R I S")
                                          : g_modeLabel;
  {
    const int bw = kBoardWidth * 2 + 2;
    if (static_cast<int>(label.size()) > bw - 2)
      label.resize(static_cast<size_t>(bw - 2));
    attron(textAttr(A_BOLD));
    mvaddstr(oy, ox + (bw - static_cast<int>(label.size())) / 2, label.c_str());
    attroff(textAttr(A_BOLD));
  }

  for (int y = 0; y < kBoardHeight; y++)
  {
    const bool blink = game.flashing() && game.rowFlashing(y);
    if (blink && !flashOn)
      continue;
    for (int x = 0; x < kBoardWidth; x++)
    {
      const int v = game.cellAt(y, x);
      if (v != 0)
        drawPieceCell(oy + y + 1, ox + x * 2 + 1, (v - 1) % kPieceCount);
    }
  }

  // Active piece: suppressed while flashing — the locked piece's cells
  // are already on the board and must blink with their rows.
  if (!game.flashing())
  {
    int cells[4][2];
    pieceCells(game.currentPiece(), game.currentRotation(), cells);
    for (int c = 0; c < 4; c++)
      drawPieceCell(oy + game.currentRow() + 1 + cells[c][1],
                    ox + (game.currentCol() + cells[c][0]) * 2 + 1,
                    game.currentPiece());
  }

  // Right panel, top to bottom: SCORE, LEVEL, LINES, NEXT — equal
  // 4-row boxes with a one-row gutter between them.
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%d", game.score());
  drawBox(oy + kBoxY[0], panelX, kPanelW, kBoxH, "SCORE", buf);
  std::snprintf(buf, sizeof(buf), "%d", game.level());
  drawBox(oy + kBoxY[1], panelX, kPanelW, kBoxH, "LEVEL", buf);
  std::snprintf(buf, sizeof(buf), "%d", game.lines());
  drawBox(oy + kBoxY[2], panelX, kPanelW, kBoxH, "LINES", buf);
  drawBox(oy + kBoxY[3], panelX, kPanelW, kBoxH, "NEXT", "");
  drawNextPiece(oy + kBoxY[3], panelX, game.nextPiece());

  if (paused) drawOverlay(ox + 1, oy + 1, kBoardWidth * 2, "PAUSED");
  if (quitConfirm)
    drawOverlay(ox + 1, oy + 1, kBoardWidth * 2, "QUIT? (y/n)");
  // Sound-toggle flash (user rule 2026-12-26): brief centred
  // "SOUND ON/OFF" confirmation after pressing 's'.
  if (!g_soundFlash.empty() &&
      std::chrono::steady_clock::now() < g_soundFlashUntil)
    drawOverlay(ox + 1, oy + 1, kBoardWidth * 2, g_soundFlash.c_str());
  refresh();
}

void drawGameOver(const Game& game, bool trainMode = false)
{
  draw(game, false, false);
  int ox, oy;
  playOrigin(ox, oy);
  drawOverlay(ox + 1, oy + 1, kBoardWidth * 2, "GAME OVER",
              trainMode ? "u: undo, +/-: level, any other key: restart"
                        : "any key: restart");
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

  // While paused, only pause/quit/sound-toggle are accepted (SPEC §3).
  if (paused && ch != 'p' && ch != 'q' && ch != 's')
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
      if (game.rotateCW())
        audio::rotateSfx();
      break;
    case 'b':
    case 'z':
      if (game.rotateCCW())
        audio::rotateSfx();
      break;
    case 'p':
      paused = !paused;
      break;
    case 's':
    {
      // Sound toggle (user rule 2026-12-26: sound is off by default).
      // Same helper the autoplay loop uses: one key, every mode.
      toggleSoundFromKey();
      break;
    }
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

// Append the current score to ~/.aitetris/scores.json (user rule
// 2026-12-25: every game-over or quit records a score; set
// AITETRIS_NO_SAVE=1 to suppress, AITETRIS_DATASET=name to label runs).
void saveScoreHistory(const Game& game, const char* playerType = "human")
{
  if (std::getenv("AITETRIS_NO_SAVE"))
    return;
  const std::string path =
      std::string(std::getenv("HOME") ? std::getenv("HOME") : ".") +
      "/.aitetris/scores.json";
  auto hist = ScoreHistory::load(path);
  ScoreEntry entry;
  entry.score = game.score();
  entry.level = game.level();
  entry.timestamp = "";  // stamped by append()
  const char* dataset = std::getenv("AITETRIS_DATASET");
  entry.dataset = dataset ? dataset : "";
  entry.player_type = playerType;
  hist.append(entry);
  hist.save(path);
}

// Record the session's historical top autoplay score for one policy
// (sessions/<name>/top-scores; user request 2026-12-29: the single
// top-score column was misleading now that tree and net autoplay coexist,
// so tops are keyed by actor: search / tree / net). Suppressed by
// AITETRIS_NO_SAVE=1, same as the global score history. No-op when the
// run has no session (--policy search can play without one).
void noteAutoplayTopScore(const std::string& sessionName,
                          const std::string& policy, const Game& game)
{
  if (std::getenv("AITETRIS_NO_SAVE"))
    return;
  noteTopScore(sessionName, policy, game.score());
}

// Interactive play loop; assumes the terminal is already initialised.
// Returns when the player quits (q/Esc + y at the prompt).
// rec != nullptr: training-record mode — every locked piece appends a
// feature+label row to the session CSV (re-attached after restarts).
void playSession(Game& game, SessionRecorder* rec = nullptr)
{
  timeout(kFrameMs);  // ~60 fps frame loop drives the gravity clock.

  // retro sound (experimental): synthesized pulse-wave theme + SFX
  // via aplay. Off by default; --sound / AITETRIS_SOUND=1 / the 's'
  // key enables it (user rule 2026-12-26).
  audio::initFromEnv();
  runlog("audio: play-loop initFromEnv enabled=%d soundEnv=%s",
         (int)audio::enabled(),
         std::getenv("AITETRIS_SOUND") ? std::getenv("AITETRIS_SOUND")
                                        : "(unset)");
  audio::musicStart();

  // Train mode only: 'u' undoes the last locked piece (board, counters
  // and the session's last training row — see Game::setUndoEnabled).
  // Train mode also pins the level (user request 2026-12-27): line
  // clears never speed the game up; '-'/'='/'+' move levels manually.
  if (rec != nullptr)
  {
    game.setUndoEnabled(true);
    game.setAutoLevel(false);
  }

  bool quit = false;
  bool paused = false;
  bool quitConfirm = false;
  bool savedThisGame = false;
  int prevLines = game.lines();
  while (!quit)
  {
    int ch = getch();
    while (ch != ERR)
    {
      if (ch == 'u' && rec != nullptr && !paused && !quitConfirm &&
          game.canUndo())
      {
        // Undo the last placement: restore the board/counters and drop
        // the matching training row so the dataset never keeps it.
        game.popUndo();
        truncateLastTrainingRow(rec->name());
        runlog("undo: board restored, last training row truncated");
      }
      else if (rec != nullptr && !paused &&
               (ch == '-' || ch == '=' || ch == '+'))
      {
        // Train-mode level control (user request 2026-12-27): the
        // level no longer climbs with lines; the player sets it.
        game.changeLevel(ch == '-' ? -1 : 1);
        runlog("train: level -> %d", game.level());
      }
      else
      {
        quit = handleKey(game, ch, paused, quitConfirm, quit);
        if (quit) break;
      }

      ch = getch();
    }

    if (quit) break;

    if (game.lines() > prevLines)
    {
      audio::lineClear(game.lines() - prevLines);
      prevLines = game.lines();
    }

    if (game.isGameOver())
    {
      runlog("game over score=%d lines=%d level=%d",
             game.score(), game.lines(), game.level());
      audio::gameOver();
      drawGameOver(game, rec != nullptr);
      timeout(-1);  // Wait for a keypress: undo, restart, or q/Esc quit.
      int overKey = getch();
      timeout(kFrameMs);
      if (overKey == 'q' || overKey == 27)
      {
        quit = true;
        break;  // The quit path records the score (end-of-loop save).
      }

      if (overKey == 'u' && rec != nullptr && game.canUndo())
      {
        // Train-mode rescue (user request 2026-12-27): rewind into the
        // lost game instead of abandoning it. popUndo() clears gameOver_
        // (its defensive check only re-arms it when the spawn truly
        // cannot fit); the matching training row is truncated, so a
        // rescued run never enters the dataset, and no score-history
        // entry is written for it either.
        game.popUndo();
        truncateLastTrainingRow(rec->name());
        runlog("undo at game over: rewound into the lost game");
        prevLines = game.lines();
        continue;
      }

      // Restart: the lost game's score is recorded here (user rule
      // 2026-12-25: game over OR quit both record a score).
      saveScoreHistory(game);
      game = Game(game.startLevel());  // Restart keeps the chosen level.
      if (rec != nullptr)
      {
        rec->attach(game);  // move-assignment cleared the observer hooks
        game.setUndoEnabled(true);  // ... and the undo stack is fresh
        game.setAutoLevel(false);   // ... and the level stays pinned
      }

      prevLines = game.lines();
      audio::musicStart();
      paused = false;
      quitConfirm = false;
      savedThisGame = false;
      continue;
    }

    // Never tick while an overlay blocks play (user rule 2026-12-25:
    // if the user cannot play, the game must be frozen — quit prompt
    // included).
    if (!paused && !quitConfirm) game.tick();
    draw(game, paused, quitConfirm);
  }

  // Quitting (q/Esc, from play or the game-over screen) records the
  // score; a rescued game (train-mode 'u' at game over) leaves none.
  if (quit && !savedThisGame)
    saveScoreHistory(game);
  audio::musicStop();
}

// ---- retro startup shell (WP7) ----

enum class MenuScreen
{
  kMain,
  kLevel,
};

// Menu box geometry. Widths keep the key-binding help line fully inside
// the border (user feedback 2026-12-25: the words sat outside the box —
// the help text was as wide as the old box interior and touched the
// right border). Mouse click mapping recomputes the same constants.
const int kMenuH = 9;
const int kMainMenuW = 36;
const int kLevelMenuW = 36;

// Main-menu entries. NEW GAME leads to the level picker; EXIT leaves.
const char* const kMainItems[] = {"NEW GAME", "EXIT"};
const int kMainItemCount = 2;

// Level picker: 0-9 laid out two rows of five (classic convention).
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
  const int w = kMainMenuW, h = kMenuH;
  int y, x;
  boxOrigin(maxy, maxx, w, h, y, x);
  drawBorder(y, x, w, h);

  // Title row, blocky retro feel. Bold accent only; visibility comes from
  // textAttr()'s explicit pair, not from reverse video (user feedback
  // 2026-12-25: pin fg+bg instead of inverting them).
  const char* title = "A I T E T R I S";  // user request 2026-12-27
  attron(textAttr(A_BOLD));
  mvaddstr(y, x + (w - static_cast<int>(std::strlen(title))) / 2, title);
  attroff(textAttr(A_BOLD));

  for (int i = 0; i < kMainItemCount; i++)
  {
    const int iy = y + 2 + i * 2;
    attron(textAttr(A_REVERSE | A_BOLD));
    if (i != selected)
      attroff(A_REVERSE);
    const int len = static_cast<int>(std::strlen(kMainItems[i]));
    mvaddstr(iy, x + (w - len) / 2, kMainItems[i]);
    attroff(A_REVERSE | A_BOLD);
  }

  const char* help = "arrows:move  Enter:ok  q:quit";
  attron(textAttr(A_DIM));
  mvaddstr(y + h - 2, x + (w - static_cast<int>(std::strlen(help))) / 2,
           help);
  attroff(A_DIM);
  refresh();
}

void drawLevelMenu(int selected)
{
  erase();
  const int maxy = getmaxy(stdscr), maxx = getmaxx(stdscr);
  const int w = kLevelMenuW, h = kMenuH;
  int y, x;
  boxOrigin(maxy, maxx, w, h, y, x);
  drawBorder(y, x, w, h);

  const char* title = "START LEVEL";
  attron(textAttr(A_BOLD));
  mvaddstr(y, x + (w - static_cast<int>(std::strlen(title))) / 2, title);
  attroff(textAttr(A_BOLD));

  for (int i = 0; i <= 9; i++)
  {
    const int row = i / kLevelCols, col = i % kLevelCols;
    const int iy = y + 2 + row * 2;
    const int ix = x + 3 + col * 6;
    attron(textAttr(A_BOLD));
    if (i == selected)
      attron(A_REVERSE);
    mvprintw(iy, ix, " %d ", i);
    attroff(A_REVERSE | A_BOLD);
  }

  const char* help = "arrows:move  Enter:start  q:back";
  attron(textAttr(A_DIM));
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
  int startLevel = 0; // default: level 0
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
        const int w = kMainMenuW, h = kMenuH;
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
        const int w = kLevelMenuW, h = kMenuH;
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
      case 'a':  // A-button convention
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

// Training-record mode: normal play, but every locked piece appends a
// feature+label row to sessions/<name>/training.csv (SPEC §6).
void runTrainLoop(Game& game, const std::string& sessionName)
{
  runlog("train session=%s", sessionName.c_str());
  initTerminal();
  g_modeLabel = "TRAINING: " + sessionName;
  SessionRecorder rec(sessionName);
  rec.attach(game);
  playSession(game, &rec);
  g_modeLabel.clear();
  endwin();
}

// Human-readable duration for the progress bar ("45.2s", "12.5m", "2.5h").
static std::string humanMs(double ms)
{
  if (ms < 0)
    ms = 0;
  const double s = ms / 1000.0;
  char buf[32];
  if (s < 60.0)
    std::snprintf(buf, sizeof buf, "%.1fs", s);
  else if (s < 3600.0)
    std::snprintf(buf, sizeof buf, "%.1fm", s / 60.0);
  else
    std::snprintf(buf, sizeof buf, "%.1fh", s / 3600.0);
  return buf;
}

// Centred loading overlay: case count, progress bar, elapsed/estimate,
// and a status note. Painted by the main thread while the batch trainer
// runs on a worker thread, so loading never looks like a dead terminal.
void drawLoadProgress(size_t cases, double elapsedMs, double estMs, bool done,
                      const std::string& note, const std::string& what,
                      const std::string& provenance)
{
  const int maxy = getmaxy(stdscr), maxx = getmaxx(stdscr);
  const int w = std::max(24, std::min(72, maxx - 4));
  const int h = 5;
  const int y = std::max(0, (maxy - h) / 2);
  const int x = std::max(0, (maxx - w) / 2);
  const double frac =
      done ? 1.0 : (estMs > 0 ? std::min(0.99, elapsedMs / estMs) : 0.0);
  const int barW = w - 8;
  // Real block shapes (user request 2026-12-27): full blocks for
  // completed cells, an eighth-granularity left block for the leading
  // fractional cell (smooth sub-character progress), light shade for the
  // remaining track. UTF-8 bytes pass through ncurses unchanged in a
  // UTF-8 locale — the same glyph path the piece textures use.
  static const char* const kLeftBlocks[7] = {
      "\u258F",  // ▏ one eighth
      "\u258E",  // ▎ one quarter
      "\u258D",  // ▍ three eighths
      "\u258C",  // ▌ one half
      "\u258B",  // ▋ five eighths
      "\u258A",  // ▊ three quarters
      "\u2589",  // ▉ seven eighths
  };

  const double filled = frac * barW;
  int full = (int)filled;
  if (full > barW)
    full = barW;
  int eighths = (int)((filled - full) * 8.0 + 0.5);
  if (eighths >= 8)  // fraction rounds up into a whole cell
  {
    ++full;
    eighths = 0;
  }

  std::string bar;
  bar.reserve((size_t)barW * 3);
  int cells = full;
  for (int i = 0; i < full; ++i)
    bar += "\u2588";  // █ full block
  if (eighths > 0 && cells < barW)
  {
    bar += kLeftBlocks[eighths - 1];
    ++cells;
  }

  while (cells < barW)
  {
    bar += "\u2591";  // ░ light shade track
    ++cells;
  }

  mvprintw(y, x, "%s on %zu cases", what.c_str(), cases);
  clrtoeol();
  mvprintw(y + 1, x, "[%s] %3d%%", bar.c_str(), (int)(frac * 100));
  clrtoeol();
  // Estimate line, with provenance from the calibration history — or an
  // honest "no estimate yet" on the first run, or an overrun note once
  // elapsed passes the estimate (user complaint 2026-12-30: the bar used
  // to sit at 99% for hours behind a fixed fake estimate).
  std::string estPart;
  if (estMs <= 0.0)
    estPart = "no estimate yet (timing first run)";
  else if (!done && elapsedMs > estMs)
    estPart = "estimate exceeded \u2014 still training";
  else
    estPart = "~" + humanMs(estMs) +
              (provenance.empty() ? "" : " (" + provenance + ")");
  mvprintw(y + 2, x, "%s elapsed, %s", humanMs(elapsedMs).c_str(),
           estPart.c_str());
  clrtoeol();
  std::string shown = note;
  if ((int)shown.size() > w - 4)
    shown.resize(w - 4);
  mvprintw(y + 3, x, "%s", shown.c_str());
  clrtoeol();
  move(maxy - 1, 0);
  clrtoeol();
  refresh();
}

// Autoplay: batch-train from the session CSV, then drive the game
// autonomously — one model-guided action per piece (rotate to the goal
// orientation class, slide to the goal alignment column, then drop).
// modelBackend selects the classifier seam: "tree" (C4.5, default) or
// "net" (the hand-written MLP, docs/SPEC.md §11). Both model types may
// coexist in a session directory; the flag picks the backend.
// AITETRIS_SKIP_TRAIN=1 reuses the existing model files instead of
// retraining (protects a good tree from being overwritten).
// Retraining is skipped automatically when training.csv is older than
// the current model file (nothing new to learn); AITETRIS_FORCE_TRAIN=1
// forces a rebuild. Degrades gracefully: no rows/tools -> drop-at-spawn;
// dead predictor -> majority class. q/Esc quits; game over restarts
// automatically.
void runAutoplayLoop(Game& game, const std::string& sessionName, bool verbose,
                     bool searchActor, const std::string& modelBackend)
{
  // The actor that drives this run, for per-policy top scores: the
  // search actor needs no model, modelBackend is "tree" or "net".
  const std::string policy = searchActor ? "search" : modelBackend;

  // ---- Batch training pipeline (SPEC §6): rows -> trainer -> model ----
  // The search actor (built-in perfect player) needs no rows at all.
  const bool useNet = (modelBackend == "net");
  std::vector<FeatureRow> rows;
  if (!searchActor)
    rows = loadTrainingRows(sessionName);
  const bool skipTrain = std::getenv("AITETRIS_SKIP_TRAIN") != nullptr;
  const bool forceTrain = std::getenv("AITETRIS_FORCE_TRAIN") != nullptr;
  C45Tools tools;
  std::string toolsErr;
  const bool haveTools = findC45Tools(tools, toolsErr);
  std::unique_ptr<RowClassifier> predictor;
  std::string modelNote;
  bool doTrain = false;
  if (searchActor)
  {
    modelNote = "perfect player: 2-ply search actor (no tree)";
  }
  else if (useNet)
  {
    // Net backend: no external trainer needed — training is in-process.
    if (skipTrain || (!forceTrain && modelFresh(sessionName, "model.net")))
    {
      modelNote = skipTrain ? "skip-train: using existing model files"
                            : "model up-to-date with training.csv "
                              "(AITETRIS_FORCE_TRAIN=1 to retrain)";
      predictor.reset(
          new NetPredictor(sessionDir(sessionName) + "/model.net"));
      if (!predictor->alive())
        modelNote += " (no usable model - majority-class fallback)";
    }
    else if (rows.empty())
    {
      modelNote = "no training rows - dropping pieces at spawn";
    }
    else
    {
      doTrain = true;  // trained below, behind the progress bar
    }
  }
  else if (skipTrain || (!forceTrain && modelFresh(sessionName, "model.tree")))
  {
    modelNote = skipTrain ? "skip-train: using existing model files"
                          : "model up-to-date with training.csv "
                            "(AITETRIS_FORCE_TRAIN=1 to retrain)";
    predictor.reset(new Predictor(tools, sessionDir(sessionName), "model"));
    if (!predictor->alive())
      modelNote += " (no usable model - majority-class fallback)";
  }
  else if (rows.empty())
  {
    modelNote = "no training rows - dropping pieces at spawn";
  }
  else if (!haveTools)
  {
    modelNote = toolsErr + " - using majority-class fallback";
  }
  else
  {
    doTrain = true;  // trained below, behind the progress bar
  }

  if (verbose && !doTrain)
  {
    std::printf("aitetris autoplay - session '%s'\n", sessionName.c_str());
    std::printf("training rows: %zu\n", rows.size());
    std::printf("%s\n", modelNote.c_str());
    if (!useNet && !rows.empty())
      dumpRules(rulesTxtPath(sessionName), std::cout);
    std::printf("-- press Enter to start; q/Esc stops --\n");
    std::fflush(stdout);
    std::getchar();  // keep the dump readable before ncurses takes over
  }

  initTerminal();
  if (doTrain)
  {
    // Train on a worker thread while the main thread paints the progress
    // bar, so loading never looks like a dead terminal.
    std::atomic<bool> done{false};
    TrainResult train;
    NetTrainResult netTrain;
    const NetTrainOptions netOpts = netOptionsForSession(sessionName);
    // Estimate from the calibration history (0 = no history yet: the bar
    // then shows elapsed time only — no fake number).
    std::string estProvenance;
    const double estMs = predictTrainMs(useNet ? "net" : "c45",
                                        (long long)rows.size(),
                                        useNet ? (long long)netOpts.epochs : 0,
                                        estProvenance);
    std::thread worker([&]
    {
      if (useNet)
        netTrain = trainNet(rows, sessionDir(sessionName), "model", netOpts);
      else
        train = trainC45(tools, rows, sessionDir(sessionName), "model");
      done.store(true);
    });
    const auto t0 = std::chrono::steady_clock::now();
    const std::string what = useNet ? "Training neural net" : "Training C4.5";
    while (!done.load())
    {
      const double elapsed =
          std::chrono::duration<double, std::milli>(
              std::chrono::steady_clock::now() - t0)
              .count();
      drawLoadProgress(rows.size(), elapsed, estMs, false,
                       useNet ? "net training in progress"
                              : "trainer running in background",
                       what, estProvenance);
      std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }

    worker.join();
    const double totalMs =
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0)
            .count();
    // Calibration: record this run's wall time so the next one can
    // predict (src/train_history.h). Successful runs only — a failed
    // run's timing says nothing about the trainer's real throughput.
    if ((useNet && netTrain.ok) || (!useNet && train.ok))
    {
      TrainHistoryRec histRec;
      histRec.backend = useNet ? "net" : "c45";
      histRec.rows = (long long)rows.size();
      histRec.epochs = useNet ? (long long)netTrain.epochsDone : 0;
      histRec.hidden = useNet ? (long long)netOpts.hidden : 0;
      const char* ompEnv = std::getenv("OMP_NUM_THREADS");
      histRec.threads = (ompEnv != nullptr) ? std::atoi(ompEnv) : 0;
      histRec.ms = (long long)totalMs;
      recordTrainHistory(histRec);
    }

    if (useNet)
    {
      if (netTrain.ok)
      {
        predictor.reset(new NetPredictor(netTrain.weightsPath));
        modelNote = "model trained on " +
                    std::to_string(netTrain.rowsIn) + " rows (mlp hidden=" +
                    std::to_string(netOpts.hidden) + ", " +
                    std::to_string(netTrain.epochsDone) + " epochs), "
                    "backend=net (weights: " + netTrain.weightsPath +
                    ", loss curve: " + netTrain.logPath + ")";
      }
      else
      {
        modelNote = "net training failed (" + netTrain.err +
                    ") - using majority-class fallback";
      }
    }
    else if (train.ok)
    {
      predictor.reset(new Predictor(tools, sessionDir(sessionName), "model"));
      modelNote = "model trained on " + std::to_string(train.casesUsed) +
                  " cases (" + train.trainer + "), backend=c45"
                  " (rules: " + rulesTxtPath(sessionName) + ")";
    }
    else
    {
      modelNote = "training failed (" + train.err +
                  ") - using majority-class fallback";
    }

    drawLoadProgress(rows.size(), totalMs, estMs, true, modelNote, what,
                     estProvenance);
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
  }

  const std::string fallbackClass = majorityClass(rows);
  runlog("autoplay session=%s rows=%zu backend=%s model=%s", sessionName.c_str(),
         rows.size(), searchActor ? "search" : modelBackend.c_str(),
         modelNote.c_str());
  // Search actor: asterisks mark an algorithm name, not a session name
  // (user request 2026-12-26); also keeps the label within the board's
  // top border (20 chars) so it is never truncated. The net backend gets
  // a compact "[n]" tag for the same reason: "AUTOPLAY[n]: name" fits
  // the 20-char border interior for session names up to 8 chars.
  g_modeLabel = searchActor
                    ? "*Search Alg*"
                    : (useNet ? "AUTOPLAY[n]: " + sessionName
                              : "AUTOPLAY: " + sessionName);

  // AITETRIS_AUTOPLAY_TRACE=1 logs one line per piece to stderr: the
  // predicted class and the goal actually applied, plus the real placement
  // at lock. =2 also logs every autoplay action (frame, piece, col, rot)
  // for diagnosing placement/twitch quirks. Diagnostic aid for
  // autoplay-quality investigations.
  const char* traceEnv = std::getenv("AITETRIS_AUTOPLAY_TRACE");
  const int trace = traceEnv ? std::atoi(traceEnv) : 0;

  // ---- Per-piece goal state, driven by the spawn hook ----
  int goalOrient = 0;
  int goalHcol = 0;
  bool newPiece = false;
  int rotTries = 0;
  int moveTries = 0;
  TieBreaker tb(12345);  // search-actor tie-break (deterministic)

  // Opening-search hybrid (TODO: two-ply lookahead at play time):
  // AITETRIS_OPENING_SEARCH=N plays the first N pieces of each game
  // with the exhaustive 2-ply search, then falls back to the tree for
  // the rest of the game. 0 (default) = pure tree actor.
  const char* openingEnv = std::getenv("AITETRIS_OPENING_SEARCH");
  const int openingSearchN = openingEnv ? std::atoi(openingEnv) : 0;
  int openingCount = 0;  // pieces played under the hybrid, this game

  // Classify the currently-spawned piece and set the goal. Invalid or
  // missing classes clamp to "drop at spawn" (neutral best effort).
  auto applyGoal = [&](const Game& g)
  {
    FeatureRow row;
    extractSpawnFeatures(g, row);
    std::string cls;
    const bool useSearch =
        searchActor || (openingSearchN > 0 && openingCount < openingSearchN);
    if (useSearch && !searchActor)
      openingCount++;
    if (useSearch)
    {
      // Built-in perfect player: exhaustive 2-ply search over every
      // legal placement; the goal is expressed in the same orient/hcol
      // coordinates the tree path uses.
      const Placement tp = chooseBestTeacher(g, g.lines(), tb);
      const int rot = rotationAfterPresses(g, tp.presses);
      cls = std::to_string(orientClass(g.currentPiece(), rot)) +
            std::to_string(leftEdgeColumn(g.currentPiece(), tp.col, rot));
    }
    else if (predictor && predictor->alive())
      cls = predictor->classify(row);
    int a = -1;
    int b = -1;
    auto decode = [](const std::string& c, int& outA, int& outB)
    {
      if (c.size() == 2 && c[0] >= '0' && c[0] <= '9' &&
          c[1] >= '0' && c[1] <= '9')
      {
        outA = c[0] - '0';
        outB = c[1] - '0';
        return true;
      }

      return false;
    };

    if (!decode(cls, a, b) && !decode(fallbackClass, a, b))
    {
      a = -1;
      b = -1;
    }

    const int nOrient = numOrientClasses(g.currentPiece());
    if (a < 0 || a >= nOrient)
      a = orientClass(g.currentPiece(), 0);
    if (b < 0)
      b = leftEdgeColumn(g.currentPiece(), g.currentCol(), 0);
    goalOrient = a;
    goalHcol = b;
    newPiece = true;
    runlog("spawn piece=%d next=%d cls=%s predictor=%d goalOrient=%d "
           "goalHcol=%d",
           g.currentPiece(), g.nextPiece(), cls.c_str(),
           predictor ? (int)predictor->alive() : -1, goalOrient, goalHcol);
    if (trace >= 1)
      std::fprintf(stderr,
                   "spawn piece=%d next=%d cls=%s predictor=%d "
                   "goalOrient=%d goalHcol=%d\n",
                   g.currentPiece(), g.nextPiece(), cls.c_str(),
                   predictor ? (int)predictor->alive() : -1, goalOrient,
                   goalHcol);
  };

  auto attachHooks = [&]()
  {
    game.onSpawn = [&](const Game& g) { applyGoal(g); };
    // Per-lock line always goes to the run log (file); the stderr trace
    // stays behind AITETRIS_AUTOPLAY_TRACE for live watching.
    game.onLock = [&](int piece, int col, int rotation, int rows)
    {
      runlog("lock piece=%d col=%d rot=%d orient=%d hcol=%d rows=%d",
             piece, col, rotation, orientClass(piece, rotation),
             leftEdgeColumn(piece, col, rotation), rows);
      if (trace >= 1)
        std::fprintf(stderr,
                     "lock piece=%d col=%d rot=%d orient=%d hcol=%d rows=%d\n",
                     piece, col, rotation,
                     orientClass(piece, rotation),
                     leftEdgeColumn(piece, col, rotation), rows);
    };
  };

  timeout(kFrameMs);
  attachHooks();
  applyGoal(game);  // seed the piece spawned by the Game constructor

  // retro sound (experimental): same hooks as playSession.
  audio::initFromEnv();
  runlog("audio: autoplay-loop initFromEnv enabled=%d soundEnv=%s",
         (int)audio::enabled(),
         std::getenv("AITETRIS_SOUND") ? std::getenv("AITETRIS_SOUND")
                                        : "(unset)");
  audio::musicStart();

  bool quit = false;
  bool savedThisGame = false;
  int overPause = 0;
  long frame = 0;
  int prevLines = game.lines();
  const int kActionEvery = 2;  // act every N frames (pacing knob)

  while (!quit)
  {
    int ch = getch();
    while (ch != ERR)
    {
      if (ch == 's')
      {
        toggleSoundFromKey();  // sound toggle works in every mode
        ch = getch();
        continue;
      }

      if (ch == 'q' || ch == 27)
      {
        quit = true;
        break;
      }

      ch = getch();
    }

    if (quit)
      break;

    if (game.lines() > prevLines)
    {
      audio::lineClear(game.lines() - prevLines);
      prevLines = game.lines();
    }

    frame++;
    if (overPause > 0)
    {
      if (--overPause == 0)
      {
        game = Game(game.startLevel());
        openingCount = 0;  // fresh game: the hybrid applies again
        attachHooks();  // move-assignment cleared the observer hooks
        applyGoal(game);
        savedThisGame = false;
        prevLines = game.lines();
        audio::musicStart();
      }
    }
    else if (game.isGameOver())
    {
      runlog("autoplay game over score=%d lines=%d level=%d",
             game.score(), game.lines(), game.level());
      audio::gameOver();
      drawGameOver(game);
      if (!savedThisGame)
      {
        saveScoreHistory(game, "autoplay");
        noteAutoplayTopScore(sessionName, policy, game);
        savedThisGame = true;
      }

      overPause = 60;  // ~1 s pause, then the machine restarts
    }
    else
    {
      if (newPiece)
      {
        rotTries = 0;
        moveTries = 0;
        newPiece = false;
        // Place the piece instantly at its goal. Autoplay knows the
        // placement up front; animating the horizontal slide frame by
        // frame made wide pieces (the I-piece especially) strobe left
        // and right before gravity took over.
        for (int i = 0; i < 8 &&
                     orientClass(game.currentPiece(),
                                 game.currentRotation()) != goalOrient;
             i++)
          if (!game.rotateCW())
            break;
        for (int i = 0; i < 24; i++)
        {
          const int curLeft = leftEdgeColumn(
              game.currentPiece(), game.currentCol(), game.currentRotation());
          if (curLeft == goalHcol)
            break;
          // Compare the footprint's left edge with the goal, NOT the box
          // origin: rotated pieces (vertical I) have a min-x offset inside
          // their bounding box, so currentCol and the left edge differ and
          // an origin-based test oscillates around the goal (user report
          // 2026-12-26: I-piece "shaking bar" for a couple of seconds).
          if (curLeft < goalHcol)
          {
            if (!game.moveRight())
              break;
          }
          else if (!game.moveLeft())
            break;
        }
      }

      if ((frame % kActionEvery) == 0 && !game.flashing())
      {
        const int piece = game.currentPiece();
        if (trace >= 2)
          std::fprintf(stderr,
                       "act frame=%ld piece=%d col=%d rot=%d orient=%d "
                       "goalOrient=%d goalHcol=%d\n",
                       frame, piece, game.currentCol(),
                       game.currentRotation(), orientClass(piece,
                                                           game.currentRotation()),
                       goalOrient, goalHcol);
        const int curOrient = orientClass(piece, game.currentRotation());
        if (curOrient != goalOrient && rotTries < 8)
        {
          game.rotateCW();
          rotTries++;
        }
        else
        {
          const int curLeft = leftEdgeColumn(piece, game.currentCol(),
                                             game.currentRotation());
          if (curLeft != goalHcol && moveTries < 24)
          {
            // Left-edge comparison, same reason as the spawn placement.
            if (curLeft < goalHcol)
              game.moveRight();
            else
              game.moveLeft();
            moveTries++;
          }
          else
          {
            game.softDrop();  // oriented + aligned: let it fall
          }
        }
      }

      game.tick();
      draw(game, false, false);
    }
  }

  if (!savedThisGame)
  {
    saveScoreHistory(game, "autoplay");
    noteAutoplayTopScore(sessionName, policy, game);
  }

  g_modeLabel.clear();
  audio::musicStop();
  endwin();
}

}  // namespace tetris
