// net.h — the deliberately tiny hand-written MLP (docs/SPEC.md §11).
//
// Architecture: 26 inputs -> `hidden` tanh units -> two softmax heads:
//   - orientation head: 4 logits, masked per piece to the legal class
//     count (O=1, I/S/Z=2, L/J/T=4 — see numOrientClasses());
//   - final-column head: 10 logits (left-edge board column).
// Loss = sum of the two cross-entropies. Optimizer: hand-written Adam.
// No dependencies, no BLAS: plain doubles in flat vectors, readable
// enough to teach backprop from (the project ethos — cf. echo.ls/smb1-
// ace, where a 4-input perceptron lives inside SMB1's RAM).
//
// Input layout (kNetInputs = 26): one-hot piece (7) + one-hot next (7)
// + heights[10]/20 + holes/10 + bumpiness/20 (each clamped to [0,1]).
#ifndef TETRIS_NET_H
#define TETRIS_NET_H

#include <string>
#include <vector>

namespace tetris
{

struct FeatureRow;

constexpr int kNetInputs = 26;
constexpr int kOrientHeads = 4;  // max canonical orientation count (L/J/T)
constexpr int kHcolHeads = 10;   // final left-edge board columns

// Packs a FeatureRow's spawn features into the fixed input vector.
// Out-of-range piece/next values one-hot to nothing (all-zero), matching
// the tree path's out-of-domain clamping philosophy.
void netFeatures(const FeatureRow& row, double x[kNetInputs]);

// One dense MLP with two output heads. Parameters live in a single flat
// row-major vector (params_), mirrored 1:1 by gradients_, Adam-m1 and
// Adam-m2:
//   W1[hidden][kNetInputs]  b1[hidden]
//   Wo[kOrientHeads][hidden]  bo[kOrientHeads]
//   Wh[kHcolHeads][hidden]   bh[kHcolHeads]
class Mlp
{
 public:
  // Default ctor: empty net (hidden 0), filled by loadText().
  Mlp() = default;

  // Deterministic init: weights ~ U(-1/sqrt(fanIn), +1/sqrt(fanIn))
  // from a seeded xorshift generator, biases zero — the same seed and
  // data always train to the same weights (test_net checks this).
  Mlp(int hidden, unsigned seed);

  int hidden() const
  {
    return hidden_;
  }

  // Logits for one input vector (no state changes).
  void forward(const double x[kNetInputs], double orientLogits[kOrientHeads],
               double hcolLogits[kHcolHeads]) const;

  // Cross-entropy loss of one sample, gradients untouched — used for
  // validation scoring. The orientation head is masked to the first
  // `legalOrient` logits: classes >= legalOrient contribute nothing by
  // construction of the softmax (an O piece has exactly one legal
  // orientation, so its orientation loss is identically zero).
  double sampleLoss(const double x[kNetInputs], int orient, int legalOrient,
                    int hcol) const;

  // Forward + backward for one sample; accumulates gradients scaled by
  // gradScale (callers pass 1/batchSize) and returns the sample loss.
  // gradOut: optional accumulation buffer with the same flat layout as
  // gradients(); nullptr accumulates into the member grads_. The OpenMP
  // training path hands each worker thread its own buffer.
  double sampleGradients(const double x[kNetInputs], int orient,
                         int legalOrient, int hcol, double gradScale,
                         double* gradOut = nullptr);

  // One Adam update on the accumulated gradients; clears them.
  void adamStep(double lr);

  void zeroGradients();

  // Add a gradient buffer into the master accumulation. OpenMP training
  // path: worker threads fill thread-local buffers, the trainer reduces
  // them into grads_ before each Adam step.
  void addGradients(const std::vector<double>& add);

  // Parameter/gradient access for tests (flat layout above).
  const std::vector<double>& params() const
  {
    return params_;
  }

  // Mutable overload (tests: finite-difference gradient checks).
  std::vector<double>& params() { return params_; }

  const std::vector<double>& gradients() const
  {
    return grads_;
  }

  // Plain-text weights: section headers, then one number per line at
  // full double precision (%.17g), so a save/load round-trip is
  // bit-identical. Human-readable on purpose — same spirit as the
  // tree's rules.txt.
  bool saveText(const std::string& path) const;
  bool loadText(const std::string& path);

 private:
  // Parameter offsets within params_ for a given hidden size.
  struct Offsets
  {
    std::size_t w1 = 0;    // hidden * kNetInputs
    std::size_t b1 = 0;    // hidden
    std::size_t wo = 0;    // kOrientHeads * hidden
    std::size_t bo = 0;    // kOrientHeads
    std::size_t wh = 0;    // kHcolHeads * hidden
    std::size_t bh = 0;    // kHcolHeads
    std::size_t total = 0;
  };

  static Offsets offsetsFor(int hidden);

  int hidden_ = 0;
  std::vector<double> params_;  // W1, b1, Wo, bo, Wh, bh (flat)
  std::vector<double> grads_;   // same layout as params_
  std::vector<double> adamM_;   // first moments
  std::vector<double> adamV_;   // second moments
  unsigned long long stepCount_ = 0;
};

}  // namespace tetris

#endif  // TETRIS_NET_H
