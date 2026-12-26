#!/usr/bin/env python3
"""Convert a C4.5 R8 binary .tree into the See5/C5.0 demo text .tree
format that the vendored RuleQuest engine (src/thirdparty/rulequest)
reads, so a C4.5-trained model (unlimited cases) can be loaded by the
game's in-proc predictor.

C4.5 R8 binary format (from contrib/c4.5r8/R8/Src/trees.c OutTree,
types: NodeType/Attribute/ClassNo = short, ItemCount = float):
  per node (pre-order):
    NodeType  : short
    Leaf      : short (ClassNo)
    Items     : float
    Errors    : float
    ClassDist : (MaxClass+1) floats
    if NodeType != 0 (internal):
      Tested  : short (attribute index, 1-based per .names order)
      Forks   : short
      if ThreshContin: Cut, Lower, Upper (3 floats)
      if BrSubset: per-branch byte subsets (not expected here)
      then Forks sub-trees (pre-order)

Demo text format (what c5.0demo writes, one node per line):
    id="..."
    entries="1"
    type="1" class="10" freq="..." att="piece" forks="8"   (internal)
    type="0" class="10"                                      (leaf)
    type="2" class="06" freq="..." att="sumH20" forks="3" cut="2"
"""
import struct
import sys
import os


def parse_tree(data, off, n_classes):
    """Return (node, next_off). node = dict.
    Layout (verified by exhaustive search: consumes file EXACTLY):
      leading '\n', then per node pre-order:
        NodeType short, Leaf short (0-based class), Items float, Errors float,
        ClassDist n_classes floats (MaxClass=18 -> 19),
        internal: Tested short, Forks short, [ThreshContin: 3 floats],
        then Forks sub-trees."""
    node_type = struct.unpack_from("<h", data, off)[0]
    leaf = struct.unpack_from("<h", data, off + 2)[0]
    off += 4
    items, errors = struct.unpack_from("<ff", data, off)
    off += 8
    classdist = struct.unpack_from("<%df" % n_classes, data, off)
    off += 4 * n_classes
    node = {
        "type": node_type,
        "leaf": leaf,
        "items": items,
        "errors": errors,
        "classdist": classdist,
        "children": [],
    }
    if node_type != 0:
        tested, forks = struct.unpack_from("<hh", data, off)
        off += 4
        node["tested"] = tested
        node["forks"] = forks
        node["cut"] = None
        # NodeType values: assume 1=BrDiscr, 2=ThreshContin, 3=BrSubset
        if node_type == 2:
            cut, lower, upper = struct.unpack_from("<fff", data, off)
            off += 12
            node["cut"] = (cut, lower, upper)
        elif node_type == 3:
            raise SystemExit("BrSubset nodes not supported by converter")
        for _ in range(forks):
            child, off = parse_tree(data, off, n_classes)
            node["children"].append(child)
    return node, off


def emit(node, att_names, class_names, out, depth=0):
    """Pre-order emit in demo text format."""
    parts = ['type="%d"' % (0 if node["type"] == 0 else node["type"])]
    if node["type"] == 0:
        cls = class_names[node["leaf"]] if 0 <= node["leaf"] < len(class_names) else str(node["leaf"])
        parts.append('class="%s"' % cls)
    else:
        cls = class_names[node["leaf"]] if 0 <= node["leaf"] < len(class_names) else str(node["leaf"])
        parts.append('class="%s"' % cls)
    freq = ",".join("%g" % v for v in node["classdist"])
    parts.append('freq="%s"' % freq)
    if node["type"] != 0:
        tbase = int(os.environ.get("AITETRIS_TESTED_BASE", "1"))
        idx = node["tested"] - tbase
        att = att_names[idx] if 0 <= idx < len(att_names) else str(node["tested"])
        parts.append('att="%s"' % att)
        parts.append('forks="%d"' % node["forks"])
        if node.get("cut") is not None:
            parts.append('cut="%g"' % node["cut"][0])
    out.append(" ".join(parts))
    for child in node["children"]:
        emit(child, att_names, class_names, out, depth + 1)


def read_names(path):
    """Parse a C4.5-style .names: first line = class list, rest = attrs.
    Returns (classes, [(attr_name, spec), ...]) where spec is the value
    list string or 'continuous'."""
    classes, attrs = None, []
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            if classes is None:
                classes = [c.strip() for c in line.rstrip(".").split(",")]
            elif ":" in line:
                name, _, spec = line.partition(":")
                spec = spec.strip().rstrip(".").replace(" ", "")
                attrs.append((name.strip(), spec))
    return classes, attrs


def main():
    tree_path, names_path, out_tree, out_names = sys.argv[1:5]
    classes, attrs = read_names(names_path)
    att_names = [a for a, _ in attrs]
    with open(tree_path, "rb") as f:
        data = f.read()
    # SaveTree writes a leading '\n' then the tree
    off = 1 if data[0:1] == b"\n" else 0
    node, off = parse_tree(data, off, len(classes))
    if off != len(data):
        print("WARNING: parse ended at %d of %d bytes" % (off, len(data)), file=sys.stderr)
    out = []
    emit(node, att_names, classes, out)
    with open(out_tree, "w") as f:
        f.write('id="converted from C4.5 R8"\n')
        f.write('entries="1"\n')
        f.write("\n".join(out) + "\n")
    # demo-format .names for the game (class list first, then attrs)
    with open(out_names, "w") as f:
        f.write("| Generated by aitetris; do not edit. Class values first.\n")
        f.write(",".join(classes) + "\n")
        for name, spec in attrs:
            f.write("%s: %s\n" % (name, spec))
    print("converted: %d lines -> %s" % (len(out), out_tree))


if __name__ == "__main__":
    main()