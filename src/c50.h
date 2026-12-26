// c50.h — C5.0 training subprocess + classification (SPEC §5).
//
// Training: feature rows -> <stem>.data + <stem>.names -> trainer ->
// <stem>.tree. The native C4.5 R8 trainer (contrib/c4.5r8) is preferred
// when present: it has NO case cap, so every training row is used. The
// C5.0 demo trainer (c5.0demo) remains as a fallback; its 400-case cap
// forces stratified sampling (fixed seed, reproducible) down to 400.
// Constant-valued feature columns are dropped: both trainers reject
// single-valued attributes. AITETRIS_C50_TRAINER=demo|r8 forces a
// trainer (default: R8 when available, else demo).
//
// Classification: IN-PROCESS by default —
// the vendored RuleQuest sample source (src/thirdparty/rulequest/) is
// linked directly and InProcModel walks the trees in-process, because
// the `predict` binary segfaulted under some gameplay inputs. The legacy
// pty-driven `predict` path remains behind AITETRIS_C50_BACKEND=pty.
// The reader is auto-detected from the .tree format on disk: the C4.5
// R8 trainer writes a binary tree (first byte '\n') that C45Model reads;
// the C5.0 demo writes a text tree ("id=...") that InProcModel reads.
// AITETRIS_C50_BACKEND=c45 forces the native reader, =pty the legacy
// pty-driven `predict` path (which requires a demo-trained See5 tree).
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
  std::string c50demo;    // C5.0 demo trainer (400-case cap)
  std::string c45trainer;  // native C4.5 R8 trainer (uncapped)
  std::string predict;     // classifier binary (legacy pty backend only)
};

// Locate the trainer binaries. At least one trainer is REQUIRED
// (trainC50 prefers c45trainer, falling back to c50demo); predict is
// optional — only the legacy pty backend (AITETRIS_C50_BACKEND=pty)
// needs it. Search order: $AITETRIS_C50_DIR, the c50/bin directory
// next to the running executable (CMake extracts the tarball there),
// the repo's contrib/c4.5r8/R8/Src (R8 trainer only),
// $HOME/.aitetris/c50/bin, then $PATH. Returns false + err when no
// trainer is found.
bool findC50Tools(C50Tools& tools, std::string& err);

// C5.0 demo training-case cap (verified: "cannot process more than 400
// training or test cases").
constexpr int kC50MaxCases = 400;

struct TrainResult
{
  bool ok = false;
  int rowsIn = 0;        // rows available
  int casesUsed = 0;     // cases written to .data (demo path: <= 400)
  std::string trainer;    // "c4.5r8" or "c5.0demo"
  std::string logPath;   // captured trainer stdout+stderr (tree + eval)
  std::string err;
};

// Train on rows: writes <dir>/<stem>.data/.names, runs the trainer
// (C4.5 R8 when available, else c5.0demo), captures its output to
// <dir>/<stem>.train.log and copies it to <dir>/rules.txt (the SPEC's
// report-based dump needs xval; for a single model the training log IS
// the human-readable rule dump).
TrainResult trainC50(const C50Tools& tools, const std::vector<FeatureRow>& rows,
                     const std::string& dir, const std::string& stem);

// Print the human-readable rule dump (rules.txt contents) to out.
void dumpRules(const std::string& rulesPath, std::ostream& out);

// Most frequent OH class string of the rows; "" when there are none.
std::string majorityClass(const std::vector<FeatureRow>& rows);

// Classifies one row against <dir>/<stem>.{names,tree}. The reader is
// picked from the .tree format on disk: C4.5 R8 binary -> C45Model,
// See5 text -> InProcModel (vendored RuleQuest source). With
// AITETRIS_C50_BACKEND=pty: one `predict -f <stem>` process kept alive
// for a whole session and driven over a pty (requires a See5 tree).
// classify() degrades to "" (caller falls back to the majority class)
// if the model is unavailable or the child dies/stalls.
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
  InProcModel inproc_;               // See5-text-tree backend
  C45Model c45_;                    // C4.5 R8 binary-tree backend
  bool useC45_ = false;
  std::string buf_;                 // partial reads from the pty
};

}  // namespace tetris

#endif  // TETRIS_C50_H