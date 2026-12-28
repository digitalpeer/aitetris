// net_model.cpp — see net_model.h. Training loop (Adam over minibatches,
// deterministic holdout) + the NetPredictor classification seam.
#include "net_model.h"

#include "feature_rows.h"
#include "game.h"
#include "session.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <random>

namespace tetris
{

namespace
{

int clampInt(long n, int lo, int hi)
{
  if (n < lo)
    return lo;
  if (n > hi)
    return hi;
  return static_cast<int>(n);
}

double clampDouble(double d, double lo, double hi)
{
  if (d < lo)
    return lo;
  if (d > hi)
    return hi;
  return d;
}

int envInt(const char* name, int fallback, int lo, int hi)
{
  const char* v = std::getenv(name);
  return v == nullptr ? fallback : clampInt(std::atol(v), lo, hi);
}

double envDouble(const char* name, double fallback, double lo, double hi)
{
  const char* v = std::getenv(name);
  return v == nullptr ? fallback : clampDouble(std::atof(v), lo, hi);
}

unsigned envUnsigned(const char* name, unsigned fallback)
{
  const char* v = std::getenv(name);
  return v == nullptr
             ? fallback
             : static_cast<unsigned>(std::strtoul(v, nullptr, 10));
}

// Env overrides always win over <session>/model.opts (and over the
// compiled defaults). Ranges mirror parseOptLine() below.
NetTrainOptions applyEnvOverrides(NetTrainOptions o)
{
  o.hidden = envInt("AITETRIS_NET_HIDDEN", o.hidden, 1, 4096);
  o.epochs = envInt("AITETRIS_NET_EPOCHS", o.epochs, 1, 10000);
  o.batchSize = envInt("AITETRIS_NET_BATCH", o.batchSize, 1, 65536);
  o.lr = envDouble("AITETRIS_NET_LR", o.lr, 1e-6, 1.0);
  o.seed = envUnsigned("AITETRIS_NET_SEED", o.seed);
  return o;
}

void trimStr(std::string& s)
{
  const char* ws = " \t\r\n";
  const std::size_t b = s.find_first_not_of(ws);
  if (b == std::string::npos)
  {
    s.clear();
    return;
  }

  s = s.substr(b, s.find_last_not_of(ws) - b + 1);
}

// key=value lines; '#' starts a comment. Unknown keys are ignored and
// values are clamped to the same ranges as the env overrides.
bool parseOptLine(const std::string& raw, NetTrainOptions& o)
{
  std::string line = raw;
  const std::size_t hash = line.find('#');
  if (hash != std::string::npos)
    line = line.substr(0, hash);
  trimStr(line);
  const std::size_t eq = line.find('=');
  if (eq == std::string::npos)
    return false;
  std::string key = line.substr(0, eq);
  std::string val = line.substr(eq + 1);
  trimStr(key);
  trimStr(val);
  if (key.empty())
    return false;
  if (key == "hidden")
    o.hidden = clampInt(std::atol(val.c_str()), 1, 4096);
  else if (key == "epochs")
    o.epochs = clampInt(std::atol(val.c_str()), 1, 10000);
  else if (key == "batch")
    o.batchSize = clampInt(std::atol(val.c_str()), 1, 65536);
  else if (key == "lr")
    o.lr = clampDouble(std::atof(val.c_str()), 1e-6, 1.0);
  else if (key == "seed")
    o.seed = static_cast<unsigned>(std::strtoul(val.c_str(), nullptr, 10));
  return true;
}

}  // namespace

NetTrainOptions netOptionsFromEnv()
{
  return applyEnvOverrides(NetTrainOptions{});
}

NetTrainOptions netOptionsForSession(const std::string& sessionName)
{
  NetTrainOptions o;  // compiled defaults
  std::ifstream in(sessionDir(sessionName) + "/model.opts");
  if (in)
  {
    std::string line;
    while (std::getline(in, line))
      parseOptLine(line, o);
  }

  return applyEnvOverrides(o);  // env wins over the file
}

NetTrainResult trainNet(const std::vector<FeatureRow>& rows,
                        const std::string& dir, const std::string& stem,
                        const NetTrainOptions& opts)
{
  NetTrainResult res;
  const auto t0 = std::chrono::steady_clock::now();

  if (rows.empty())
  {
    res.err = "no training rows";
    return res;
  }

  res.rowsIn = (long long)rows.size();

  // Deterministic split + shuffling: one seeded RNG drives everything,
  // so the same rows and seed always produce the same model (and the
  // determinism test can compare weight files byte-for-byte).
  std::vector<std::size_t> idx(rows.size());
  for (std::size_t i = 0; i < idx.size(); i++)
    idx[i] = i;

  std::mt19937 rng(opts.seed);
  std::shuffle(idx.begin(), idx.end(), rng);

  long long valCount = 0;
  if (rows.size() >= 10)
    valCount = std::max(1LL, (long long)((double)rows.size() * opts.valFraction));

  const std::vector<std::size_t> valIdx(idx.begin(),
                                         idx.begin() + (size_t)valCount);
  std::vector<std::size_t> trainIdx(idx.begin() + (size_t)valCount, idx.end());

  Mlp net(opts.hidden, opts.seed);

  // Loss curve: appended per run, one header line per run so repeated
  // training sessions stay readable (cf. the tree's trainer log).
  const std::string logPath = dir + "/" + stem + ".train.log";
  std::ofstream log(logPath, std::ios::app);
  if (log)
  {
    char stamp[64];
    const time_t now = time(nullptr);
    struct tm tmv;
    localtime_r(&now, &tmv);
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tmv);
    log << "# net run " << stamp << " hidden=" << opts.hidden
        << " epochs=" << opts.epochs << " batch=" << opts.batchSize
        << " lr=" << opts.lr << " seed=" << opts.seed << " rows="
        << rows.size() << " train=" << trainIdx.size() << " val="
        << valCount << "\n";
  }

