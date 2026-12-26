// mirror.h — left-right mirror maps for pieces and orientation classes.
//
// The game is mirror-symmetric: mirroring a board left-right and
// mirroring the pieces (S<->Z, J<->L; I/O/T are self-mirror) yields an
// equally valid trajectory, and the teacher value (scoreBoard) is
// mirror-invariant. mirror_augment.cpp uses these maps to double a
// training CSV with mirrored (state -> label) pairs (feedback §5).
//
// All maps are derived at runtime from the rotation table (pieceCells)
// and the canonical orientation classes (orientClass), so they stay
// correct if the piece table ever changes.
#ifndef TETRIS_MIRROR_H
#define TETRIS_MIRROR_H

#include "feature_rows.h"
#include "game.h"

#include <algorithm>

namespace tetris
{

// Normalize a 4-cell set to the origin (min x, min y -> 0).
inline void normalizeCells(int cells[4][2])
{
  int minX = cells[0][0];
  int minY = cells[0][1];
  for (int c = 1; c < 4; c++)
  {
    minX = std::min(minX, cells[c][0]);
    minY = std::min(minY, cells[c][1]);
  }

  for (int c = 0; c < 4; c++)
  {
    cells[c][0] -= minX;
    cells[c][1] -= minY;
  }
}

// True when two 4-cell sets are equal (same coordinate frame).
inline bool sameCellSet(const int a[4][2], const int b[4][2])
{
  for (int c = 0; c < 4; c++)
  {
    bool found = false;
    for (int d = 0; d < 4 && !found; d++)
      if (a[c][0] == b[d][0] && a[c][1] == b[d][1])
        found = true;
    if (!found)
      return false;
  }

  return true;
}

// Reflected (left-right) copy of a piece's cells at a rotation,
// normalized to the origin: x -> (w-1)-x within the piece's box width.
inline void reflectedCells(int piece, int rotation, int out[4][2])
{
  int cells[4][2];
  pieceCells(piece, rotation, cells);
  int w = 0;
  for (int c = 0; c < 4; c++)
    w = std::max(w, cells[c][0] + 1);
  for (int c = 0; c < 4; c++)
  {
    out[c][0] = (w - 1) - cells[c][0];
    out[c][1] = cells[c][1];
  }

  normalizeCells(out);
}

// Mirrored-piece index per piece (0..kPieceCount-1): S<->Z, J<->L,
// I/O/T self-mirror. Derived by matching the reflected rot-0 cell set
// of each piece against the rot-0 cell set of every piece.
inline void mirrorPieceMap(int out[kPieceCount])
{
  for (int p = 0; p < kPieceCount; p++)
  {
    int refl[4][2];
    reflectedCells(p, 0, refl);
    int found = -1;
    for (int q = 0; q < kPieceCount && found < 0; q++)
    {
      int target[4][2];
      pieceCells(q, 0, target);
      normalizeCells(target);
      if (sameCellSet(refl, target))
        found = q;
    }

    out[p] = found;
  }
}

// Full mirror map for training rows. `orientClass[p][k]` gives the
// mirrored orient class of piece p in class k; `footprintWidth[p][k]`
// gives the piece's footprint column count in class k (mirror preserves
// it, so the mirrored piece has the same width).
struct MirrorMap
{
  int piece[kPieceCount];               // piece -> mirrored piece
  int orientClass[kPieceCount][4];      // [piece][class] -> mirrored class
  int footprintWidth[kPieceCount][4];   // [piece][class] -> width
  bool valid = false;                   // maps consistent + involutive
};

inline MirrorMap buildMirrorMap()
{
  MirrorMap m{};
  mirrorPieceMap(m.piece);

  for (int p = 0; p < kPieceCount; p++)
    for (int k = 0; k < 4; k++)
      m.orientClass[p][k] = -1;

  for (int p = 0; p < kPieceCount; p++)
  {
    const int q = m.piece[p];
    for (int r = 0; r < 4; r++)
    {
      const int k = orientClass(p, r);
      if (k < 0 || k >= 4)
        continue;

      // Footprint width of p in class k (maxX-minX+1 of the box cells);
      // every rotation of a class must agree (same shape up to
      // translation).
      int cells[4][2];
      pieceCells(p, r, cells);
      int minX = cells[0][0];
      int maxX = cells[0][0];
      for (int c = 1; c < 4; c++)
      {
        minX = std::min(minX, cells[c][0]);
        maxX = std::max(maxX, cells[c][0]);
      }

      const int width = maxX - minX + 1;
      if (m.footprintWidth[p][k] == 0)
        m.footprintWidth[p][k] = width;
      else if (m.footprintWidth[p][k] != width)
        m.valid = false;

      if (m.orientClass[p][k] >= 0)
        continue;  // already filled by another rotation of the class

      // Find the rotation r' of the mirrored piece q whose cell set
      // equals the reflection of p's cells at r (both normalized).
      int refl[4][2];
      reflectedCells(p, r, refl);
      int bestR = -1;
      for (int rp = 0; rp < 4 && bestR < 0; rp++)
      {
        int qcells[4][2];
        pieceCells(q, rp, qcells);
        normalizeCells(qcells);
        if (sameCellSet(refl, qcells))
          bestR = rp;
      }

      if (bestR >= 0)
        m.orientClass[p][k] = orientClass(q, bestR);
      else
        m.valid = false;
    }
  }

  // Validity: every (piece, class) mapped, maps involutive, and the
  // mirrored piece's footprint width matches.
  m.valid = true;
  for (int p = 0; p < kPieceCount; p++)
  {
    if (m.piece[p] < 0 || m.piece[p] >= kPieceCount)
      m.valid = false;
    else if (m.piece[m.piece[p]] != p)
      m.valid = false;
    for (int k = 0; k < numOrientClasses(p); k++)
    {
      if (m.orientClass[p][k] < 0)
        m.valid = false;
      else if (m.footprintWidth[p][k] !=
               m.footprintWidth[m.piece[p]][m.orientClass[p][k]])
        m.valid = false;
    }
  }

  return m;
}

// Reverse the per-column heights of a row in place (board-only mirror:
// used for evaluator rows, where hcol holds a grade digit, not a board
// column, so no piece/orient/hcol remap applies).
inline void mirrorHeights(FeatureRow& row)
{
  int heights[10];
  for (int i = 0; i < 10; i++)
    heights[i] = row.heights[9 - i];
  for (int i = 0; i < 10; i++)
    row.heights[i] = heights[i];
}

// Mirror a training row in place (classifier semantics): piece/next
// mapped, heights reversed, orient class remapped, hcol mirrored via
// 10 - footprintWidth - hcol. Outcome columns (level, lines) and the
// board-derived holes/bump are mirror-invariant and stay as-is.
inline void mirrorRow(const MirrorMap& m, FeatureRow& row)
{
  const int p = row.piece;
  const int k = row.orient;
  mirrorHeights(row);
  row.piece = m.piece[p];
  row.next = m.piece[row.next];
  row.orient = m.orientClass[p][k];
  row.hcol = 10 - m.footprintWidth[p][k] - row.hcol;
}

}  // namespace tetris

#endif  // TETRIS_MIRROR_H