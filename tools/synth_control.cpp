// Positive control: can the splithalf machinery learn a KNOWN function of
// the features? Generates synthetic rows where the label is a simple
// axis-aligned function, then runs the same train/test split.
#include "c45.h"
#include "feature_rows.h"
#include "runlog.h"
#include "session.h"

#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
  const long N = argc > 1 ? std::atol(argv[1]) : 50000;
  const int mode = argc > 2 ? std::atoi(argv[2]) : 0;
  // mode 0: hcol = h5 % 10, orient = 0
  // mode 1: hcol = (h0 < 5) ? 0 : 9, orient = (h5 > 10) ? 1 : 0
  std::mt19937 rng(42);
  std::vector<tetris::FeatureRow> rows;
  rows.reserve(N);
  std::uniform_int_distribution<int> pd(0, 6), nd(0, 6);
  std::uniform_int_distribution<int> hd(0, 20), holeD(0, 4);
  for (long i = 0; i < N; i++)
  {
    tetris::FeatureRow r{};
    r.piece = pd(rng);
    r.next = nd(rng);
    for (int c = 0; c < 10; c++)
      r.heights[c] = hd(rng);
    r.holes = holeD(rng);
    r.bump = (mode == 3) ? (rng() % 8) : 0;
    r.level = 0;
    if (mode == 0)
    {
      r.orient = 0;
      r.hcol = r.heights[5] % 10;
    }
    else if (mode == 1)
    {
      r.orient = (r.heights[5] > 10) ? 1 : 0;
      r.hcol = (r.heights[0] < 5) ? 0 : 9;
    }
    else if (mode == 2)
    {
      // argmin-heights: teacher-like column comparison function
      r.orient = 0;
      int bestC = 0;
      for (int c = 1; c < 10; c++)
        if (r.heights[c] < r.heights[bestC])
          bestC = c;
      r.hcol = bestC;
    }
    else if (mode == 3)
    {
      // argmin with tie->leftmost, plus orient depends on bump parity
      r.orient = r.bump % 2;
      int bestC = 0;
      for (int c = 1; c < 10; c++)
        if (r.heights[c] < r.heights[bestC])
          bestC = c;
      r.hcol = bestC;
    }

    r.lines = 0;
    rows.push_back(r);
  }

  std::shuffle(rows.begin(), rows.end(), rng);
  const size_t half = rows.size() / 2;
  std::vector<tetris::FeatureRow> A(rows.begin(), rows.begin() + half);
  std::vector<tetris::FeatureRow> B(rows.begin() + half, rows.end());

  tetris::ensureSession("learn_exp");
  const std::string dir = tetris::sessionDir("learn_exp");
  tetris::C45Tools tools;
  std::string toolsErr;
  if (!tetris::findC45Tools(tools, toolsErr))
  {
    std::fprintf(stderr, "%s\n", toolsErr.c_str());
    return 2;
  }

  const tetris::TrainResult tr = tetris::trainC45(tools, A, dir, "model");
  if (!tr.ok)
  {
    std::fprintf(stderr, "training failed: %s\n", tr.err.c_str());
    return 2;
  }

  tetris::Predictor predictor(tools, dir, "model");
  long ok = 0;
  for (const auto& r : B)
    if (predictor.classify(r) == tetris::ohClass(r))
      ok++;
  long okA = 0;
  for (const auto& r : A)
    if (predictor.classify(r) == tetris::ohClass(r))
      okA++;
  std::printf("synthetic mode=%d N=%ld heldout=%.2f%% insample=%.2f%%\n",
              mode, N, 100.0 * ok / B.size(), 100.0 * okA / A.size());
  return 0;
}
