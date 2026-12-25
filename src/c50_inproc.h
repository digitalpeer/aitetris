// c50_inproc.h — in-process C5.0 classification (SPEC §5).
//
// Replaces the pty-driven `predict` subprocess (which segfaulted under
// some gameplay inputs) by linking the RuleQuest See5/C5.0 sample
// source (src/thirdparty/rulequest/) directly into the binary and
// calling its documented classification API: GetNames -> GetTree ->
// Classify. Training still shells out to c5.0demo (a working one-shot).
//
// The model files (.names/.tree) are produced by trainC50() exactly as
// the demo tools expect; this class only reads them.
#ifndef TETRIS_C50_INPROC_H
#define TETRIS_C50_INPROC_H

#include <string>
#include <vector>

namespace tetris
{

// One loaded C5.0 tree model. load() reads <dir>/<stem>.names + .tree;
// classify() maps one case (attribute values in .names order) to its
// class string. Degrades to "" on any failure — callers fall back to
// the majority class, same contract as the old pty Predictor.
class InProcModel
{
 public:
  InProcModel() = default;
  ~InProcModel();
  InProcModel(const InProcModel&) = delete;
  InProcModel& operator=(const InProcModel&) = delete;

  // Load the model. Returns false (leaving the object inert) when the
  // files are missing or unreadable; never calls exit() for missing
  // files (the vendored Error() would — we pre-check existence first).
  bool load(const std::string& dir, const std::string& stem);

  // Release the model (idempotent). Called by the destructor.
  void release();

  bool loaded() const
  {
    return loaded_;
  }

  // Attribute count the model expects (0 when inert).
  int attrCount() const
  {
    return loaded_ ? maxAtt_ : 0;
  }

  // Classify one case: `values` holds the attribute values in .names
  // order (the trailing class field is appended internally). Returns
  // the class string, or "" when the model is inert or the case fails.
  std::string classify(const std::vector<std::string>& values);

 private:
  bool loaded_ = false;
  std::string stem_;  // kept alive: FileStem points into it
  int maxAtt_ = 0;
  int maxClass_ = 0;
  int classAtt_ = 0;  // 0 = explicit class list in .names
};

}  // namespace tetris

#endif  // TETRIS_C50_INPROC_H