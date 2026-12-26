// c45_model.cpp — native C4.5 R8 tree reader/classifier.
//
// Binary .tree layout (OutTree in contrib/c4.5r8/R8/Src/trees.c,
// verified against a real training run): one '\n' byte, then a preorder
// walk; per node: NodeType(short), Leaf(short), Items(float),
// Errors(float), ClassDist[numClasses](floats); internal nodes add
// Tested(short), Forks(short), plus Cut/Lower/Upper (floats) for
// ThreshContin and per-branch byte sets for BrSubset (the latter never
// occurs: training runs without -s, but the bytes are consumed anyway
// so the stream stays in sync). Encoding is the trainer's native
// little-endian (x86-64 Linux on both ends); fields are read via memcpy.
//
// Classification mirrors classify.c exactly: Classify() accumulates
// ClassSum (leaf: ClassDist/Items * weight; BrDiscr: branch = DVal,
// i.e. the value's 1-based position in the .names value list, with
// unknown/out-of-range values distributing over all branches weighted
// by branch items; ThreshContin: branch 1 iff Cv <= Cut), and Category()
// picks the first maximum (strict >, ascending class index). All
// arithmetic is float to match the R8 engine.
#include "c45_model.h"

#include <sys/stat.h>

#include <cstdlib>
#include <cstring>
#include <fstream>