  double bestValLoss = -1.0;
  bool saved = false;
  res.epochsDone = 0;
  res.rowsTrain = (long long)trainIdx.size();
  res.rowsVal = valCount;

  for (int epoch = 1; epoch <= opts.epochs; epoch++)
  {
    std::shuffle(trainIdx.begin(), trainIdx.end(), rng);

    // One epoch = minibatches of batchSize; gradients are accumulated
    // per batch (scaled by 1/batch) and applied with one Adam step.
    int batchSeen = 0;
    double epochLoss = 0.0;
    long long epochN = 0;

    for (std::size_t s = 0; s < trainIdx.size(); s++)
    {
      const FeatureRow& row = rows[trainIdx[s]];
      double x[kNetInputs];
      netFeatures(row, x);
      const int m = numOrientClasses(row.piece);
      const double scale = 1.0 / (double)opts.batchSize;
      epochLoss += net.sampleGradients(x, row.orient, m, row.hcol, scale);
      epochN++;

      batchSeen++;
      if (batchSeen == opts.batchSize || s + 1 == trainIdx.size())
      {
        net.adamStep(opts.lr);
        batchSeen = 0;
      }
    }

    // Validation: mean loss + exact-match accuracy of both heads.
    double valLossSum = 0.0;
    long long orientOk = 0, hcolOk = 0;
    for (std::size_t s = 0; s < valIdx.size(); s++)
    {
      const FeatureRow& row = rows[valIdx[s]];
      double x[kNetInputs];
      netFeatures(row, x);
      const int m = numOrientClasses(row.piece);
      valLossSum += net.sampleLoss(x, row.orient, m, row.hcol);

      double ol[kOrientHeads], hl[kHcolHeads];
      net.forward(x, ol, hl);
      int bestO = 0;
      for (int i = 1; i < m; i++)
        if (ol[i] > ol[bestO])
          bestO = i;

      int bestC = 0;
      for (int c = 1; c < kHcolHeads; c++)
        if (hl[c] > hl[bestC])
          bestC = c;

      if (bestO == row.orient)
        orientOk++;

      if (bestC == row.hcol)
        hcolOk++;
    }

    const double valLoss =
        valIdx.empty() ? 0.0 : valLossSum / (double)valIdx.size();
    res.epochsDone = epoch;
    if (log)
    {
      log << "epoch " << epoch << "/" << opts.epochs
          << " train_loss=" << (epochN ? epochLoss / (double)epochN : 0.0);
      if (valIdx.empty())
        log << " val_loss=-";
      else
      {
        log << " val_loss=" << valLoss << " val_orient_acc="
            << (orientOk / (double)valIdx.size()) << " val_hcol_acc="
            << (hcolOk / (double)valIdx.size());
      }

      log << "\n";
    }

    // Keep the best-validation weights (early-stopping-free, but the
    // file on disk is always the best epoch seen).
    if (valIdx.empty() ? (epoch == opts.epochs) : (bestValLoss < 0.0 || valLoss < bestValLoss))
    {
      if (net.saveText(dir + "/" + stem + ".net"))
      {
        saved = true;
        if (!valIdx.empty())
          bestValLoss = valLoss;
      }
    }
  }

  if (!saved)
  {
    res.err = "could not write weights to " + dir + "/" + stem + ".net";
    res.elapsedMs = (long long)std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
    return res;
  }

  res.ok = true;
  res.weightsPath = dir + "/" + stem + ".net";
  res.logPath = logPath;
  res.bestValLoss = bestValLoss;
  res.elapsedMs = (long long)std::chrono::duration<double, std::milli>(
                      std::chrono::steady_clock::now() - t0)
                      .count();
  return res;
}

NetPredictor::NetPredictor(const std::string& weightsPath)
{
  loaded_ = net_.loadText(weightsPath);
}

bool NetPredictor::alive() const
{
  return loaded_;
}

std::string NetPredictor::classify(const FeatureRow& row)
{
  if (!loaded_)
    return "";

  double x[kNetInputs];
  netFeatures(row, x);
  double ol[kOrientHeads], hl[kHcolHeads];
  net_.forward(x, ol, hl);

  // Orientation argmax masked to the piece's legal class count; the
  // illegal logits never participate (same mask as training).
  const int piece =
      row.piece < 0 ? 0 : (row.piece >= kPieceCount ? kPieceCount - 1 : row.piece);
  const int m = numOrientClasses(piece);
  int bestO = 0;
  for (int i = 1; i < m; i++)
    if (ol[i] > ol[bestO])
      bestO = i;

  int bestC = 0;
  for (int c = 1; c < kHcolHeads; c++)
    if (hl[c] > hl[bestC])
      bestC = c;

  return ohClass(bestO, bestC);
}

}  // namespace tetris
