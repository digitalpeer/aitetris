// runlog.h — per-run logging (user request, 2026-12-25).
//
// One log file per binary invocation: ~/.aitetris/logs/run-<stamp>-<pid>.log
// (directory override: AITETRIS_LOG_DIR). The log is the bug-reporting
// backbone: mode, arguments, game/play/training/autoplay events and errors,
// so a misbehaving run can be handed over as a file instead of a screenshot.
//
// Every line is flushed immediately, so the file survives a crash. Logging
// never fails the caller: if the file cannot be opened, lines are dropped.
#ifndef TETRIS_RUNLOG_H
#define TETRIS_RUNLOG_H

#include <string>

namespace tetris
{

// Open this process's log file and write the header line. Idempotent;
// runlog() also opens lazily (tag "unnamed") if init was never called.
void runlogInit(const std::string& tag);

// Append one line: "HH:MM:SS.mmm <formatted>". Never throws, never exits.
void runlog(const char* fmt, ...);

// Path of the active log file ("" until one has been opened).
const std::string& runlogPath();

}  // namespace tetris

#endif  // TETRIS_RUNLOG_H