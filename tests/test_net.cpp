// test_net.cpp — the hand-written MLP (Catch2).
//
// Covers the four claims docs/nn-plan.md makes about the net core:
// it can overfit (memorise) a small dataset, its plain-text weights
// round-trip bit-identically, its orientation head is masked exactly
// (illegal classes get zero gradient), and training is deterministic
// for a fixed seed. Plus the trainNet() file contract: model.net +
// model.train.log written, the tree's artifacts left in place (both
// model types coexist in a session).
#include "feature_rows.h"
#include "net.h"
#include "net_model.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

namespace
{

// 64 structured rows: piece/next cycle, heights/holes/bump vary with
// the row index, labels are deterministic functions of the features.
// Enough signal for the MLP to memorise; small enough to train in ms.
std::vector<tetris::FeatureRow> syntheticRows(int n)
{
  std::vector<tetris::FeatureRow> rows(n);
  for (int i = 0; i < n; i++)
  {
    tetris::FeatureRow& r = rows[i];
    r.piece = i % 7;
    r.next = (i + 1) % 7;
    r.heights[0] = i % 20;
    r.heights[1] = (i * 3) % 20;
    r.holes = i % 5;
    r.bump = i % 8;
    r.orient = i % tetris::numOrientClasses(r.piece);
    r.hcol = i % 10;
  }

  return rows;
}

// One full-batch training pass; returns the mean per-sample loss.
double trainEpochs(tetris::Mlp& net, const std::vector<tetris::FeatureRow>& rows,
                   int epochs, int batchSize, double lr)
{
  double lossSum = 0.0;
  long long n = 0;
  int seen = 0;
  for (int e = 0; e < epochs; e++)
  {
    for (const auto& r : rows)
    {
      double x[tetris::kNetInputs];
      tetris::netFeatures(r, x);
      lossSum += net.sampleGradients(x, r.orient,
                                     tetris::numOrientClasses(r.piece),
                                     r.hcol, 1.0 / batchSize);
      n++;
      seen++;
      if (seen == batchSize)
      {
        net.adamStep(lr);
        seen = 0;
      }
    }
  }

  if (seen > 0)
    net.adamStep(lr);

  return n ? lossSum / (double)n : 0.0;
}

}  // namespace

TEST_CASE("Mlp overfits 64 structured rows", "[net]")
{
  const std::vector<tetris::FeatureRow> rows = syntheticRows(64);
  tetris::Mlp net(16, 42u);
  const double finalLoss = trainEpochs(net, rows, 1200, 8, 0.1);

  // Memorisation: loss must collapse well below chance (~3.2 = mean
  // ln(orient classes) + ln(10) for the hcol head). Threshold kept
  // loose on purpose — the point is "learns", not "converges to
  // machine precision".
  REQUIRE(finalLoss < 0.1);

  // And the memorised model predicts every training label exactly.
  long long ok = 0;
  for (const auto& r : rows)
  {
    double x[tetris::kNetInputs];
    tetris::netFeatures(r, x);
    double ol[tetris::kOrientHeads], hl[tetris::kHcolHeads];
    net.forward(x, ol, hl);
    const int m = tetris::numOrientClasses(r.piece);
    int bestO = 0;
    for (int i = 1; i < m; i++)
      if (ol[i] > ol[bestO])
        bestO = i;

    int bestC = 0;
    for (int c = 1; c < tetris::kHcolHeads; c++)
      if (hl[c] > hl[bestC])
        bestC = c;

    if (bestO == r.orient && bestC == r.hcol)
      ok++;
  }

  REQUIRE(ok == 64);
}

TEST_CASE("save/load round-trip is bit-identical", "[net]")
{
  const char* path = "/tmp/aitetris_test_net_weights.txt";
  tetris::Mlp a(8, 7u);

  // Move the weights somewhere non-trivial first.
  trainEpochs(a, syntheticRows(32), 20, 8, 0.01);
  REQUIRE(a.saveText(path));

  tetris::Mlp b;
  REQUIRE(b.loadText(path));
  REQUIRE(b.hidden() == 8);
  REQUIRE(b.params().size() == a.params().size());
  for (size_t i = 0; i < a.params().size(); i++)
    REQUIRE(a.params()[i] == b.params()[i]);  // exact, not approximate

  // Same input -> bit-identical logits through both nets.
  tetris::FeatureRow r;
  r.piece = 3;
  r.next = 5;
  r.heights[4] = 7;
  r.holes = 2;
  r.bump = 3;
  double x[tetris::kNetInputs];
  tetris::netFeatures(r, x);
  double oa[tetris::kOrientHeads], ha[tetris::kHcolHeads];
  double ob[tetris::kOrientHeads], hb[tetris::kHcolHeads];
  a.forward(x, oa, ha);
  b.forward(x, ob, hb);
  for (int i = 0; i < tetris::kOrientHeads; i++)
    REQUIRE(oa[i] == ob[i]);

  for (int i = 0; i < tetris::kHcolHeads; i++)
    REQUIRE(ha[i] == hb[i]);

  std::remove(path);
}

