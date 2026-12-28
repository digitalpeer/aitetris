// session.h — training-session management on disk (SPEC §6).
//
// Layout (project-local, visible for teaching):
//   sessions/
//     active                  ← one line: name of the active session
//     <name>/training.csv     ← rows: piece,next,h0..h9,holes,bump,level,orient,hcol,lines
//     <name>/rules.txt        ← dumped after training (see c45.h)
//     <name>/top-score        ← historical top autoplay score (one integer)

#ifndef TETRIS_SESSION_H
#define TETRIS_SESSION_H

#include <cstddef>
#include <string>
#include <vector>

#include "feature_rows.h"

namespace tetris
{

class Game;

// Root sessions directory: $AITETRIS_SESSIONS if set, else "./sessions"
// relative to the current working directory (run the binary from the
// project root; the SPEC keeps sessions visible in-tree).
std::string sessionsRoot();

// Session names are path-safe: [A-Za-z0-9_-]+ (no traversal, no spaces).
bool isValidSessionName(const std::string& name);

std::string activeSessionPath();
std::string activeSessionName();  // "" when none/invalid.
void setActiveSession(const std::string& name);

std::string sessionDir(const std::string& name);
std::string trainingCsvPath(const std::string& name);
// True when the session's training.csv is older than its model file
// ("model.tree" / "model.net"): the model already reflects every
// recorded row, so autoplay can reuse it instead of retraining. For
// the net, a model.opts newer than the model also marks it stale.
bool modelFresh(const std::string& sessionName,
                const std::string& modelFile);
std::string rulesTxtPath(const std::string& name);
std::string topScorePath(const std::string& name);

// Create sessions/<name> (and parent dirs) if missing.
void ensureSession(const std::string& name);

// Append one training row (opens/appends/closes per row: crash-safe,
// rows are small and session-length writes are negligible).
void appendTrainingRow(const std::string& name, const FeatureRow& row);

// Remove the last appended training row (train-mode undo pairs each
// Game::popUndo() with this, so an undone placement never enters the
// dataset). False when the session has no rows or the file is unwritable.
bool truncateLastTrainingRow(const std::string& name);

// Historical top autoplay score for a session: the best score any
// autoplay run has reached with this session's model. -1 when the
// session has never recorded one (top-score file missing/corrupt).
long long topScore(const std::string& name);

// Record an autoplay score, keeping the historical maximum. Best-effort:
// no-ops on invalid names, silent on write failure. The AITETRIS_NO_SAVE=1
// suppression policy lives with the caller (see ui.cpp), not here.
void noteTopScore(const std::string& name, long long score);

// Load all parseable rows of a session ("" when missing/corrupt rows
// are skipped line-by-line).
std::vector<FeatureRow> loadTrainingRows(const std::string& name);

struct SessionInfo
{
  std::string name;
  std::size_t rows = 0;
  bool active = false;
  // Model backend the session currently holds: "tree" (model.tree),
  // "net" (model.net) or "" (nothing trained yet). Training one type
  // deletes the other, so this cannot go stale (docs/nn-plan.md).
  std::string modelType;
  // Best score achieved by any autoplay run against this session's
  // model; -1 when none recorded yet.
  long long topScore = -1;
  // Mean lines cleared per training row (sum(lines)/rows): the
  // pace-independent efficiency axis for judging session quality.
  // 0.0 when the session has no rows yet.
  double linesPerPiece = 0.0;
  // Local-time "YYYY-MM-DD HH:MM" of the newest of training.csv /
  // model.tree (empty when neither exists yet).
  std::string lastModified;
};

std::vector<SessionInfo> listSessions();

// True when sessions/<name> exists as a directory.
bool sessionExists(const std::string& name);

// Remove sessions/<name> recursively. Refuses to delete the active set
// unless force (SPEC §6). Returns false + err on failure.
bool deleteSession(const std::string& name, bool force, std::string& err);

// SessionRecorder attaches the Game observer hooks and appends one CSV
// row per locked piece. attach() must be re-called after every
// `game = Game(...)` restart (move-assignment clears the hooks).
class SessionRecorder
{
 public:
  explicit SessionRecorder(const std::string& name);

  void attach(Game& game);
  void onSpawn(const Game& game);
  void onLock(int piece, int col, int rotation, int rowsCleared);

  std::size_t rowsWritten() const
  {
    return rowsWritten_;
  }

  const std::string& name() const
  {
    return name_;
  }

 private:
  std::string name_;
  FeatureRow pending_;
  bool hasPending_ = false;
  std::size_t rowsWritten_ = 0;
};

}  // namespace tetris

#endif  // TETRIS_SESSION_H