namespace tetris
{

namespace
{

bool fileReadable(const std::string& path)
{
  struct stat st;
  return stat(path.c_str(), &st) == 0;
}

// Raw little-endian reads (no alignment/endianness assumptions beyond
// "the trainer ran on this architecture").
short readI16(const unsigned char* p)
{
  short v = 0;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

float readF32(const unsigned char* p)
{
  float v = 0.f;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

std::string trimSpace(const std::string& s)
{
  size_t b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos)
    return "";
  size_t e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

// Split on commas, trim each token, and strip one trailing '.' (C4.5's
// ReadName treats a '.' followed by space/newline/EOF as a delimiter,
// so the last value of a .names line carries it: "6." -> "6").
std::vector<std::string> splitValueList(const std::string& s)
{
  std::vector<std::string> out;
  size_t start = 0;
  while (true)
  {
    size_t comma = s.find(',', start);
    std::string tok = trimSpace(
        s.substr(start, comma == std::string::npos ? std::string::npos
                                                   : comma - start));
    if (!tok.empty() && tok.back() == '.')
      tok.pop_back();
    if (!tok.empty())
      out.push_back(tok);
    if (comma == std::string::npos)
      break;
    start = comma + 1;
  }

  return out;
}

}  // namespace

C45Model::~C45Model()
{
  release();
}

void C45Model::release()
{
  root_ = Node();
  classNames_.clear();
  attrNames_.clear();
  discrete_.clear();
  valueLists_.clear();
  numAttrs_ = 0;
  numClasses_ = 0;
  loaded_ = false;
}

bool C45Model::load(const std::string& dir, const std::string& stem)
{
  release();
  if (!fileReadable(dir + "/" + stem + ".names") ||
      !fileReadable(dir + "/" + stem + ".tree"))
    return false;
  if (!loadNames(dir + "/" + stem + ".names"))
    return false;
  if (!loadTree(dir + "/" + stem + ".tree"))
    return false;
  loaded_ = true;
  return true;
}

bool C45Model::loadNames(const std::string& path)
{
  std::ifstream in(path);
  if (!in)
    return false;
  std::string line;
  bool first = true;
  while (std::getline(in, line))
  {
    const std::string t = trimSpace(line);
    if (t.empty() || t[0] == '|' || t[0] == '#')
      continue;  // blank / comment
    if (first)
    {
      // Class-value list (comma separated), e.g. "00, 01, ..., 19."
      classNames_ = splitValueList(t);
      first = false;
      continue;
    }

    const size_t colon = t.find(':');
    if (colon == std::string::npos)
      return false;  // malformed attribute line
    std::string name = trimSpace(t.substr(0, colon));
    std::string rest = trimSpace(t.substr(colon + 1));
    if (name.empty())
      return false;
    attrNames_.push_back(name);

    // Value spec: "continuous" -> continuous attribute; "ignore"/
    // "discreteN" -> discrete with no declared list (every case value
    // is then "unknown" -> the classifier distributes; our .names files
    // never use these); otherwise an explicit comma-separated list.
    std::vector<std::string> vals = splitValueList(rest);
    if (vals.size() == 1 &&
        (vals[0] == "continuous" || vals[0] == "ignore" ||
         vals[0].rfind("discrete", 0) == 0))
    {
      discrete_.push_back(vals[0] == "continuous" ? 0 : 1);
      valueLists_.emplace_back();
    }
    else
    {
      discrete_.push_back(1);
      valueLists_.push_back(vals);
    }
  }

  in.close();

  numAttrs_ = static_cast<int>(attrNames_.size());
  numClasses_ = static_cast<int>(classNames_.size());
  if (numAttrs_ <= 0 || numClasses_ <= 0)
    return false;
  return true;
}

bool C45Model::loadTree(const std::string& path)
{
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return false;
  std::vector<unsigned char> buf((std::istreambuf_iterator<char>(in)),
                                 std::istreambuf_iterator<char>());
  in.close();
  if (buf.empty() || buf[0] != static_cast<unsigned char>('\n'))
    return false;  // SaveTree writes one '\n' before the preorder walk
  size_t pos = 1;
  if (!parseNode(buf, pos, root_))
    return false;
  return true;
}

bool C45Model::parseNode(const std::vector<unsigned char>& buf, size_t& pos,
                         Node& out) const
{
  auto need = [&](size_t n) { return pos + n <= buf.size(); };
  if (!need(2 + 2 + 4 + 4 + 4 * static_cast<size_t>(numClasses_)))
    return false;
  out.nodeType = readI16(&buf[pos]);
  pos += 2;
  out.leaf = readI16(&buf[pos]);
  pos += 2;
  out.items = readF32(&buf[pos]);
  pos += 4;
  pos += 4;  // Errors (not used for classification)
  out.classDist.resize(static_cast<size_t>(numClasses_));
  for (int c = 0; c < numClasses_; c++)
  {
    out.classDist[c] = readF32(&buf[pos]);
    pos += 4;
  }

  if (out.nodeType == 0)
    return true;  // leaf
  if (out.nodeType < 0 || out.nodeType > 3)
    return false;
  if (!need(2 + 2))
    return false;
  out.tested = readI16(&buf[pos]);
  pos += 2;
  out.forks = readI16(&buf[pos]);
  pos += 2;
  if (out.forks <= 0 || out.forks > 4096)
    return false;  // sanity (real forks: 2 for cuts, <= declared values)
  if (out.tested < 0 || out.tested >= numAttrs_)
    return false;
  if (out.nodeType == 2)  // ThreshContin: Cut, Lower, Upper
  {
    if (!need(12))
      return false;
    out.cut = readF32(&buf[pos]);
    pos += 4;
    pos += 8;  // Lower, Upper (unused)
  }
  else if (out.nodeType == 3)  // BrSubset: per-branch byte sets (unused)
  {
    // Bytes = (MaxAttVal[tested] >> 3) + 1 per branch; consume so the
    // stream stays in sync. Classification then treats the node as
    // "value unknown" and distributes (documented degradation; our
    // trees never contain BrSubset because training runs without -s).
    const size_t maxAttVal =
        static_cast<size_t>(valueLists_[out.tested].size());
    const size_t bytes = (maxAttVal >> 3) + 1;
    for (short v = 0; v < out.forks; v++)
    {
      if (!need(bytes))
        return false;
      pos += bytes;
    }
  }

  out.branches.resize(static_cast<size_t>(out.forks));
  for (short v = 0; v < out.forks; v++)
    if (!parseNode(buf, pos, out.branches[v]))
      return false;
  return true;
}

void C45Model::walk(const Node& n, const std::vector<CaseVal>& vals,
                    float weight, std::vector<float>& classSum) const
{
  switch (n.nodeType)
  {
    case 0:  // leaf
      if (n.items > 0.f)
      {
        for (int c = 0; c < numClasses_; c++)
          if (n.classDist[c] != 0.f)
            classSum[c] += weight * n.classDist[c] / n.items;
      }
      else
      {
        classSum[n.leaf] += weight;
      }

      return;

    case 1:  // BrDiscr: branch = DVal (1-based .names position)
    {
      const short v = vals[n.tested].d;
      if (v > 0 && v <= n.forks)
      {
        walk(n.branches[v - 1], vals, weight, classSum);
      }
      else
      {
        // Unknown / out-of-range value: distribute over all branches
        // weighted by branch items (classify.c's fallback).
        for (short b = 0; b < n.forks; b++)
        {
          const float w =
              n.items > 0.f ? weight * n.branches[b].items / n.items : 0.f;
          walk(n.branches[b], vals, w, classSum);
        }
      }

      return;
    }

    case 2:  // ThreshContin: branch 1 iff Cv <= Cut, else branch 2
    {
      const float cv = vals[n.tested].c;
      const short b = (cv <= n.cut) ? 0 : 1;
      walk(n.branches[b], vals, weight, classSum);
      return;
    }

    default:  // BrSubset (never produced): treat as unknown, distribute
      for (short b = 0; b < n.forks; b++)
      {
        const float w =
            n.items > 0.f ? weight * n.branches[b].items / n.items : 0.f;
        walk(n.branches[b], vals, w, classSum);
      }

      return;
  }
}

std::string C45Model::classify(const std::vector<std::string>& values) const
{
  if (!loaded_ || static_cast<int>(values.size()) != numAttrs_)
    return "";

  std::vector<CaseVal> vals(static_cast<size_t>(numAttrs_));
  for (int i = 0; i < numAttrs_; i++)
  {
    if (discrete_[i])
    {
      // DVal = 1-based position in the declared value list, 0 unknown.
      const std::vector<std::string>& list = valueLists_[i];
      short dv = 0;
      for (size_t k = 0; k < list.size(); k++)
        if (list[k] == values[i])
        {
          dv = static_cast<short>(k) + 1;
          break;
        }

      vals[i].d = dv;
    }
    else
    {
      vals[i].c = static_cast<float>(std::strtod(values[i].c_str(), nullptr));
    }
  }

  std::vector<float> classSum(static_cast<size_t>(numClasses_), 0.f);
  walk(root_, vals, 1.0f, classSum);

  // Category()'s tie-break: first maximum wins (strict >, ascending).
  int best = 0;
  for (int c = 1; c < numClasses_; c++)
    if (classSum[c] > classSum[best])
      best = c;
  return classNames_[best];
}

}  // namespace tetris