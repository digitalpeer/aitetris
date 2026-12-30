// net.cpp — see net.h. Hand-written MLP: forward, masked cross-entropy
// backward, Adam, plain-text weights. Everything is plain doubles.
#include "net.h"

#include "feature_rows.h"
#include "game.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace tetris
{

namespace
{

// Seeded xorshift32: deterministic weight init (test_net relies on it
// for the determinism check — no std::random_device anywhere).
struct XorShift
{
  unsigned s;

  explicit XorShift(unsigned seed) : s(seed ? seed : 1u)
  {
  }

  unsigned next()
  {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }

  // Uniform in [-1, 1).
  double uniform()
  {
    return 2.0 * ((double)(next() >> 8) / 8388608.0) - 1.0;
  }
};

double clamp01(double v)
{
  return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
}

// Cross-entropy of target `target` under logits[0..n); stable softmax.
// Returns the loss and (optionally) fills probs with the softmax.
double crossEntropy(const double* logits, int n, int target,
                    double* probs)
{
  double maxLogit = logits[0];
  for (int i = 1; i < n; i++)
    maxLogit = std::max(maxLogit, logits[i]);

  double sum = 0.0;
  for (int i = 0; i < n; i++)
  {
    probs[i] = std::exp(logits[i] - maxLogit);
    sum += probs[i];
  }

  // Normalize in place: callers use probs[] as the true softmax
  // distribution (d logits = probs - onehot), so it must sum to 1.
  const double inv = 1.0 / sum;
  for (int i = 0; i < n; i++)
    probs[i] *= inv;

  double p = probs[target];
  if (p < 1e-300)
    p = 1e-300;

  return -std::log(p);
}

// Hidden-activation scratch, one buffer per thread. forward() runs on
// OpenMP worker threads during parallel training, so a shared member
// would race; thread-local storage makes it safe everywhere.
thread_local std::vector<double> tHid;

}  // namespace

void netFeatures(const FeatureRow& row, double x[kNetInputs])
{
  for (int i = 0; i < kNetInputs; i++)
    x[i] = 0.0;

  // One-hot piece and next (out-of-range values one-hot to nothing).
  if (row.piece >= 0 && row.piece < kPieceCount)
    x[row.piece] = 1.0;

  if (row.next >= 0 && row.next < kPieceCount)
    x[kPieceCount + row.next] = 1.0;

  // Board features, scaled to [0,1]: heights/20, holes/10, bump/20.
  for (int c = 0; c < 10; c++)
    x[2 * kPieceCount + c] = clamp01((double)row.heights[c] / 20.0);

  x[2 * kPieceCount + 10] = clamp01((double)row.holes / 10.0);
  x[2 * kPieceCount + 11] = clamp01((double)row.bump / 20.0);
}

Mlp::Offsets Mlp::offsetsFor(int hidden)
{
  Offsets o;
  o.w1 = 0;
  o.b1 = o.w1 + (std::size_t)hidden * kNetInputs;
  o.wo = o.b1 + hidden;
  o.bo = o.wo + (std::size_t)kOrientHeads * hidden;
  o.wh = o.bo + kOrientHeads;
  o.bh = o.wh + (std::size_t)kHcolHeads * hidden;
  o.total = o.bh + kHcolHeads;
  return o;
}

Mlp::Mlp(int hidden, unsigned seed) : hidden_(hidden)
{
  const Offsets o = offsetsFor(hidden);
  params_.assign(o.total, 0.0);
  grads_.assign(o.total, 0.0);
  adamM_.assign(o.total, 0.0);
  adamV_.assign(o.total, 0.0);

  // U(-1/sqrt(fanIn), +1/sqrt(fanIn)) on the weight matrices; biases
  // stay zero (the classic trick: symmetry is already broken by the
  // random weights).
  XorShift rng(seed);
  const double s1 = 1.0 / std::sqrt((double)kNetInputs);
  const double sh = 1.0 / std::sqrt((double)(hidden > 0 ? hidden : 1));
  for (std::size_t i = 0; i < (std::size_t)hidden * kNetInputs; i++)
    params_[o.w1 + i] = rng.uniform() * s1;

  for (std::size_t i = 0; i < (std::size_t)kOrientHeads * hidden; i++)
    params_[o.wo + i] = rng.uniform() * sh;

  for (std::size_t i = 0; i < (std::size_t)kHcolHeads * hidden; i++)
    params_[o.wh + i] = rng.uniform() * sh;
}

void Mlp::forward(const double x[kNetInputs], double orientLogits[kOrientHeads],
                  double hcolLogits[kHcolHeads]) const
{
  const Offsets o = offsetsFor(hidden_);
  if ((int)tHid.size() < hidden_)
    tHid.assign(hidden_, 0.0);

  // Hidden: tanh(W1 x + b1).
  for (int h = 0; h < hidden_; h++)
  {
    double a = params_[o.b1 + h];
    const double* w = &params_[o.w1 + (std::size_t)h * kNetInputs];
    for (int i = 0; i < kNetInputs; i++)
      a += w[i] * x[i];

    tHid[h] = std::tanh(a);
  }

  // Orientation head (all 4 logits; masking happens in the loss).
  for (int oc = 0; oc < kOrientHeads; oc++)
  {
    double a = params_[o.bo + oc];
    const double* w = &params_[o.wo + (std::size_t)oc * hidden_];
    for (int h = 0; h < hidden_; h++)
      a += w[h] * tHid[h];

    orientLogits[oc] = a;
  }

  // Final-column head.
  for (int c = 0; c < kHcolHeads; c++)
  {
    double a = params_[o.bh + c];
    const double* w = &params_[o.wh + (std::size_t)c * hidden_];
    for (int h = 0; h < hidden_; h++)
      a += w[h] * tHid[h];

    hcolLogits[c] = a;
  }
}

double Mlp::sampleLoss(const double x[kNetInputs], int orient,
                       int legalOrient, int hcol) const
{
  double ol[kOrientHeads], hl[kHcolHeads];
  forward(x, ol, hl);

  const int m = std::max(1, std::min(legalOrient, kOrientHeads));
  double probs[std::max(kOrientHeads, kHcolHeads)];
  double loss = 0.0;
  loss += crossEntropy(ol, m, std::max(0, std::min(orient, m - 1)),
                       probs);
  loss += crossEntropy(hl, kHcolHeads, std::max(0, std::min(hcol, kHcolHeads - 1)),
                       probs);
  return loss;
}

double Mlp::sampleGradients(const double x[kNetInputs], int orient,
                             int legalOrient, int hcol, double gradScale,
                             double* gradOut)
{
  // Accumulation target: the caller's buffer (OpenMP worker thread) or
  // the member grads_ (sequential path / tests).
  double* dst = gradOut != nullptr ? gradOut : grads_.data();
  const Offsets o = offsetsFor(hidden_);
  double ol[kOrientHeads], hl[kHcolHeads];
  forward(x, ol, hl);

  const int m = std::max(1, std::min(legalOrient, kOrientHeads));
  const int oTarget = std::max(0, std::min(orient, m - 1));
  const int hTarget = std::max(0, std::min(hcol, kHcolHeads - 1));

  // d(loss)/d(logits) for both heads, pre-scaled by gradScale. Illegal
  // orientation classes get exactly zero gradient — the mask is exact,
  // not approximate (test_net checks this). Stack scratch: no per-sample
  // heap allocation (240M samples per 300-epoch run).
  double dOrient[kOrientHeads], dHcol[kHcolHeads];
  double probs[std::max(kOrientHeads, kHcolHeads)];
  double loss = 0.0;
  loss += crossEntropy(ol, m, oTarget, probs);
  for (int i = 0; i < m; i++)
    dOrient[i] = (probs[i] - (i == oTarget ? 1.0 : 0.0)) * gradScale;

  loss += crossEntropy(hl, kHcolHeads, hTarget, probs);
  for (int i = 0; i < kHcolHeads; i++)
    dHcol[i] = (probs[i] - (i == hTarget ? 1.0 : 0.0)) * gradScale;

  // Output biases.
  for (int i = 0; i < m; i++)
    dst[o.bo + i] += dOrient[i];

  for (int i = 0; i < kHcolHeads; i++)
    dst[o.bh + i] += dHcol[i];

  // Output weight matrices, and the shared dhid accumulation.
  const double* hid = tHid.data();  // forward() filled it (same thread)
  for (int h = 0; h < hidden_; h++)
  {
    double dhid = 0.0;
    for (int i = 0; i < m; i++)
    {
      dst[o.wo + (std::size_t)i * hidden_ + h] += dOrient[i] * hid[h];
      dhid += params_[o.wo + (std::size_t)i * hidden_ + h] * dOrient[i];
    }

    for (int c = 0; c < kHcolHeads; c++)
    {
      dst[o.wh + (std::size_t)c * hidden_ + h] += dHcol[c] * hid[h];
      dhid += params_[o.wh + (std::size_t)c * hidden_ + h] * dHcol[c];
    }

    // tanh'(a) = 1 - tanh(a)^2, then the input layer.
    const double dA = dhid * (1.0 - hid[h] * hid[h]);
    dst[o.b1 + h] += dA;
    double* w1 = &dst[o.w1 + (std::size_t)h * kNetInputs];
    for (int i = 0; i < kNetInputs; i++)
      w1[i] += dA * x[i];
  }

  return loss;
}

void Mlp::zeroGradients()
{
  std::fill(grads_.begin(), grads_.end(), 0.0);
}

void Mlp::addGradients(const std::vector<double>& add)
{
  for (std::size_t k = 0; k < grads_.size(); k++)
    grads_[k] += add[k];
}

void Mlp::adamStep(double lr)
{
  const double beta1 = 0.9, beta2 = 0.999, eps = 1e-8;
  stepCount_++;
  const double bc1 = 1.0 - std::pow(beta1, (double)stepCount_);
  const double bc2 = 1.0 - std::pow(beta2, (double)stepCount_);

  for (std::size_t k = 0; k < params_.size(); k++)
  {
    const double g = grads_[k];
    adamM_[k] = beta1 * adamM_[k] + (1.0 - beta1) * g;
    adamV_[k] = beta2 * adamV_[k] + (1.0 - beta2) * g * g;
    const double mHat = adamM_[k] / bc1;
    const double vHat = adamV_[k] / bc2;
    params_[k] -= lr * mHat / (std::sqrt(vHat) + eps);
    grads_[k] = 0.0;
  }
}

bool Mlp::saveText(const std::string& path) const
{
  std::ofstream out(path);
  if (!out)
    return false;

  const Offsets o = offsetsFor(hidden_);
  out << "# aitetris mlp v1 — plain-text weights (docs/SPEC.md §11)\n";
  out << "# sections in order: W1 b1 Wo bo Wh bh; one number per line\n";
  out << "hidden " << hidden_ << "\n";

  const char* names[6] = {"W1", "b1", "Wo", "bo", "Wh", "bh"};
  const std::size_t starts[6] = {o.w1, o.b1, o.wo, o.bo, o.wh, o.bh};
  const std::size_t counts[6] = {(std::size_t)hidden_ * kNetInputs,
                                 (std::size_t)hidden_,
                                 (std::size_t)kOrientHeads * hidden_,
                                 (std::size_t)kOrientHeads,
                                 (std::size_t)kHcolHeads * hidden_,
                                 (std::size_t)kHcolHeads};

  for (int s = 0; s < 6; s++)
  {
    out << "[" << names[s] << "]\n";
    for (std::size_t i = 0; i < counts[s]; i++)
    {
      char buf[64];
      std::snprintf(buf, sizeof(buf), "%.17g\n", params_[starts[s] + i]);
      out << buf;
    }
  }

  return out.good();
}

bool Mlp::loadText(const std::string& path)
{
  std::ifstream in(path);
  if (!in)
    return false;

  int hidden = 0;
  std::vector<double> values;
  std::string line;
  while (std::getline(in, line))
  {
    // Skip comments, blanks and section headers.
    if (line.empty() || line[0] == '#' || line[0] == '[')
      continue;

    if (line.rfind("hidden ", 0) == 0)
    {
      hidden = std::atoi(line.c_str() + 7);
      continue;
    }

    char* end = nullptr;
    const double v = std::strtod(line.c_str(), &end);
    if (end != line.c_str())
      values.push_back(v);
  }

  if (hidden <= 0)
    return false;

  const Offsets o = offsetsFor(hidden);
  if (values.size() != o.total)
    return false;

  hidden_ = hidden;
  params_.swap(values);
  grads_.assign(o.total, 0.0);
  adamM_.assign(o.total, 0.0);
  adamV_.assign(o.total, 0.0);
  stepCount_ = 0;
  return true;
}

}  // namespace tetris
