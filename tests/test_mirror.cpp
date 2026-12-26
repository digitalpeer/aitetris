// test_mirror.cpp — mirror map properties (Catch2).
//
// The mirror maps (src/mirror.h) drive the §5 mirror augmentation:
// piece index mapping (S<->Z, J<->L, I/O/T self-mirror), orient-class
// remap, and footprint-width preservation. These tests pin the maps'
// algebraic properties and verify the teacher value (scoreBoard) is
// mirror-invariant end-to-end through real board states.
#include "feature_rows.h"
#include "game.h"
#include "mirror.h"
#include "placement.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("mirror piece map is an involution over the piece table")
{
  int mm[tetris::kPieceCount];
  tetris::mirrorPieceMap(mm);
  for (int p = 0; p < tetris::kPieceCount; p++)
  {
    REQUIRE(mm[p] >= 0);
    REQUIRE(mm[p] < tetris::kPieceCount);
    REQUIRE(mm[mm[p]] == p);
  }

  // Piece table order is I,O,T,S,Z,J,L: chiral pairs swap, the
  // symmetric pieces are self-mirror.
  REQUIRE(mm[0] == 0);  // I
  REQUIRE(mm[1] == 1);  // O
  REQUIRE(mm[2] == 2);  // T
  REQUIRE(mm[3] == 4);  // S <-> Z
  REQUIRE(mm[4] == 3);
  REQUIRE(mm[5] == 6);  // J <-> L
  REQUIRE(mm[6] == 5);
}

TEST_CASE("mirror map is consistent and width-preserving")
{
  const tetris::MirrorMap m = tetris::buildMirrorMap();
  REQUIRE(m.valid);
  for (int p = 0; p < tetris::kPieceCount; p++)
  {
    const int n = tetris::numOrientClasses(p);
    for (int k = 0; k < n; k++)
    {
      REQUIRE(m.orientClass[p][k] >= 0);
      REQUIRE(m.orientClass[p][k] < tetris::numOrientClasses(m.piece[p]));
      REQUIRE(m.footprintWidth[p][k] ==
              m.footprintWidth[m.piece[p]][m.orientClass[p][k]]);
    }
  }
}

TEST_CASE("mirrored rows round-trip to the identity")
{
  const tetris::MirrorMap m = tetris::buildMirrorMap();
  REQUIRE(m.valid);
  for (int p = 0; p < tetris::kPieceCount; p++)
  {
    const int n = tetris::numOrientClasses(p);
    for (int k = 0; k < n; k++)
    {
      for (int hcol = 0; hcol <= 10 - m.footprintWidth[p][k]; hcol++)
      {
        tetris::FeatureRow row;
        row.piece = p;
        row.next = (p + 1) % tetris::kPieceCount;
        row.orient = k;
        row.hcol = hcol;
        for (int i = 0; i < 10; i++)
          row.heights[i] = i;
        row.holes = 1;
        row.bump = 2;
        row.level = 3;
        row.lines = 4;

        tetris::mirrorRow(m, row);
        tetris::mirrorRow(m, row);

        REQUIRE(row.piece == p);
        REQUIRE(row.next == (p + 1) % tetris::kPieceCount);
        REQUIRE(row.orient == k);
        REQUIRE(row.hcol == hcol);
        REQUIRE(row.holes == 1);
        REQUIRE(row.bump == 2);
        REQUIRE(row.level == 3);
        REQUIRE(row.lines == 4);
        for (int i = 0; i < 10; i++)
          REQUIRE(row.heights[i] == i);
      }
    }
  }
}

TEST_CASE("mirror preserves the teacher value end-to-end")
{
  // S locked at col 0 and Z locked at col 7 are mirror images: the
  // extracted feature rows must match up to the height reversal, and
  // scoreBoard (mirror-invariant by construction of the heuristic) must
  // agree exactly.
  tetris::Game a(0, 42);
  a.debugSetCurrent(3, 0, 0, 0);  // S, col 0
  int spawnsA = 0;
  a.onSpawn = [&spawnsA](const tetris::Game&) { spawnsA++; };
  tetris::Game b(0, 42);
  b.debugSetCurrent(4, 7, 0, 0);  // Z, col 7
  int spawnsB = 0;
  b.onSpawn = [&spawnsB](const tetris::Game&) { spawnsB++; };

  dropOne(a, spawnsA);
  dropOne(b, spawnsB);
  tetris::FeatureRow fa;
  tetris::FeatureRow fb;
  tetris::extractSpawnFeatures(a, fa);
  tetris::extractSpawnFeatures(b, fb);

  // Heights are mirror images of each other.
  for (int i = 0; i < 10; i++)
    REQUIRE(fa.heights[i] == fb.heights[9 - i]);
  REQUIRE(fa.holes == fb.holes);
  REQUIRE(fa.bump == fb.bump);
  REQUIRE(scoreBoard(a, 0) == scoreBoard(b, 0));
}
