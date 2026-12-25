// c50_inproc.cpp — in-process C5.0 classification.
//
// Talks to the RuleQuest sample source (src/thirdparty/rulequest/)
// through mirror declarations of its C API instead of including
// defns.h here (that header macros-izes false/true/Nil/assert and
// would pollute this TU). The mirror types match defns.h exactly:
// ClassNo/DiscrValue/Attribute = int, Boolean = unsigned char,
// String = char*, Description = pointer, Tree = opaque pointer.
//
// Error-safety contract (see thirdparty/rulequest/README.md): the
// vendored Error() prints to stdout (Of == stdout) and exit(1)s on
// fatal codes, so we pre-check file existence and keep every value
// in-domain (clamping happens in c50.cpp) before touching the API.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE  // fmemopen (g++ on Linux predefines it; guard anyway)
#endif

#include "c50_inproc.h"

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>

extern "C"
{
// Globals defined by thirdparty/rulequest/global.c.
extern char* FileStem;
extern void** Pruned;          // Tree* array (Tree = opaque struct ptr)
extern char** ClassName;        // String* array, 1..MaxClass
extern float Confidence;        // set by Classify()
extern FILE* TRf;              // tree/rule I/O stream
extern float* ClassSum;         // class weights (allocated by callers)
extern float* Vote;
extern int TRIALS;              // number of boosted trees
extern int MaxAtt;              // attributes per case (1-based)
extern int MaxClass;            // classes (1-based)
extern int ClassAtt;            // 0 = explicit class list in .names
extern int ErrMsgs;             // error counter (>10 => exit!)

// Functions defined by thirdparty/rulequest/hooks.c.
extern FILE* GetFile(const char* extension, const char* rw);
extern void GetNames(FILE* namesFile);  // NOTE: closes namesFile itself
extern void CheckFile(const char* extension, unsigned char write);
extern void* GetTree(const char* extension);
extern void* GetDescription(FILE* df, unsigned char train);
extern int Classify(void* description);
extern void FreeLastCase(void* description);
extern void FreeGlobals();
}

namespace tetris
{

namespace
{

bool fileReadable(const std::string& path)
{
  struct stat st;
  return stat(path.c_str(), &st) == 0;
}

}  // namespace

InProcModel::~InProcModel()
{
  release();
}

void InProcModel::release()
{
  if (!loaded_)
    return;
  FreeGlobals();  // frees trees, names, ClassSum, Vote
  // FreeGlobals leaves the globals dangling; clear them so a later
  // load() (or a stray FreeGlobals) can never double-free.
  Pruned = nullptr;
  ClassSum = nullptr;
  Vote = nullptr;
  TRf = nullptr;
  loaded_ = false;
}

bool InProcModel::load(const std::string& dir, const std::string& stem)
{
  release();

  // Pre-check: a missing file would reach Error(NOFILE) -> exit(1)
  // inside the vendored code, so never let it get there.
  if (!fileReadable(dir + "/" + stem + ".names") ||
      !fileReadable(dir + "/" + stem + ".tree"))
    return false;

  // FileStem must be the full path PREFIX: GetFile() concatenates
  // FileStem + extension, so a bare stem would resolve relative to the
  // CWD. stem_ keeps the buffer alive for the model's lifetime.
  stem_ = dir + "/" + stem;
  FileStem = const_cast<char*>(stem_.c_str());

  FILE* nf = GetFile(".names", "r");
  if (nf == nullptr)
    return false;
  GetNames(nf);  // parses and closes nf (hooks.c)
  if (MaxAtt <= 0 || MaxClass <= 0)
    return false;  // unusable names file
  maxAtt_ = MaxAtt;
  maxClass_ = MaxClass;
  classAtt_ = ClassAtt;

  // Open the tree file and read TRIALS boosted trees from it.
  CheckFile(".tree", 0 /*read*/);
  Pruned = static_cast<void**>(std::calloc(static_cast<size_t>(TRIALS) + 1,
                                            sizeof(void*)));
  if (Pruned == nullptr)
    return false;
  for (int t = 0; t < TRIALS; t++)
    Pruned[t] = GetTree(".tree");
  std::fclose(TRf);
  TRf = nullptr;

  // sample.c allocates these per classify session; TreeClassify does
  // not need them, but keep the documented sequence intact.
  ClassSum = static_cast<float*>(
      std::calloc(static_cast<size_t>(MaxClass) + 1, sizeof(float)));
  Vote = static_cast<float*>(
      std::calloc(static_cast<size_t>(MaxClass) + 1, sizeof(float)));

  loaded_ = true;
  return true;
}

std::string InProcModel::classify(const std::vector<std::string>& values)
{
  if (!loaded_ || static_cast<int>(values.size()) != maxAtt_)
    return "";

  // Case line: MaxAtt fields in .names order, plus the trailing class
  // field when the names file uses an explicit class list (ClassAtt==0;
  // always true for models we generate). GetDescription reads exactly
  // those fields; a malformed line would Error() -> possible exit(),
  // so values must stay in-domain (clamped by the caller).
  std::string line;
  line.reserve(values.size() * 4 + 2);
  for (size_t i = 0; i < values.size(); i++)
  {
    if (i)
      line += ',';
    line += values[i];
  }
  if (classAtt_ == 0)
    line += ",?";
  line += '\n';

  FILE* f = fmemopen(const_cast<char*>(line.data()), line.size(), "r");
  if (f == nullptr)
    return "";

  std::string out;
  void* desc = GetDescription(f, 0 /*not training*/);
  if (desc != nullptr)
  {
    const int pred = Classify(desc);
    if (pred >= 1 && pred <= maxClass_ && ClassName != nullptr &&
        ClassName[pred] != nullptr)
      out = ClassName[pred];
    FreeLastCase(desc);
  }
  std::fclose(f);
  return out;
}

}  // namespace tetris