TEST_CASE("orientation masking zeroes illegal-class gradients", "[net]")
{
  tetris::Mlp net(8, 1u);
  net.zeroGradients();

  tetris::FeatureRow r;
  r.piece = 0;  // O piece: exactly one legal orientation
  r.next = 0;
  double x[tetris::kNetInputs];
  tetris::netFeatures(r, x);
  net.sampleGradients(x, 0, 2, 3, 1.0);  // claims 2 legal orient classes

  // grads layout for hidden=8: [W1 8*26][b1 8][Wo 4*8][bo 4][Wh 10*8][bh 10]
  const std::vector<double>& g = net.gradients();
  const size_t woStart = 8 * tetris::kNetInputs + 8;
  // Wo rows for classes 2 and 3 (illegal when m=2) must be exactly 0.
  for (int h = 0; h < 8; h++)
  {
    REQUIRE(g[woStart + 2 * 8 + h] == 0.0);
    REQUIRE(g[woStart + 3 * 8 + h] == 0.0);
  }

  // bo[2], bo[3] likewise.
  const size_t boStart = woStart + 4 * 8;
  REQUIRE(g[boStart + 2] == 0.0);
  REQUIRE(g[boStart + 3] == 0.0);

  // ...while the legal classes (0, 1) generally do move.
  bool anyLegal = false;
  for (int h = 0; h < 8; h++)
    if (g[woStart + h] != 0.0 || g[woStart + 8 + h] != 0.0)
      anyLegal = true;

  REQUIRE(anyLegal);
}

TEST_CASE("training is deterministic for a fixed seed", "[net]")
{
  const std::vector<tetris::FeatureRow> rows = syntheticRows(128);

  tetris::Mlp a(12, 999u);
  trainEpochs(a, rows, 30, 16, 0.01);
  tetris::Mlp b(12, 999u);
  trainEpochs(b, rows, 30, 16, 0.01);

  REQUIRE(a.params().size() == b.params().size());
  for (size_t i = 0; i < a.params().size(); i++)
    REQUIRE(a.params()[i] == b.params()[i]);
}

