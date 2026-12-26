// c45.h — C4.5 training subprocess + classification (SPEC §5).
//
// Training: feature rows -> <stem>.data + <stem>.names -> native C4.5
// R8 trainer (contrib/c4.5r8) -> <stem>.tree. The R8 trainer has NO
// case cap, so every training row is used. Constant-valued feature
// columns are dropped: the trainer rejects single-valued attributes.
// (The C5.0 demo trainer was removed 2026-12-26: its 400-case cap and
// See5 text-tree format added a second format and a second trainer for
// no benefit once R8 was available.)
//
// Classification: IN-PROCESS via the native C4.5 R8 binary-tree reader
// (src/c45_model.cpp); the vendored RuleQuest sample source and the
// legacy pty-driven `predict` path are gone with the C5.0 demo.
// Out-of-domain discrete values are clamped to the model's declared
// domain before classification (an undeclared value would make the
// vendored classifier Error() -> exit() after 10 errors).
#ifndef TETRIS_C45_H
#define TETRIS_C45_H

#include <map>
#include <ostream>
#include <string>
#include <vector>

#include "c45_model.h"

namespace tetris
{

struct FeatureRow;

struct C45Tools
{
  std::string c45trainer;  // native C4.5 R8 trainer (uncapped)
};

// Locate the R8 trainer binary. REQUIRED for training: search order is
// the repo's contrib/c4.5r8/R8/Src (next to the source tree), then
// $HOME/.aitetris/c45/bin, then $PATH. Returns false + err when absent.
bool findC45Tools(C45Tools& tools, std::string& err);

struct TrainResult
{
  bool ok = false;
  int rowsIn = 0;      // rows available
  int casesUsed = 0;   // cases written to .data
  std::string trainer;  // "c4.5r8"
  std::string logPath;  // captured trainer stdout+stderr (tree + eval)
  std::string err;
};

// Train on rows: writes <dir>/<stem>.data/.names, runs the R8 trainer,
// captures its output to <dir>/<stem>.train.log and copies it to
// <dir>/rules.txt (the SPEC's report-based dump needs xval; for a
// single model the training log IS the human-readable rule dump).
TrainResult trainC45(const C45Tools& tools, const std::vector<FeatureRow>& rows,
                     const std::string& dir, const std::string& stem);

// Print the human-readable rule dump (rules.txt contents) to out.
void dumpRules(const std::string& rulesPath, std::ostream& out);

// Most frequent OH class string of the rows; "" when there are none.
std::string majorityClass(const std::vector<FeatureRow>& rows);

// Classifies one row against <dir>/<stem>.{names,tree} with the native
// C4.5 R8 binary-tree reader. classify() degrades to "" (caller falls
// back to the majority class) if the model is unavailable.
class Predictor
{
 public:
  Predictor(const C45Tools& tools, const std::string& dir, const std::string& stem);
  ~Predictor();
  Predictor(const Predictor&) = delete;
  Predictor& operator=(const Predictor&) = delete;

  bool alive() const
  {
    return c45_.loaded() && (!split_ || c45h_.loaded());
  }

  // Classify one row -> OH class string ("00".."39"); "" on failure.
  std::string classify(const FeatureRow& row);

 private:
  void markDead(const char* why);
  std::string valueFor(const std::string& attr, const FeatureRow& row) const;

  std::vector<std::string> attrs_;  // attribute names, .names order
  std::map<std::string, std::vector<int>> domains_;  // declared values
  C45Model c45_;                    // C4.5 R8 binary-tree backend
  // Split target (AITETRIS_TARGET=split): a second tree for the hcol
  // digit; classify() concatenates the two 1-char predictions.
  C45Model c45h_;
  bool split_ = false;
};

}  // namespace tetris

#endif  // TETRIS_C45_H