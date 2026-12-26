// mirror_augment.cpp — mirror augmentation (feedback §5).
//
// Doubles a training CSV with left-right mirrored rows: reverse
// h0..h9, mirror hcol (10 - footprintWidth - hcol) and remap the orient
// class for chiral pieces (S<->Z, J<->L) via the rotation table. The
// teacher value (scoreBoard) is mirror-invariant, so a mirrored row is a
// valid (state -> label) pair: it teaches the board-mirror symmetry the
// tree would otherwise have to rediscover through splits. The learning
// curve is strictly improving with data, so doubling is a cheap win.
//
// usage: mirror_augment <inSession> <outSession> [--eval]
//   --eval: input rows are evaluator rows (board -> grade in hcol):
//           mirror the board only (hcol holds the grade, not a column).
//
// The output session's training.csv is rewritten from scratch.
#include "mirror.h"
#include "runlog.h"
#include "session.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{

void printMap(const tetris::MirrorMap& m)
{
  std::printf("mirror map: piece ->");
  for (int p = 0; p < tetris::kPieceCount; p++)
    std::printf(" %d", m.piece[p]);
  std::printf("\norient class map (piece:class -> mirrored class):");
  for (int p = 0; p < tetris::kPieceCount; p++)
  {
    const int n = tetris::numOrientClasses(p);
    for (int k = 0; k < n; k++)
      std::printf(" %d:%d->%d", p, k, m.orientClass[p][k]);
  }

  std::printf("\nfootprint widths:");
  for (int p = 0; p < tetris::kPieceCount; p++)
  {
    const int n = tetris::numOrientClasses(p);
    for (int k = 0; k < n; k++)
      std::printf(" %d:%d=%d", p, k, m.footprintWidth[p][k]);
  }

  std::printf("\n");
}

}  // namespace

int main(int argc, char** argv)
{
  std::string inName;
  std::string outName;
  bool evalMode = false;
  for (int i = 1; i < argc; i++)
  {
    const std::string a = argv[i];
    if (a == "--eval")
      evalMode = true;
    else if (inName.empty())
      inName = a;
    else if (outName.empty())
      outName = a;
    else
    {
      std::fprintf(stderr, "mirror_augment: unexpected argument '%s'\n",
                   a.c_str());
      return 2;
    }
  }

  if (inName.empty() || outName.empty())
  {
    std::fprintf(stderr,
                 "usage: mirror_augment <inSession> <outSession> [--eval]\n");
    return 2;
  }

  tetris::runlogInit("mirror_augment");
  tetris::runlog("args in=%s out=%s eval=%d", inName.c_str(),
                 outName.c_str(), static_cast<int>(evalMode));

  if (!tetris::isValidSessionName(inName) ||
      !tetris::isValidSessionName(outName))
  {
    std::fprintf(stderr, "mirror_augment: invalid session name\n");
    return 2;
  }

  const std::vector<tetris::FeatureRow> rows =
      tetris::loadTrainingRows(inName);
  if (rows.empty())
  {
    std::fprintf(stderr, "mirror_augment: session '%s' has no rows\n",
                 inName.c_str());
    return 1;
  }

  const tetris::MirrorMap m = tetris::buildMirrorMap();
  if (!m.valid)
  {
    std::fprintf(stderr, "mirror_augment: mirror map invalid\n");
    return 1;
  }

  printMap(m);

  // Rewrite the output dataset from scratch: original + mirrored rows,
  // interleaved (each mirrored pair adjacent).
  tetris::ensureSession(outName);
  std::FILE* out = std::fopen(tetris::trainingCsvPath(outName).c_str(),
                              "w");
  if (out == nullptr)
  {
    std::fprintf(stderr, "mirror_augment: cannot write '%s'\n",
                 tetris::trainingCsvPath(outName).c_str());
    return 1;
  }

  std::size_t written = 0;
  for (const tetris::FeatureRow& row : rows)
  {
    std::fprintf(out, "%s\n", tetris::rowToCsv(row).c_str());
    written++;
    tetris::FeatureRow mirrored = row;
    if (evalMode)
      tetris::mirrorHeights(mirrored);  // board-only mirror
    else
      tetris::mirrorRow(m, mirrored);
    std::fprintf(out, "%s\n", tetris::rowToCsv(mirrored).c_str());
    written++;
  }

  std::fclose(out);

  std::printf("mirror_augment: %zu rows -> %zu written -> session '%s' "
              "(%s)\n",
              rows.size(), written, outName.c_str(),
              tetris::trainingCsvPath(outName).c_str());
  tetris::runlog("done in=%zu written=%zu path=%s", rows.size(), written,
                 tetris::trainingCsvPath(outName).c_str());
  return 0;
}