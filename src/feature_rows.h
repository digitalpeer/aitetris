// features.h — training feature extraction (WP3/WP4).
//
// One FeatureRow = one piece placement: 14 features observed at spawn
// (piece, next, 10 column heights, holes, bumpiness) plus the label
// (canonical orientation class + final left-edge column) recorded at
// lock. Schema decisions: docs/training-schema.md.
#ifndef TETRIS_FEATURES_H
#define TETRIS_FEATURES_H

#include <string>
#include <vector>

namespace tetris
{

class Game;

// Number of distinct canonical orientations of a piece. Canonical
// orientation = equivalence class of pieceCells(piece, rotation) under
// translation. O=1, I/S/Z=2, L/J/T=4.
int numOrientClasses(int piece);

// Canonical orientation class (0-based, ordered by first appearance
// among rotations 0..3) of a piece at a rotation.
int orientClass(int piece, int rotation);

// Final left-edge board column of a piece locked at (col, rotation).
int leftEdgeColumn(int piece, int col, int rotation);

struct FeatureRow
{
  // Features (captured at spawn, before player input).
  int piece = 0;
  int next = 0;
  int heights[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  int holes = 0;
  int bump = 0;
  // Label (recorded at lock).
  int orient = 0;  // canonical orientation class 0..3
  int hcol = 0;    // final left-edge column 0..9
  // Outcome columns (rich superset for future filtering/weighting).
  int level = 0;
  int lines = 0;  // rows cleared by this piece, 0..4
};

// Board-derived features of the piece about to be played: per-column
// heights, covered-hole count, bumpiness. Fills piece/next/heights/
// holes/bump/level; label fields are left untouched.
void extractSpawnFeatures(const Game& game, FeatureRow& row);

// Label side of a locked piece: fills orient + hcol.
void lockLabel(int piece, int col, int rotation, FeatureRow& row);

// Two-digit "OH" class string: orient digit then hcol digit.
std::string ohClass(int orient, int hcol);
std::string ohClass(const FeatureRow& row);

// CSV (de)serialization. One row per line, 18 fixed columns:
// piece,next,h0..h9,holes,bump,level,orient,hcol,lines (SPEC §6).
// csvToRow clamps legacy label bugs (hcol 0-14 -> 0-9, see schema doc).
std::string rowToCsv(const FeatureRow& row);
bool csvToRow(const std::string& line, FeatureRow& row);

}  // namespace tetris

#endif  // TETRIS_FEATURES_H