// c50.h — C5.0 training subprocess + classification (SPEC §5).
//
// Training: feature rows -> <stem>.data + <stem>.names -> c5.0demo -f <stem>
// -> <stem>.tree. The demo build caps training at 400 cases; rows are
// uniformly sampled down (fixed seed, reproducible) when larger. Constant-
// valued feature columns are dropped: C5.0 rejects single-valued attributes.
//
// Classification: IN-PROCESS by default —
// the vendored RuleQuest sample source (src/thirdparty/rulequest/) is
// linked directly and InProcModel walks the trees in-process, because
// the `predict` binary segfaulted under some gameplay inputs. The legacy
// pty-driven `predict` path remains behind AITETRIS_C50_BACKEND=pty.
// AITETRIS_C50_BACKEND=c45 selects the native C4.5 R8 tree reader
// (c45_model) instead — for models trained by contrib/c4.5r8 (uncapped),
// whose binary .tree format the C5.0 engine cannot read.
// Out-of-domain discrete values are clamped to the model's declared
// domain before classification (an undeclared value would make the
// vendored classifier Error() -> exit() after 10 errors).
#ifndef TETRIS_C50_H
#define TETRIS_C50_H

#include <map>
#include <ostream>
#include <string>
#include <vector>

#include "c45_model.h"
#include "c50_inproc.h"

namespace tetris
{

struct FeatureRow;

struct C50Tools
{
  std::string c50demo;  // trainer binary path
  std::string predict;  // classifier binary path
};

// Locate the C5.0 tools. c5.0demo (trainer) is REQUIRED; predict is
// optional — only the legacy pty backend (AITETRIS_C50_BACKEND=pty)
// needs it, the default in-process classifier does not. Search order:
// $AITETRIS_C50_DIR, the c50/bin directory next to the running
// executable (CMake extracts the tarball there), $HOME/.aitetris/c50/bin,
// then $PATH. Returns false + err when the trainer is not found.
bool findC50Tools(C50Tools& tools, std::string& err);

// C5.0 demo training-case cap (verified: "cannot process more than 400
// training or test cases").
constexpr int kC50MaxCases = 400;

struct TrainResult
{
  bool ok = false;
  int rowsIn = 0;       // rows available
  int casesUsed = 0;    // cases actually written to .data (<= 400)
  std::string logPath;  // captured c5.0demo stdout+stderr (tree + eval)
  std::string err;
};

// Train on rows: writes <dir>/<stem>.data/.names, runs c5.0demo, captures
// its output to <dir>/<stem>.train.log and copies it to <dir>/rules.txt
// (the SPEC's report-based dump needs xval; for a single model the
// training log IS the human-readable rule dump).
TrainResult trainC50(const C50Tools& tools, const std::vector<FeatureRow>& rows,
                     const std::string& dir, const std::string& stem);

// Print the human-readable rule dump (rules.txt contents) to out.
void dumpRules(const std::string& rulesPath, std::ostream& out);

// Most frequent OH class string of the rows; "" when there are none.
std::string majorityClass(const std::vector<FeatureRow>& rows);

// Classifies one row against <dir>/<stem>.{names,tree}. Default backend:
// in-process (InProcModel over the vendored RuleQuest source). With
// AITETRIS_C50_BACKEND=pty: one `predict -f <stem>` process kept alive
// for a whole session and driven over a pty. classify() degrades to ""
// (caller falls back to the majority class) if the model is unavailable
// or the child dies/stalls.
class Predictor
{
 public:
  Predictor(const C50Tools& tools, const std::string& dir, const std::string& stem);
  ~Predictor();
  Predictor(const Predictor&) = delete;
  Predictor& operator=(const Predictor&) = delete;

  bool alive() const
  {
    return usePty_ ? pid_ > 0
                   : (useC45_ ? c45_.loaded() : inproc_.loaded());
  }

  // True when the legacy pty-driven `predict` backend is active
  // (AITETRIS_C50_BACKEND=pty); false = in-process classification.
  bool usingPty() const
  {
    return usePty_;
  }

  // True when the native C4.5 R8 tree reader is the backend
  // (AITETRIS_C50_BACKEND=c45).
  bool usingC45() const
  {
    return useC45_;
  }

  // Classify one row -> OH class string ("00".."39"); "" on failure.
  std::string classify(const FeatureRow& row);

 private:
  void markDead(const char* why);
  std::string valueFor(const std::string& attr, const FeatureRow& row) const;

  bool usePty_ = false;
  pid_t pid_ = -1;
  int master_ = -1;
  std::vector<std::string> attrs_;  // attribute names, .names order
  std::map<std::string, std::vector<int>> domains_;  // declared values
  InProcModel inproc_;               // default in-process backend
  C45Model c45_;                    // AITETRIS_C50_BACKEND=c45 backend
  bool useC45_ = false;
  std::string buf_;                 // partial reads from the pty
};

}  // namespace tetris

#endif  // TETRIS_C50_H