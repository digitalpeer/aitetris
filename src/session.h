// session.h — training-session management on disk (SPEC §6).
//
// Layout (project-local, visible for teaching):
//   sessions/
//     active                  ← one line: name of the active session
//     <name>/training.csv     ← rows: piece,next,h0..h9,holes,bump,level,orient,hcol,lines
//     <name>/rules.txt        ← dumped after training (see c45.h)
//     <name>/top-scores       ← historical top autoplay score per policy
//                                (one "<policy> <score>" line each:
//                                search / tree / net)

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

// Create sessions/<name> (and parent dirs) if missing.
void ensureSession(const std::string& name);

// Append one training row (opens/appends/closes per row: crash-safe,
// rows are small and session-length writes are negligible).
void appendTrainingRow(const std::string& name, const FeatureRow& row);

// Remove the last appended training row (train-mode undo pairs each
// Game::popUndo() with this, so an undone placement never enters the
// dataset). False when the session has no rows or the file is unwritable.
bool truncateLastTrainingRow(const std::string& name);

// Historical top autoplay score, keyed by the actor that achieved it:
// search (built-in perfect player), tree (C4.5 policy) or net (MLP
// policy). -1 when that policy never recorded a score for the session
// (top-scores file missing/corrupt). A legacy single-integer top-score
// file is merged in on read, attributed to the session's current model
// type (tree wins when both models exist — tree autoplay was the
// historical default); it is dropped when the session holds no model.
struct TopScores
{
  long long search = -1;
  long long tree = -1;
  long long net = -1;
};

TopScores topScores(const std::string& name);

// Record an autoplay score for one policy, keeping the historical maximum
// per policy. Best-effort: no-ops on invalid names or policies outside
// {search, tree, net}, silent on write failure. The AITETRIS_NO_SAVE=1
// suppression policy lives with the caller (see ui.cpp), not here.
void noteTopScore(const std::string& name, const std::string& policy,
                  long long score);

// Load all parseable rows of a session ("" when missing/corrupt rows
// are skipped line-by-line).
std::vector<FeatureRow> loadTrainingRows(const std::string& name);

struct SessionInfo
{
  std::string name;
  std::size_t rows = 0;
  bool active = false;
  // Model backends the session currently holds: "tree", "net",
  // "tree+net" or "" (nothing trained yet). Both model files may
  // coexist; the autoplay --policy flag picks the backend.
  std::string modelType;
  // Best autoplay score per actor (see TopScores); -1 per policy when
  // that policy never recorded one.
  TopScores topScores;
  // Mean lines cleared per training row (sum(lines)/rows): the
  // pace-independent efficiency axis for judging session quality.
  // 0.0 when the session has no rows yet.
  double linesPerPiece = 0.0;
  // Local-time "YYYY-MM-DD HH:MM" of the newest of training.csv /
  // model.tree / model.net (empty when none exists yet).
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