// classify.h — the one seam both model backends share (docs/SPEC.md §11).
//
// The game, autoplay loop, session recording and bench code only ever
// see a RowClassifier: same FeatureRow in, same two-digit "OH" class
// string out. Two implementations exist:
//   - Predictor (src/c45.h): the C4.5 decision tree (R8 trainer).
//   - NetPredictor (src/net_model.h): the hand-written MLP.
// classify() returns "" when the backend has no usable model; callers
// fall back to the majority class (see ui.cpp / bench_autoplay.cpp).
#ifndef TETRIS_CLASSIFY_H
#define TETRIS_CLASSIFY_H

#include <string>

namespace tetris
{

struct FeatureRow;

class RowClassifier
{
 public:
  virtual ~RowClassifier() = default;

  // True when a usable model is loaded and predictions are meaningful.
  virtual bool alive() const = 0;

  // Classify one row -> two-digit OH class string ("00".."39");
  // "" when no model is available (caller falls back).
  virtual std::string classify(const FeatureRow& row) = 0;

  // Short backend name for logs and the mode label: "tree" or "net".
  virtual const char* backendName() const = 0;
};

}  // namespace tetris

#endif  // TETRIS_CLASSIFY_H