TEST_CASE("trainNet writes model files and leaves the tree's in place", "[net]")
{
  char tmpl[] = "/tmp/aitetris_test_net_dir_XXXXXX";
  const char* dir = mkdtemp(tmpl);
  REQUIRE(dir != nullptr);
  const std::string d(dir);

  // A tree + rules file must survive net training (both coexist).
  {
    std::FILE* f = std::fopen((d + "/model.tree").c_str(), "wb");
    REQUIRE(f != nullptr);
    std::fwrite("stale", 1, 5, f);
    std::fclose(f);
    std::FILE* f2 = std::fopen((d + "/rules.txt").c_str(), "wb");
    REQUIRE(f2 != nullptr);
    std::fwrite("stale", 1, 5, f2);
    std::fclose(f2);
  }

  tetris::NetTrainOptions opts;
  opts.hidden = 8;
  opts.epochs = 30;
  opts.batchSize = 32;
  opts.lr = 0.01;
  opts.valFraction = 0.1;
  opts.seed = 5u;

  const tetris::NetTrainResult res =
      tetris::trainNet(syntheticRows(200), d, "model", opts);
  REQUIRE(res.ok);
  REQUIRE(res.weightsPath == d + "/model.net");
  REQUIRE(res.rowsVal > 0);
  REQUIRE(res.epochsDone == 30);

  // Training must actually reduce loss. Regression guard: the OpenMP
  // gradient reduce once zeroed its per-thread buffers before summing
  // them, making training a no-op while every structural assertion
  // still passed. Compare the trained model against the same-seed
  // untrained initialization on the training rows.
  {
    auto meanLoss = [](tetris::Mlp& net,
                       const std::vector<tetris::FeatureRow>& rows) {
      double sum = 0.0;
      for (const auto& r : rows)
      {
        double x[tetris::kNetInputs];
        tetris::netFeatures(r, x);
        sum += net.sampleLoss(x, r.orient,
                              tetris::numOrientClasses(r.piece), r.hcol);
      }
      return rows.empty() ? 0.0 : sum / (double)rows.size();
    };
    const std::vector<tetris::FeatureRow> rows = syntheticRows(200);
    tetris::Mlp fresh(opts.hidden, opts.seed);
    const double initLoss = meanLoss(fresh, rows);
    tetris::Mlp trained(opts.hidden, opts.seed);
    REQUIRE(trained.loadText(d + "/model.net"));
    REQUIRE(meanLoss(trained, rows) < initLoss);
  }

  // Model files written, tree artifacts left in place (coexistence).
  std::FILE* f = std::fopen((d + "/model.net").c_str(), "rb");
  REQUIRE(f != nullptr);
  std::fclose(f);
  f = std::fopen((d + "/model.train.log").c_str(), "rb");
  REQUIRE(f != nullptr);
  std::fclose(f);
  f = std::fopen((d + "/model.tree").c_str(), "rb");
  REQUIRE(f != nullptr);
  std::fclose(f);
  f = std::fopen((d + "/rules.txt").c_str(), "rb");
  REQUIRE(f != nullptr);
  std::fclose(f);

  // The trained weights classify through the seam, with legal digits.
  tetris::NetPredictor pred(d + "/model.net");
  REQUIRE(pred.alive());
  for (const auto& r : syntheticRows(20))
  {
    const std::string cls = pred.classify(r);
    REQUIRE(cls.size() == 2);
    const int o = cls[0] - '0';
    const int c = cls[1] - '0';
    REQUIRE(o >= 0);
    REQUIRE(o < tetris::numOrientClasses(r.piece));
    REQUIRE(c >= 0);
    REQUIRE(c < 10);
  }

  std::remove((d + "/model.net").c_str());
  std::remove((d + "/model.train.log").c_str());
  std::remove((d + "/model.tree").c_str());
  std::remove((d + "/rules.txt").c_str());
  std::remove(tmpl);
}

TEST_CASE("netOptionsForSession reads model.opts; env wins", "[net]")
{
  char tmpl[] = "/tmp/aitetris_test_net_opts_XXXXXX";
  const char* root = mkdtemp(tmpl);
  REQUIRE(root != nullptr);
  const std::string d(root);

  // Isolate the sessions root and clear inherited env overrides.
  setenv("AITETRIS_SESSIONS", root, 1);
  const char* envNames[] = {"AITETRIS_NET_HIDDEN", "AITETRIS_NET_EPOCHS",
                            "AITETRIS_NET_BATCH", "AITETRIS_NET_LR",
                            "AITETRIS_NET_SEED"};
  for (const char* n : envNames)
    unsetenv(n);

  REQUIRE(mkdir((d + "/s1").c_str(), 0755) == 0);
  {
    std::ofstream opts(d + "/s1/model.opts");
    REQUIRE(opts.good());
    opts << "# per-session net options\n"
         << "hidden=7\nepochs=9\nbatch=64\nlr=0.05\nseed=42\n"
         << "bogus=ignored\n";
  }

  tetris::NetTrainOptions o = tetris::netOptionsForSession("s1");
  REQUIRE(o.hidden == 7);
  REQUIRE(o.epochs == 9);
  REQUIRE(o.batchSize == 64);
  REQUIRE(o.lr == Catch::Approx(0.05));
  REQUIRE(o.seed == 42u);

  // Env overrides win over the file.
  setenv("AITETRIS_NET_HIDDEN", "999", 1);
  o = tetris::netOptionsForSession("s1");
  REQUIRE(o.hidden == 999);
  unsetenv("AITETRIS_NET_HIDDEN");

  // Unknown session (no file) -> compiled defaults.
  o = tetris::netOptionsForSession("no-such-session");
  REQUIRE(o.hidden == 32);
  REQUIRE(o.epochs == 20);

  for (const char* n : envNames)
    unsetenv(n);
  unsetenv("AITETRIS_SESSIONS");
  std::remove((d + "/s1/model.opts").c_str());
  rmdir((d + "/s1").c_str());
  std::remove(tmpl);
}
