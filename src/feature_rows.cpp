// features.cpp — see features.h.
#include "feature_rows.h"

#include "game.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <sstream>

namespace tetris
{

namespace
{

// Normalized cell set of a piece at a rotation, for orientation-class
// grouping: translate so the bounding box touches (0,0), then sort.
using CellSet = std::array<std::array<int, 2>, 4>;

CellSet normalizedCells(int piece, int rotation)
{
  int cells[4][2];
  pieceCells(piece, rotation, cells);
  int minX = cells[0][0], minY = cells[0][1];
  for (int c = 1; c < 4; c++)
  {
    minX = std::min(minX, cells[c][0]);
    minY = std::min(minY, cells[c][1]);
  }

  CellSet out;
  for (int c = 0; c < 4; c++)
    out[c] = {cells[c][0] - minX, cells[c][1] - minY};
  std::sort(out.begin(), out.end());
  return out;
}

// Canonical orientation classes per piece, computed lazily.
// gOrientClass[piece][rotation] = class index 0..3.
std::array<std::array<int, 4>, kPieceCount> gOrientClass;
bool gOrientReady = false;

void buildOrientTable()
{
  for (int p = 0; p < kPieceCount; p++)
  {
    std::vector<CellSet> seen;
    for (int r = 0; r < 4; r++)
    {
      CellSet cells = normalizedCells(p, r);
      int cls = 0;
      bool found = false;
      for (size_t i = 0; i < seen.size(); i++)
      {
        if (seen[i] == cells)
        {
          cls = static_cast<int>(i);
          found = true;
          break;
        }
      }

      if (!found)
      {
        cls = static_cast<int>(seen.size());
        seen.push_back(cells);
      }

      gOrientClass[p][r] = cls;
    }
  }

  gOrientReady = true;
}

int clampInt(int value, int lo, int hi)
{
  return value < lo ? lo : (value > hi ? hi : value);
}

}  // namespace

int numOrientClasses(int piece)
{
  if (!gOrientReady) buildOrientTable();
  piece = clampInt(piece, 0, kPieceCount - 1);
  int maxClass = 0;
  for (int r = 0; r < 4; r++)
    maxClass = std::max(maxClass, gOrientClass[piece][r]);
  return maxClass + 1;
}

int orientClass(int piece, int rotation)
{
  if (!gOrientReady) buildOrientTable();
  piece = clampInt(piece, 0, kPieceCount - 1);
  rotation = ((rotation % 4) + 4) % 4;
  return gOrientClass[piece][rotation];
}

int leftEdgeColumn(int piece, int col, int rotation)
{
  int cells[4][2];
  pieceCells(piece, rotation, cells);
  int minX = cells[0][0];
  for (int c = 1; c < 4; c++)
    minX = std::min(minX, cells[c][0]);
  return clampInt(col + minX, 0, kBoardWidth - 1);
}

void extractSpawnFeatures(const Game& game, FeatureRow& row)
{
  row.piece = game.currentPiece();
  row.next = game.nextPiece();
  row.level = game.level();

  // Column heights: 18 - (topmost occupied row), 0 when empty.
  int heights[10] = {0};
  int holes = 0;
  for (int x = 0; x < kBoardWidth; x++)
  {
    int top = kBoardHeight;  // first occupied row from the top
    bool seenFilled = false;
    for (int y = 0; y < kBoardHeight; y++)
    {
      if (game.cellAt(y, x) != 0)
      {
        if (top == kBoardHeight) top = y;
        seenFilled = true;
      }
      else if (seenFilled)
      {
        holes++;  // empty cell with a filled cell above it
      }
    }

    heights[x] = top == kBoardHeight ? 0 : kBoardHeight - top;
  }

  for (int x = 0; x < 10; x++) row.heights[x] = heights[x];
  row.holes = holes;

  int bump = 0;
  for (int x = 0; x + 1 < 10; x++)
    bump += std::abs(heights[x] - heights[x + 1]);
  row.bump = bump;
}

void lockLabel(int piece, int col, int rotation, FeatureRow& row)
{
  row.orient = orientClass(piece, rotation);
  row.hcol = leftEdgeColumn(piece, col, rotation);
}

std::string ohClass(int orient, int hcol)
{
  std::string out;
  out += static_cast<char>('0' + clampInt(orient, 0, 9));
  out += static_cast<char>('0' + clampInt(hcol, 0, 9));
  return out;
}

std::string ohClass(const FeatureRow& row)
{
  return ohClass(row.orient, row.hcol);
}

std::string rowToCsv(const FeatureRow& row)
{
  std::ostringstream os;
  os << row.piece << ',' << row.next;
  for (int x = 0; x < 10; x++) os << ',' << row.heights[x];
  os << ',' << row.holes << ',' << row.bump;
  os << ',' << row.level << ',' << row.orient << ',' << row.hcol;
  os << ',' << row.lines;
  return os.str();
}

namespace
{

bool parseInt(const std::string& text, int& out)
{
  if (text.empty()) return false;
  try
  {
    size_t used = 0;
    long value = std::stol(text, &used);
    if (used != text.size()) return false;
    out = static_cast<int>(value);
    return true;
  }

  catch (const std::exception&)
  {
    return false;
  }
}

}  // namespace

bool csvToRow(const std::string& line, FeatureRow& row)
{
  std::vector<std::string> fields;
  std::string field;
  for (char c : line)
  {
    if (c == ',')
    {
      fields.push_back(field);
      field.clear();
    }
    else
    {
      field += c;
    }
  }

  fields.push_back(field);
  // Strip a trailing CR (CRLF input) and require the fixed width.
  if (!fields.empty() && !fields.back().empty() &&
      fields.back().back() == '\r')
    fields.back().pop_back();
  if (fields.size() != 18) return false;

  int values[18];
  for (size_t i = 0; i < fields.size(); i++)
    if (!parseInt(fields[i], values[i])) return false;

  row.piece = clampInt(values[0], 0, kPieceCount - 1);
  row.next = clampInt(values[1], 0, kPieceCount - 1);
  for (int x = 0; x < 10; x++) row.heights[x] = clampInt(values[2 + x], 0, kBoardHeight);
  row.holes = clampInt(values[12], 0, kBoardHeight * kBoardWidth);
  row.bump = std::max(0, values[13]);
  row.level = clampInt(values[14], 0, kMaxLevel);
  row.orient = clampInt(values[15], 0, 3);
  // Legacy label bug fix: horizontal alignment was prompted 0-14 but the
  // board is 10 wide; clamp to the physical column range (schema doc §1).
  row.hcol = clampInt(values[16], 0, kBoardWidth - 1);
  row.lines = clampInt(values[17], 0, 4);
  return true;
}

}  // namespace tetris