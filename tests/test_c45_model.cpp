// test_c45_model.cpp — native C4.5 R8 tree reader (Catch2).
//
// The .tree binary layout is hand-built here exactly as OutTree in
// contrib/c4.5r8/R8/Src/trees.c writes it (NodeType, Leaf, Items,
// Errors, ClassDist[numClasses]; internal: Tested, Forks, [Cut/Lower/
// Upper], children in preorder), so the reader is verified against the
// format spec independently of any C4.5 run. Real-model end-to-end
// verification happens through bench_autoplay.
#include "c45_model.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{

void appendI16(std::vector<unsigned char>& buf, short v)
{
  unsigned char b[2];
  std::memcpy(b, &v, sizeof(b));
  buf.insert(buf.end(), b, b + 2);
}

void appendF32(std::vector<unsigned char>& buf, float v)
{
  unsigned char b[4];
  std::memcpy(b, &v, sizeof(b));
  buf.insert(buf.end(), b, b + 4);
}

struct NodeSpec
{
  short type = 0;  // 0=leaf, 1=BrDiscr, 2=ThreshContin
  short leaf = 0;
  float items = 0.f;
  std::vector<float> dist;
  short tested = 0;
  short forks = 0;
  float cut = 0.f;
  std::vector<NodeSpec> kids;
};

// Serialize one node + its subtree in OutTree order (preorder).
void appendNode(std::vector<unsigned char>& buf, const NodeSpec& n,
                int numClasses)
{
  appendI16(buf, n.type);
  appendI16(buf, n.leaf);
  appendF32(buf, n.items);
  appendF32(buf, 0.f);  // Errors (unused)
  for (int c = 0; c < numClasses; c++)
    appendF32(buf, c < static_cast<int>(n.dist.size()) ? n.dist[c] : 0.f);
  if (n.type != 0)
  {
    appendI16(buf, n.tested);
    appendI16(buf, n.forks);
    if (n.type == 2)
    {
      appendF32(buf, n.cut);
      appendF32(buf, 0.f);  // Lower
      appendF32(buf, 0.f);  // Upper
    }

    for (const auto& k : n.kids)
      appendNode(buf, k, numClasses);
  }
}

std::string writeModel(const std::string& dir, const std::string& names,
                       const std::vector<unsigned char>& treeBuf)
{
  std::string cmd = "mkdir -p '" + dir + "'";
  if (system(cmd.c_str()) != 0)
  {
  }

  {
    std::ofstream nf(dir + "/model.names");
    nf << names;
  }

  {
    std::ofstream tf(dir + "/model.tree", std::ios::binary);
    tf.put(static_cast<char>('\n'));  // SaveTree's leading newline
    tf.write(reinterpret_cast<const char*>(treeBuf.data()),
             static_cast<std::streamsize>(treeBuf.size()));
  }

  return dir;
}

const char* kNames =
    "0, 1.\n"
    "piece: 0, 1, 2.\n"
    "x: continuous.\n";

}  // namespace

TEST_CASE("C45Model: discrete root branches by DVal, ties take first max",
          "[c45]")
{
  // Root: BrDiscr on piece (attr 0), forks=3:
  //   piece="0" -> DVal 1 -> leaf dist {1,0} items 4  -> "0"
  //   piece="1" -> DVal 2 -> leaf dist {0,1} items 4  -> "1"
  //   piece="2" -> DVal 3 -> leaf dist {0.5,0.5}     -> tie -> "0"
  NodeSpec leaf0;
  leaf0.type = 0;
  leaf0.items = 4.f;
  leaf0.dist = {1.f, 0.f};
  NodeSpec leaf1;
  leaf1.type = 0;
  leaf1.items = 4.f;
  leaf1.dist = {0.f, 1.f};
  NodeSpec leafTie;
  leafTie.type = 0;
  leafTie.items = 4.f;
  leafTie.dist = {0.5f, 0.5f};

  NodeSpec root;
  root.type = 1;  // BrDiscr
  root.leaf = 0;
  root.items = 12.f;
  root.dist = {12.f, 6.f};
  root.tested = 0;  // piece
  root.forks = 3;
  root.kids = {leaf0, leaf1, leafTie};

  std::vector<unsigned char> buf;
  appendNode(buf, root, 2);
  writeModel("/tmp/test_c45_model_disc", kNames, buf);
  tetris::C45Model m;
  REQUIRE(m.load("/tmp/test_c45_model_disc", "model"));
  REQUIRE(m.attrCount() == 2);
  REQUIRE(m.classify({"0", "7"}) == "0");
  REQUIRE(m.classify({"1", "7"}) == "1");
  REQUIRE(m.classify({"2", "7"}) == "0");  // tie -> first max
  // Unknown discrete value ("9" not in the .names list) -> DVal 0 ->
  // distribute over branches weighted by items; sums tie -> "0".
  REQUIRE(m.classify({"9", "7"}) == "0");
  // Wrong arity -> inert result.
  REQUIRE(m.classify({"0"}).empty());
  m.release();
  REQUIRE_FALSE(m.loaded());
  REQUIRE(m.classify({"0", "7"}).empty());
}

TEST_CASE("C45Model: continuous root thresholds on <= Cut", "[c45]")
{
  // Root: ThreshContin on x (attr 1), cut=0.5, forks=2:
  //   x <= 0.5 -> branch 1 -> leaf "0"; x > 0.5 -> branch 2 -> "1"
  NodeSpec le, gt;
  le.type = 0;
  le.items = 2.f;
  le.dist = {1.f, 0.f};
  gt.type = 0;
  gt.items = 2.f;
  gt.dist = {0.f, 1.f};
  NodeSpec root;
  root.type = 2;  // ThreshContin
  root.leaf = 0;
  root.items = 4.f;
  root.dist = {2.f, 2.f};
  root.tested = 1;  // x
  root.forks = 2;
  root.cut = 0.5f;
  root.kids = {le, gt};

  std::vector<unsigned char> buf;
  appendNode(buf, root, 2);
  writeModel("/tmp/test_c45_model_cont", kNames, buf);
  tetris::C45Model m;
  REQUIRE(m.load("/tmp/test_c45_model_cont", "model"));
  REQUIRE(m.classify({"0", "-1"}) == "0");
  REQUIRE(m.classify({"0", "0.5"}) == "0");   // <= Cut
  REQUIRE(m.classify({"0", "0.75"}) == "1");  // > Cut
  REQUIRE(m.classify({"0", "2"}) == "1");
}

TEST_CASE("C45Model: missing/corrupt models degrade to inert", "[c45]")
{
  tetris::C45Model m;
  REQUIRE_FALSE(m.load("/tmp/test_c45_model_missing", "model"));
  REQUIRE_FALSE(m.loaded());
  REQUIRE(m.classify({"0", "1"}).empty());

  // Truncated tree: header promises more bytes than the file holds.
  NodeSpec leaf;
  leaf.type = 0;
  leaf.items = 1.f;
  leaf.dist = {1.f, 0.f};
  std::vector<unsigned char> buf;
  appendNode(buf, leaf, 2);
  buf.resize(buf.size() / 2);
  writeModel("/tmp/test_c45_model_trunc", kNames, buf);
  tetris::C45Model m2;
  REQUIRE_FALSE(m2.load("/tmp/test_c45_model_trunc", "model"));
  REQUIRE_FALSE(m2.loaded());
}