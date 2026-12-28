// net_model.h — net-backend training + the RowClassifier seam impl.
//
// trainNet() mirrors trainC45() (src/c45.h): rows in, model files out,
// loss curve logged. A session holds exactly one model type — training
// the net deletes the tree's model file and vice versa, so autoplay and
// `session list` can never mix the two backends up.
#ifndef TETRIS_NET_MODEL_H
#define TETRIS_NET_MODEL_H

#include <string>
#include <vector>

#include "classify.h"
#include "net.h"

namespace tetris
{

struct NetTrainOptions
{
  int hidden = 32;
  int epochs = 20;
  int batchSize = 256;
  double lr = 3e-3;
  double valFraction = 0.10;  // deterministic held-out slice
  unsigned seed = 20261227u;  // weight init + shuffles (reproducible)
};

// Defaults with AITETRIS_NET_HIDDEN / _EPOCHS / _LR / _BATCH / _SEED
// overrides applied when present and valid.
NetTrainOptions netOptionsFromEnv();

struct NetTrainResult
{
  bool ok = false;
  std::string err;
  std::string weightsPath;  // <dir>/<stem>.net
  std::string logPath;      // <dir>/<stem>.train.log (loss curve)
  long long rowsIn = 0;
  long long rowsTrain = 0;
  long long rowsVal = 0;
  int epochsDone = 0;
  double bestValLoss = 0.0;
  long long elapsedMs = 0;
};

// Trains an MLP on rows: writes <dir>/<stem>.net (plain-text weights)
// and appends the per-epoch loss curve to <dir>/<stem>.train.log. On
// success the tree's model files (<dir>/<stem>.tree, <dir>/rules.txt)
// are removed — one session, one model type.
NetTrainResult trainNet(const std::vector<FeatureRow>& rows,
                        const std::string& dir, const std::string& stem,
                        const NetTrainOptions& opts);

// RowClassifier backed by plain-text weights at <path> (the session's
// model.net). classify() degrades to "" when the weights file is
// missing/corrupt — same contract as the tree Predictor.
class NetPredictor : public RowClassifier
{
 public:
  explicit NetPredictor(const std::string& weightsPath);

  bool alive() const override;
  std::string classify(const FeatureRow& row) override;
  const char* backendName() const override
  {
    return "net";
  }

 private:
  Mlp net_;
  bool loaded_ = false;
};

}  // namespace tetris

#endif  // TETRIS_NET_MODEL_H
