// c45_model.h — native in-process C4.5 R8 tree classification.
//
// The C4.5 R8 trainer (contrib/c4.5r8, uncapped training) writes
// <stem>.names (text) and <stem>.tree (raw binary: little-endian,
// preorder walk of the TreeRec fields — see OutTree in trees.c).
// This class parses both directly and walks the tree with exactly the
// semantics of the R8 classifier (classify.c Classify/Category), so
// training can use C4.5 while classification stays in-process: no
// subprocess, no format conversion (the C5.0 text-format conversion
// was abandoned — the two formats are semantically incompatible).
//
// Contract mirrors InProcModel (c50_inproc.h): load(dir, stem) reads
// <dir>/<stem>.names + <stem>.tree; classify(values) takes the
// attribute values as strings in .names attribute order and returns
// the class string, or "" when the model is inert or the case count
// mismatches. Degrades gracefully on malformed input (never throws,
// never exits — unlike the vendored C5.0 engine's Error()).
#ifndef TETRIS_C45_MODEL_H
#define TETRIS_C45_MODEL_H

#include <string>
#include <vector>

namespace tetris
{

class C45Model
{
 public:
  C45Model() = default;
  ~C45Model();
  C45Model(const C45Model&) = delete;
  C45Model& operator=(const C45Model&) = delete;

  // Load <dir>/<stem>.names + <stem>.tree. Returns false (leaving the
  // object inert) when a file is missing or unparsable.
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
    return loaded_ ? numAttrs_ : 0;
  }

  // Classify one case: `values` holds the attribute values as strings,
  // in .names attribute order. Returns the predicted class string (an
  // exact .names class value), or "" when inert / size mismatch.
  //
  // Mirrors classify.c: leaf nodes contribute ClassDist/Items * weight;
  // discrete tests index branches by the value's 1-based position in
  // the attribute's .names value list (unknown values distribute over
  // all branches, weighted by branch items); continuous tests take
  // branch 1 iff value <= Cut. The final class is the first maximum of
  // the accumulated class sums (Category's tie-break). All arithmetic
  // is float, matching the R8 engine bit-for-bit on this architecture.
  std::string classify(const std::vector<std::string>& values) const;

 private:
  // One tree node, mirroring C4.5's TreeRec as written by OutTree:
  // NodeType(short) Leaf(short) Items(float) Errors(float)
  // ClassDist[numClasses](floats); internal nodes add
  // Tested(short) Forks(short), then per node type: ThreshContin adds
  // Cut/Lower/Upper (floats), BrSubset adds per-branch byte sets
  // (never produced: training runs without -s), then Forks children in
  // write order (= C4.5 branch ids 1..Forks).
  struct Node
  {
    short nodeType = 0;  // 0=leaf, 1=BrDiscr, 2=ThreshContin, 3=BrSubset
    short leaf = 0;      // class index (leaf fallback when Items==0)
    float items = 0.f;
    std::vector<float> classDist;  // numClasses_ entries
    short tested = 0;              // attribute index (internal nodes)
    short forks = 0;
    float cut = 0.f;  // ThreshContin threshold
    std::vector<Node> branches;    // write order = branch ids 1..forks
  };

  // One case value per attribute: discrete index (1-based position in
  // the attribute's .names value list, 0 = unknown) or continuous float.
  struct CaseVal
  {
    short d = 0;
    float c = 0.f;
  };

  bool loadNames(const std::string& path);
  bool loadTree(const std::string& path);
  bool parseNode(const std::vector<unsigned char>& buf, size_t& pos,
                 Node& out) const;
  void walk(const Node& n, const std::vector<CaseVal>& vals, float weight,
            std::vector<float>& classSum) const;

  bool loaded_ = false;
  int numAttrs_ = 0;
  int numClasses_ = 0;
  std::vector<std::string> classNames_;               // index = class no
  std::vector<std::string> attrNames_;                // .names order
  std::vector<char> discrete_;                         // per attribute
  std::vector<std::vector<std::string>> valueLists_;   // discrete only
  Node root_;
};

}  // namespace tetris

#endif  // TETRIS_C45_MODEL_H