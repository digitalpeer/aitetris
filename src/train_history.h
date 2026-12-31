// train_history.h — machine-level calibration for training-time estimates.
//
// The loading progress bar used to pace itself off hard-coded ms-per-case
// constants (measured once, on one machine, at one dataset size). Real
// trainer cost is superlinear in rows and machine-dependent, so the
// constants lied by 100x+ (user complaint 2026-12-30: "~60s estimated",
// ~9000s actual). Instead: every successful training run appends one
// record to ~/.aitetris/train-history.jsonl (override:
// $AITETRIS_TRAIN_HISTORY), and the next run predicts from that history
// with a log-log power-law fit.
//
// Best-effort bookkeeping: every entry point degrades silently (no file,
// no HOME, garbage lines) — training is never affected by calibration.
#ifndef TETRIS_TRAIN_HISTORY_H
#define TETRIS_TRAIN_HISTORY_H

#include <string>

namespace tetris
{

// One calibration record (one JSON line in the history file).
struct TrainHistoryRec
{
  long long ts = 0;     // unix seconds; filled by recordTrainHistory if 0
  std::string backend;  // "c45" | "net"
  long long rows = 0;   // training rows fed to the trainer
  long long epochs = 0; // net only (0 for tree)
  long long hidden = 0; // net only (0 for tree)
  int threads = 0;       // OMP_NUM_THREADS during the run (0 = unset)
  long long ms = 0;      // wall-clock ms of the training call
};

// Path of the history file: $AITETRIS_TRAIN_HISTORY when set, else
// $HOME/.aitetris/train-history.jsonl. Empty string when neither the
// override nor HOME is available (bookkeeping then silently no-ops).
std::string trainHistoryPath();

// Append one record (creates the file and its parent directory on first
// use). Records with non-positive rows/ms are ignored.
void recordTrainHistory(const TrainHistoryRec& rec);

// Predict wall-clock ms for a training run: `backend` ("c45"|"net"),
// `rows` cases, `epochs` epochs (net; pass 0 for tree). Returns 0.0
// when there is no usable history for this backend; fills `provenance`
// with a short label for the UI ("no training history yet",
// "from 1 prior run (linear)", "from 3 prior runs, ~rows^1.6").
//
// The fit is a least-squares line through log(rows) vs log(ms-per-epoch)
// over the newest records, with the slope clamped to [1, 4]: trainer cost
// is at least linear in rows, and the clamp keeps a single wild record
// from producing absurd extrapolations. The net backend normalises by
// epochs so predictions transfer across epoch counts.
double predictTrainMs(const std::string& backend, long long rows,
                      long long epochs, std::string& provenance);

}  // namespace tetris

#endif  // TETRIS_TRAIN_HISTORY_H