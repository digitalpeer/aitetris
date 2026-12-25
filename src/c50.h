// c50.h — C5.0 demo subprocess wrapper (SPEC §5).
//
// The ONLY file that spawns processes; argv-array exec only (no shell, no
// system()). C5.0 is a hard runtime dependency (user decision 2026-12-24).
//
// Training: feature rows -> <stem>.data + <stem>.names -> c5.0demo -f <stem>
// -> <stem>.tree. The demo build caps training at 400 cases; rows are
// uniformly sampled down (fixed seed, reproducible) when larger. Constant-
// valued feature columns are dropped: C5.0 rejects single-valued attributes.
//
// Classification: the `predict` binary is interactive-only (prompts one
// attribute per line, tree traversal order). Predictor keeps ONE predict
// process alive for a whole session and drives its prompt protocol over a
// pty (verified: prompts are unbuffered on a tty; piping block-buffers
// them). Responses are matched by attribute name, so traversal order does
// not matter.
#ifndef TETRIS_C50_H
#define TETRIS_C50_H

#include <ostream>
#include <string>
#include <vector>

namespace tetris
{

struct FeatureRow;

struct C50Tools
{
  std::string c50demo;  // trainer binary path
  std::string predict;  // classifier binary path
};

// Locate the C5.0 binaries. Search order: $AITETRIS_C50_DIR, the c50/bin
// directory next to the running executable (CMake extracts the tarball
// there), $HOME/.aitetris/c50/bin, then $PATH. Returns false + err when
// not found.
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

// Long-lived `predict -f <stem>` session, driven over a pty. One process
// for a whole autoplay session; classify() degrades to "" (caller falls
// back to the majority class) if the child dies or stalls.
class Predictor
{
 public:
  Predictor(const C50Tools& tools, const std::string& dir, const std::string& stem);
  ~Predictor();
  Predictor(const Predictor&) = delete;
  Predictor& operator=(const Predictor&) = delete;

  bool alive() const
  {
    return pid_ > 0;
  }

  // Classify one row -> OH class string ("00".."39"); "" on failure.
  std::string classify(const FeatureRow& row);

 private:
  void markDead();
  std::string valueFor(const std::string& attr, const FeatureRow& row) const;

  pid_t pid_ = -1;
  int master_ = -1;
  std::vector<std::string> attrs_;  // attribute names, .names order
  std::string buf_;                 // partial reads from the pty
};

}  // namespace tetris

#endif  // TETRIS_C50_H