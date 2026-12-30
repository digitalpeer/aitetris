#!/usr/bin/env python3
"""make_figs.py — regenerate every figure in docs/paper/figs/.

Deterministic, dependency-free (Python 3 stdlib only). Two kinds of figures:

  * schematic (fig1, fig2): hand-placed SVG boxes/arrows, generated from
    constants in this file — edit here, re-run, commit the SVGs.
  * data (fig3..fig6): measured experiment numbers. The constants below are
    transcribed from the repo's own measurement docs (source noted per table);
    fig6 is computed live from sessions/golden/training.csv when present,
    else from the embedded snapshot.

Usage:  python3 docs/paper/make_figs.py   (from the repo root, or anywhere)
Output: docs/paper/figs/*.svg  (overwritten)
"""

import csv
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
FIGS = os.path.join(HERE, "figs")

# --------------------------------------------------------------------------
# Measured constants (transcribed from the repo's measurement docs)
# --------------------------------------------------------------------------

# docs/training-schema.md — "Learning curve: why 100K rows?" (splithalf,
# stride-sampled from the 400K-row golden set; reproduce: scripts/learning-curve.sh)
LEARNING_CURVE = [
    # (train N, heldout agreement %, insample agreement %)
    (5000, 16.67, 65.42),
    (10000, 22.58, 69.15),
    (25000, 37.38, 74.08),
    (50000, 44.39, 75.88),
    (100000, 49.08, 77.88),
    (200000, 56.50, 80.42),
]

# docs/paper/PAPER.md §7.2 — "Bench table (bench_autoplay, 60 games, seed 20261225, level 0)"
BENCH_VARIANTS = [
    # (label, pieces/game mean)
    ("Baseline golden (400K rows)", 57.0),
    ("Evaluator tree (819K rows)", 58.4),
    ("DAgger union (451K rows)", 56.0),
    ("DAgger on-policy only (50K rows)", 28.2),
    ("Mirror augmentation (801K rows)", 63.5),
    ("GA-tuned teacher redistill (400K)", 49.6),
]

# docs/training-schema.md — "Pruning sweep on fixed data"
PRUNING = [
    # (C45_OPTS, heldout %, insample %)
    ("default (-c 25 -m 2)", 43.28, 75.46),
    ("-c 10 -m 10", 40.18, 49.71),
    ("-c 5 -m 25", 34.15, 39.13),
    ("-c 25 -m 50", 28.73, 32.60),
]

# docs/training-schema.md — schema / target ablations (splithalf heldout)
SCHEMA_ABLATIONS = [
    ("s0 raw 14, joint (pre-fix)", 40.42, 75.51),
    ("s10 engineered, joint", 36.87, 65.17),
    ("s11 coarse+engineered, joint", 36.77, 60.01),
    ("s0 raw 14, joint (fixed data)", 43.28, 75.46),
    ("s0 raw 14, split target (fixed)", 30.07, 66.31),
]

# Snapshot of sessions/golden/training.csv distributions (400,747 rows,
# seed 20261225, gen_golden greedy teacher). Embedded so the figures can be
# regenerated anywhere; make_figs.py recomputes from the live CSV when present.
GOLDEN_PIECE_ORDER = ["I", "O", "T", "S", "Z", "J", "L"]
GOLDEN_SNAPSHOT = {
    "rows": 400747,
    "pieces": [58002, 56916, 57269, 57188, 57197, 56898, 57277],
    "orients": [159761, 144835, 54447, 41704],
    "hcols": [71085, 36991, 41904, 39887, 40655, 39783, 41779, 38694, 39835, 10134],
    # per piece index 0..6 (enum PieceType: I,O,T,S,Z,J,L): counts of orient classes 0..3
    "piece_orient": [
        [19060, 38942, 0, 0],       # I (2 classes)
        [56916, 0, 0, 0],           # O (1 class)
        [12052, 13658, 17805, 13754],  # T (4 classes)
        [25054, 32134, 0, 0],       # S (2 classes)
        [25268, 31929, 0, 0],       # Z (2 classes)
        [10584, 19707, 18344, 8263],   # J (4 classes)
        [10827, 8465, 18298, 19687],   # L (4 classes)
    ],
}

# Paul Tol muted palette
BLUE = "#4477AA"
CYAN = "#66CCEE"
GREEN = "#228833"
YELLOW = "#CCBB44"
RED = "#EE6677"
PURPLE = "#AA3377"
GREY = "#999999"
INK = "#1a1a1a"

FONT = "Helvetica, Arial, sans-serif"


def esc(s):
    return (str(s).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;"))


def svg_open(w, h):
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" '
        f'viewBox="0 0 {w} {h}" font-family="{FONT}">'
        f'<rect width="{w}" height="{h}" fill="white"/>'
    )


def text(x, y, s, size=13, anchor="start", fill=INK, weight="normal"):
    return (
        f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" '
        f'fill="{fill}" font-weight="{weight}">{esc(s)}</text>'
    )


def write_svg(name, body):
    os.makedirs(FIGS, exist_ok=True)
    path = os.path.join(FIGS, name)
    with open(path, "w") as f:
        f.write(body + "</svg>\n")
    print("wrote", os.path.relpath(path, ROOT))


# --------------------------------------------------------------------------
# fig1 — architecture layers
# --------------------------------------------------------------------------

def fig1_architecture():
    W, H = 880, 560
    s = [svg_open(W, H)]
    s.append(text(W // 2, 30, "fig1 — system architecture (layer stack)", 16, "middle", INK, "bold"))

    layers = [
        ("UI layer  —  src/ui.cpp (the only file that includes ncurses)",
         "play / train / autoplay modes · actors: tree · net · search · undo · game-over rescue", CYAN),
        ("Session layer  —  src/session.{h,cpp}",
         "sessions/<name>/training.csv (append per row) · rules.txt · model.net/opts/train.log · top-scores · $AITETRIS_SESSIONS", GREEN),
        ("Tool layer  —  tools/ (headless generators & benchmarks)",
         "gen_golden · gen_search · gen_dagger · gen_evaldata · mirror_augment · learnability · bench_autoplay · probe_play · synth_control", YELLOW),
        ("Model layer  —  RowClassifier seam (src/classify.h): C4.5 glue + hand-written MLP",
         "tree: native C4.5 R8 trainer subprocess (uncapped) → .data/.names/.tree · rules.txt dump · net: 26→hidden(tanh)→two softmax heads, hand-written Adam, OpenMP · model.net", PURPLE),
        ("Feature layer  —  src/feature_rows.{h,cpp}",
         "extractSpawnFeatures: the SINGLE code path shared by recorder and autoplay · 14 features · canonical orient class · hcol label", RED),
        ("Engine layer  —  src/game.{h,cpp} (pure logic, no I/O)",
         "deterministic seeded RNG · 10×18 board · classic rules (40/100/300/1200 × (level+1)) · unbounded undo stack", BLUE),
    ]
    y = 60
    bh = 62
    gap = 14
    for i, (title, sub, color) in enumerate(layers):
        s.append(f'<rect x="60" y="{y}" width="{W-120}" height="{bh}" rx="6" fill="{color}" fill-opacity="0.16" stroke="{color}" stroke-width="1.5"/>')
        s.append(f'<rect x="60" y="{y}" width="6" height="{bh}" fill="{color}"/>')
        s.append(text(80, y + 25, title, 13.5, "start", INK, "bold"))
        s.append(text(80, y + 46, sub, 11.5, "start", "#444"))
        y += bh + gap
        if i < len(layers) - 1:
            cx = W // 2
            s.append(f'<path d="M {cx} {y-gap} l 0 {gap-4} m -5 -6 l 5 7 l 5 -7" stroke="{GREY}" stroke-width="1.5" fill="none"/>')
    s.append(text(W // 2, y + 16, "invariant: features are extracted in exactly one place (feature layer) — recorder and autoplay cannot diverge", 12, "middle", "#666"))
    write_svg("fig1-architecture.svg", "".join(s))


# --------------------------------------------------------------------------
# fig2 — teacher / dataset / training pipeline
# --------------------------------------------------------------------------

def fig2_pipeline():
    W, H = 920, 620
    s = [svg_open(W, H)]
    s.append(text(W // 2, 28, "fig2 — teachers, datasets, training and evaluation pipeline", 16, "middle", INK, "bold"))

    def box(x, y, w, h, title, sub, color, tsize=12.5):
        s.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="6" fill="{color}" fill-opacity="0.14" stroke="{color}" stroke-width="1.5"/>')
        s.append(text(x + w // 2, y + 20, title, tsize, "middle", INK, "bold"))
        for i, line in enumerate(sub):
            s.append(text(x + w // 2, y + 38 + i * 15, line, 10.5, "middle", "#444"))

    def arrow(x1, y1, x2, y2, color="#777", dashed=False, label=None, lx=0, ly=0):
        dash = ' stroke-dasharray="5,4"' if dashed else ""
        s.append(f'<path d="M {x1} {y1} L {x2} {y2}" stroke="{color}" stroke-width="1.6" fill="none"{dash} marker-end="url(#ah)"/>')
        if label:
            s.append(text((x1 + x2) // 2 + lx, (y1 + y2) // 2 + ly, label, 10.5, "middle", "#555"))

    s.append('<defs><marker id="ah" markerWidth="9" markerHeight="9" refX="7" refY="3.2" orient="auto">'
             '<path d="M0,0 L8,3.2 L0,6.4 z" fill="#777"/></marker></defs>')

    # teachers (left column)
    box(30, 70, 200, 66, "gen_golden  (greedy 1-ply)", ["argmax scoreBoard after current piece", "→ sessions/golden (400,747 rows)", "seed 20261225"], BLUE)
    box(30, 160, 200, 66, "gen_search  (1-piece lookahead)", ["value = s1 + best(next piece)", "→ ga400k / gasess (GA experiments)", "2-ply teacher also in gen_dagger"], CYAN)
    box(30, 250, 200, 66, "gen_evaldata  (evaluator form)", ["board → teacher value, graded 0-9", "→ evaltb (819K rows)", "evaluator-tree formulation"], GREEN)
    box(30, 340, 200, 66, "mirror_augment", ["reverse h0..h9, mirror hcol,", "remap chiral orients (S↔Z, J↔L)", "→ goldenmir (801K rows)"], YELLOW)
    box(30, 430, 200, 66, "human sessions  (train mode)", ["recorder appends one row per lock", "features at spawn, label at lock", "→ mine1, dagger_r1..r4"], RED)

    # dataset + training (middle)
    box(300, 160, 190, 80, "training.csv", ["18 fixed columns:", "piece,next,h0..h9,holes,bump,", "level,orient,hcol,lines", "(rich superset; schema can iterate)"], PURPLE, 12)
    box(300, 280, 190, 74, "splithalf protocol", ["shuffle, split 50/50;", "train on N rows, measure", "heldout agreement vs teacher", "(tools/learnability)"], PURPLE, 12)
    box(300, 396, 190, 74, "native C4.5 R8 trainer", ["contrib/c4.5r8, NO case cap", "-c 25 -m 2 (default pruning)", "→ .data/.names → .tree + rules.txt"], PURPLE, 12)

    # consumption (right column)
    box(580, 160, 190, 66, "C45Model (in-process)", ["parse .names + .tree,", "walk with classify.c semantics", "(float, first-maximum tie-break)"], BLUE)
    box(580, 262, 190, 66, "Predictor → autoplay actor", ["OH class → orientation + hcol", "moveToHcol + soft drop", "(src/placement.h primitives)"], BLUE)
    box(580, 364, 190, 66, "bench_autoplay", ["N games, fixed seed + level", "pieces/game = the ground-truth", "metric for every variant"], GREEN)
    box(580, 466, 190, 66, "learnability / probe_play", ["splithalf agreement, regret", "percentiles; play-time tree-vs-", "search agreement"], GREEN)

    arrow(230, 103, 300, 190, label="greedy labels", lx=0, ly=-8)
    arrow(230, 193, 300, 200)
    arrow(230, 283, 300, 215)
    arrow(230, 373, 300, 300, dashed=True, label="mirror doubles", lx=30, ly=-6)
    arrow(230, 463, 300, 330, dashed=True, label="DAgger rounds", lx=-10, ly=14)
    arrow(490, 200, 580, 193)
    arrow(490, 320, 395, 396, color="#999")
    arrow(490, 433, 580, 300, color="#999")
    arrow(490, 433, 580, 400, color="#999", dashed=True)
    arrow(490, 433, 675, 466, color="#999", dashed=True)
    # DAgger feedback loop: actor policy generates on-policy states, teacher labels them
    s.append(f'<path d="M 675 328 C 760 328 800 300 800 240 C 800 120 700 90 560 90 C 400 90 250 95 232 100" stroke="{RED}" stroke-width="1.8" fill="none" stroke-dasharray="6,4" marker-end="url(#ah)"/>')
    s.append(text(560, 78, "DAgger loop: the actor's own spawn states become the next round's training rows (gen_dagger)", 11, "middle", RED))
    s.append(text(W // 2, H - 14, "every recorded (features → label) pair uses placement legality from the public Game API only — no state the real game cannot reach", 11, "middle", "#666"))
    write_svg("fig2-pipeline.svg", "".join(s))


# --------------------------------------------------------------------------
# fig3 — learning curve (heldout / insample vs train N)
# --------------------------------------------------------------------------

def fig3_learning_curve():
    W, H = 760, 440
    s = [svg_open(W, H)]
    s.append(text(W // 2, 26, "fig3 — learning curve: agreement vs training rows (splithalf, golden set)", 15, "middle", INK, "bold"))

    x0, x1 = 90, W - 40
    y0, y1 = H - 70, 60
    import math
    lx0, lx1 = math.log10(4000), math.log10(600000)
    ly0, ly1 = 0.0, 90.0

    def X(n):
        return x0 + (math.log10(n) - lx0) / (lx1 - lx0) * (x1 - x0)

    def Y(v):
        return y0 - (v - ly0) / (ly1 - ly0) * (y0 - y1)

    # grid
    for v in range(0, 91, 10):
        s.append(f'<line x1="{x0}" y1="{Y(v)}" x2="{x1}" y2="{Y(v)}" stroke="#eee" stroke-width="1"/>')
        s.append(text(x0 - 8, Y(v) + 4, str(v), 10.5, "end", "#666"))
    for n in [5000, 10000, 25000, 50000, 100000, 200000]:
        s.append(f'<line x1="{X(n)}" y1="{y0}" x2="{X(n)}" y2="{y1}" stroke="#f4f4f4" stroke-width="1"/>')
        lbl = f"{n//1000}K" if n < 1000000 else f"{n//1000000}M"
        s.append(text(X(n), y0 + 18, lbl, 10.5, "middle", "#666"))
    s.append(f'<line x1="{x0}" y1="{y0}" x2="{x1}" y2="{y0}" stroke="#999"/>')
    s.append(f'<line x1="{x0}" y1="{y0}" x2="{x0}" y2="{y1}" stroke="#999"/>')

    def series(points, color, name):
        pts = " ".join(f"{X(n):.1f},{Y(h):.1f}" for n, h, _ in points)
        s.append(f'<polyline points="{pts}" fill="none" stroke="{color}" stroke-width="2.2"/>')
        for n, h, ins in points:
            s.append(f'<circle cx="{X(n):.1f}" cy="{Y(h):.1f}" r="3.4" fill="{color}"/>')
            s.append(text(X(n) + 6, Y(h) - 6, f"{h:.1f}", 10, "start", color))

    series([(n, h, i) for n, h, i in LEARNING_CURVE], BLUE, "heldout")
    series([(n, i, h) for n, h, i in LEARNING_CURVE], GREY, "insample")
    s.append(text(x0 + 14, y1 + 20, "— heldout agreement (tree vs teacher, unseen half)", 11.5, "start", BLUE))
    s.append(text(x0 + 14, y1 + 36, "— insample agreement", 11.5, "start", "#777"))

    # bench annotations
    s.append(f'<line x1="{X(100000)}" y1="{y0}" x2="{X(100000)}" y2="{y1}" stroke="{RED}" stroke-width="1.2" stroke-dasharray="4,3"/>')
    s.append(f'<line x1="{X(400000)}" y1="{y0}" x2="{X(400000)}" y2="{y1}" stroke="{RED}" stroke-width="1.2" stroke-dasharray="4,3"/>')
    s.append(text(X(100000) + 5, y0 - 26, "bench: 41.2 pieces/game @100K", 10.5, "start", RED))
    s.append(text(X(400000) - 5, y0 - 8, "bench: 57.0 @400K golden", 10.5, "end", RED))
    s.append(text(W // 2, H - 16, "heldout climbs monotonically through 200K with no plateau — dataset size is a live axis (docs/training-schema.md)", 11.5, "middle", "#555"))
    write_svg("fig3-learning-curve.svg", "".join(s))


# --------------------------------------------------------------------------
# fig4 — bench variants (horizontal bars)
# --------------------------------------------------------------------------

def fig4_variants():
    W, H = 780, 380
    s = [svg_open(W, H)]
    s.append(text(W // 2, 26, "fig4 — bench_autoplay: mean pieces/game by training-data variant", 15, "middle", INK, "bold"))
    s.append(text(W // 2, 44, "60 games, seed 20261225, level 0 (paper §7.2 bench table)", 11, "middle", "#666"))

    x0 = 250
    x1 = W - 70
    vmax = 70.0
    y = 70
    bh = 34
    gap = 12
    colors = [BLUE, CYAN, YELLOW, RED, GREEN, PURPLE]
    for (label, val), c in zip(BENCH_VARIANTS, colors):
        w = (val / vmax) * (x1 - x0)
        s.append(f'<rect x="{x0}" y="{y}" width="{w:.1f}" height="{bh}" rx="3" fill="{c}" fill-opacity="0.75" stroke="{c}"/>')
        s.append(text(x0 - 10, y + bh // 2 + 4, label, 12, "end", INK))
        s.append(text(x0 + w + 8, y + bh // 2 + 4, f"{val:.1f}", 12, "start", INK, "bold"))
        y += bh + gap
    # baseline reference line
    bx = x0 + (57.0 / vmax) * (x1 - x0)
    s.append(f'<line x1="{bx:.1f}" y1="60" x2="{bx:.1f}" y2="{y - gap + 6}" stroke="{RED}" stroke-width="1.3" stroke-dasharray="5,4"/>')
    s.append(text(bx + 5, 66, "baseline 57.0", 10.5, "start", RED))
    s.append(text(W // 2, H - 14, "mirror augmentation is the only variant that clearly beats baseline; GA-tuned teacher loses 13% at production scale", 11.5, "middle", "#555"))
    write_svg("fig4-variants.svg", "".join(s))


# --------------------------------------------------------------------------
# fig5 — pruning sweep (heldout tracks insample: underfitting, not overfitting)
# --------------------------------------------------------------------------

def fig5_pruning():
    W, H = 720, 400
    s = [svg_open(W, H)]
    s.append(text(W // 2, 26, "fig5 — pruning sweep: heldout tracks insample (underfitting the teacher, not classic overfitting)", 14, "middle", INK, "bold"))

    import math
    x0, x1 = 80, W - 40
    y0, y1 = H - 70, 60
    # x: categorical (4 pruning settings), y: %
    n = len(PRUNING)
    bw = (x1 - x0) / n

    def Y(v):
        return y0 - (v - 0) / (90.0 - 0) * (y0 - y1)

    for v in range(0, 91, 15):
        s.append(f'<line x1="{x0}" y1="{Y(v)}" x2="{x1}" y2="{Y(v)}" stroke="#eee"/>')
        s.append(text(x0 - 8, Y(v) + 4, str(v), 10.5, "end", "#666"))
    s.append(f'<line x1="{x0}" y1="{y0}" x2="{x1}" y2="{y0}" stroke="#999"/>')

    for i, (label, held, ins) in enumerate(PRUNING):
        cx = x0 + bw * i + bw / 2
        # insample bar (light) + heldout marker (dark)
        s.append(f'<rect x="{cx - bw*0.28:.1f}" y="{Y(ins):.1f}" width="{bw*0.26:.1f}" height="{y0 - Y(ins):.1f}" fill="{GREY}" fill-opacity="0.45"/>')
        s.append(f'<rect x="{cx + bw*0.02:.1f}" y="{Y(held):.1f}" width="{bw*0.26:.1f}" height="{y0 - Y(held):.1f}" fill="{BLUE}" fill-opacity="0.85"/>')
        s.append(text(cx, Y(ins) - 6, f"{ins:.1f}", 10, "middle", "#666"))
        s.append(text(cx, Y(held) - 6, f"{held:.1f}", 10.5, "middle", BLUE, "bold"))
        s.append(text(cx, y0 + 18, label, 10.5, "middle", INK))
        s.append(text(cx, y0 + 32, f"insample {ins:.1f} / heldout {held:.1f}", 9.5, "middle", "#888"))

    s.append(f'<rect x="{x1 - 150}" y="{y1 + 4}" width="11" height="11" fill="{BLUE}" fill-opacity="0.85"/>')
    s.append(text(x1 - 135, y1 + 14, "heldout", 10.5, "start", "#555"))
    s.append(f'<rect x="{x1 - 70}" y="{y1 + 4}" width="11" height="11" fill="{GREY}" fill-opacity="0.45"/>')
    s.append(text(x1 - 55, y1 + 14, "insample", 10.5, "start", "#555"))
    s.append(text(W // 2, H - 16, "stronger pruning hurts monotonically: the axis-aligned inductive bias — not capacity — is the binding constraint (docs/training-schema.md)", 11, "middle", "#555"))
    write_svg("fig5-pruning.svg", "".join(s))


# --------------------------------------------------------------------------
# fig6 — class space of the golden dataset (computed from the CSV)
# --------------------------------------------------------------------------

def compute_golden_stats():
    path = os.path.join(ROOT, "sessions", "golden", "training.csv")
    if not os.path.exists(path):
        return None
    pieces = [0] * 7
    orients = [0] * 4
    hcols = [0] * 10
    piece_orient = [[0] * 4 for _ in range(7)]
    n = 0
    with open(path) as f:
        for row in csv.reader(f):
            n += 1
            p = int(row[0])
            o = int(row[15])
            h = int(row[16])
            pieces[p] += 1
            orients[o] += 1
            hcols[h] += 1
            piece_orient[p][o] += 1
    return {"rows": n, "pieces": pieces, "orients": orients,
            "hcols": hcols, "piece_orient": piece_orient}


def golden_stats():
    stats = compute_golden_stats()
    if stats is None:
        print("NOTE: sessions/golden/training.csv absent — using embedded snapshot for fig6")
        stats = dict(GOLDEN_SNAPSHOT)
    else:
        print(f"golden rows (live CSV): {stats['rows']}")
    return stats


def fig6_class_space(stats):
    W, H = 900, 460
    s = [svg_open(W, H)]
    s.append(text(W // 2, 26, "fig6 — label space of the golden dataset (400,747 rows, seed 20261225)", 15, "middle", INK, "bold"))

    # left panel: orient-class distribution per piece (grouped bars)
    po = stats["piece_orient"]
    px0, px1 = 70, 430
    py0, py1 = H - 80, 70
    vmax = max(max(r) for r in po)
    vmax = int(vmax * 1.15)
    groupw = (px1 - px0) / 7
    colors = [BLUE, CYAN, GREEN, YELLOW]
    for o in range(4):
        for p in range(7):
            v = po[p][o]
            if v == 0:
                continue
            hgt = (v / vmax) * (py0 - py1)
            x = px0 + groupw * p + groupw * 0.14 + groupw * 0.18 * o
            w = groupw * 0.16
            s.append(f'<rect x="{x:.1f}" y="{py0 - hgt:.1f}" width="{w:.1f}" height="{hgt:.1f}" fill="{colors[o]}" fill-opacity="0.85"/>')
    for p in range(7):
        s.append(text(px0 + groupw * p + groupw / 2, py0 + 18, GOLDEN_PIECE_ORDER[p], 11.5, "middle", INK, "bold"))
    s.append(f'<line x1="{px0}" y1="{py0}" x2="{px1}" y2="{py0}" stroke="#999"/>')
    s.append(text((px0 + px1) // 2, py0 + 38, "piece (orient-class count: O=1, I/S/Z=2, T/J/L=4)", 11, "middle", "#555"))
    # legend
    for o in range(4):
        s.append(f'<rect x="{px0 + 4 + o*70}" y="{py1 - 16}" width="11" height="11" fill="{colors[o]}"/>')
        s.append(text(px0 + 19 + o * 70, py1 - 6, f"class {o}", 10, "start", "#555"))

    # right panel: hcol histogram
    hx0, hx1 = 520, W - 50
    hy0, hy1 = H - 80, 70
    hmax = max(stats["hcols"]) * 1.15
    bw = (hx1 - hx0) / 10
    for c in range(10):
        v = stats["hcols"][c]
        hgt = (v / hmax) * (hy0 - hy1)
        col = RED if c in (0, 9) else BLUE
        s.append(f'<rect x="{hx0 + bw*c + bw*0.12:.1f}" y="{hy0 - hgt:.1f}" width="{bw*0.76:.1f}" height="{hgt:.1f}" fill="{col}" fill-opacity="0.8"/>')
        s.append(text(hx0 + bw * c + bw / 2, hy0 - hgt - 5, f"{v//1000}k", 9.5, "middle", "#555"))
    for c in range(10):
        s.append(text(hx0 + bw * c + bw / 2, hy0 + 18, str(c), 11, "middle", INK))
    s.append(f'<line x1="{hx0}" y1="{hy0}" x2="{hx1}" y2="{hy0}" stroke="#999"/>')
    s.append(text((hx0 + hx1) // 2, hy0 + 38, "hcol label — final left-edge column (red: wall columns)", 11, "middle", "#555"))
    s.append(text(W // 2, H - 14, "left-edge column 0 is over-represented ~7× vs column 9 — an unexplained label asymmetry (see paper §9)", 10.5, "middle", "#888"))
    write_svg("fig6-class-space.svg", "".join(s))


# --------------------------------------------------------------------------
# fig8 — net training tail (data: sessions/golden/model.train.log)
# --------------------------------------------------------------------------

# Embedded snapshot of the golden-session net's logged tail (epochs 259-300
# of 300; the train log keeps only the last 42 epochs). Used only when the
# live log is absent; the live file always wins when present.
NET_LOSS_TAIL = [
    (259, 1.38331, 1.38402), (260, 1.3842, 1.38485), (261, 1.38419, 1.37633),
    (262, 1.38357, 1.37776), (263, 1.38438, 1.38365), (264, 1.38302, 1.36613),
    (265, 1.3828, 1.36802), (266, 1.38236, 1.37579), (267, 1.38264, 1.38905),
    (268, 1.38189, 1.36772), (269, 1.382, 1.37947), (270, 1.3813, 1.39751),
    (271, 1.38066, 1.36405), (272, 1.3803, 1.3816), (273, 1.38027, 1.39206),
    (274, 1.37953, 1.40369), (275, 1.37864, 1.3826), (276, 1.37823, 1.36501),
    (277, 1.37745, 1.36897), (278, 1.37547, 1.39522), (279, 1.37608, 1.36071),
    (280, 1.37574, 1.36794), (281, 1.37468, 1.37224), (282, 1.37467, 1.37431),
    (283, 1.37317, 1.37195), (284, 1.37359, 1.36921), (285, 1.37214, 1.39496),
    (286, 1.37197, 1.37644), (287, 1.37138, 1.35997), (288, 1.37126, 1.36142),
    (289, 1.36933, 1.36892), (290, 1.36899, 1.37863), (291, 1.36888, 1.38005),
    (292, 1.36801, 1.36017), (293, 1.36785, 1.39177), (294, 1.36761, 1.36221),
    (295, 1.36672, 1.3574), (296, 1.36604, 1.35876), (297, 1.36599, 1.36425),
    (298, 1.36524, 1.35795), (299, 1.36498, 1.36433), (300, 1.36403, 1.34919),
]


def fig8_net_loss():
    import re
    pts, total = None, 300
    log = os.path.join(ROOT, "sessions", "golden", "model.train.log")
    if os.path.exists(log):
        found = []
        with open(log, "r", errors="replace") as f:
            for line in f:
                m = re.search(r"epoch (\d+)/(\d+) train_loss=([\d.]+) val_loss=([\d.]+)", line)
                if m:
                    found.append((int(m.group(1)), float(m.group(3)), float(m.group(4))))
                    total = int(m.group(2))
        if found:
            pts = found
    if pts is None:
        pts = NET_LOSS_TAIL
    W, H = 760, 440
    s = [svg_open(W, H)]
    ex0, ex1 = pts[0][0], pts[-1][0]
    s.append(text(W // 2, 26, f"fig8 — golden-session net: training tail (epochs {ex0}\u2013{ex1} of {total})", 15, "middle", INK, "bold"))

    x0, x1 = 90, W - 40
    y0, y1 = H - 70, 60
    ly0, ly1 = 1.34, 1.41

    def X(e):
        return x0 + (e - ex0) / (ex1 - ex0) * (x1 - x0)

    def Y(v):
        return y0 - (v - ly0) / (ly1 - ly0) * (y0 - y1)

    for v in [1.35, 1.36, 1.37, 1.38, 1.39, 1.40]:
        s.append(f'<line x1="{x0}" y1="{Y(v)}" x2="{x1}" y2="{Y(v)}" stroke="#eee" stroke-width="1"/>')
        s.append(text(x0 - 8, Y(v) + 4, f"{v:.2f}", 10.5, "end", "#666"))
    for e in range(260, 301, 10):
        s.append(f'<line x1="{X(e)}" y1="{y0}" x2="{X(e)}" y2="{y1}" stroke="#f4f4f4" stroke-width="1"/>')
        s.append(text(X(e), y0 + 18, str(e), 10.5, "middle", "#666"))
    s.append(f'<line x1="{x0}" y1="{y0}" x2="{x1}" y2="{y0}" stroke="#999"/>')
    s.append(f'<line x1="{x0}" y1="{y0}" x2="{x0}" y2="{y1}" stroke="#999"/>')

    def series(idx, color):
        p = " ".join(f"{X(t[0]):.1f},{Y(t[idx]):.1f}" for t in pts)
        s.append(f'<polyline points="{p}" fill="none" stroke="{color}" stroke-width="2.2"/>')

    series(1, BLUE)  # train_loss
    series(2, RED)   # val_loss
    last = pts[-1]
    s.append(text(X(last[0]) - 6, Y(last[1]) - 8, f"train {last[1]:.3f}", 10.5, "end", BLUE))
    s.append(text(X(last[0]) - 6, Y(last[2]) + 16, f"val {last[2]:.3f}", 10.5, "end", RED))
    s.append(text(x0 + 14, y1 + 20, "\u2014 train_loss", 11.5, "start", BLUE))
    s.append(text(x0 + 14, y1 + 36, "\u2014 val_loss", 11.5, "start", RED))
    s.append(text(W // 2, H - 16, f"flat past the plateau: the run stopped at epoch {ex1} with val_loss {last[2]:.3f} (the train log keeps its last {len(pts)} epochs)", 11.5, "middle", "#555"))
    write_svg("fig8-net-loss.svg", "".join(s))


def main():
    fig1_architecture()
    fig2_pipeline()
    fig3_learning_curve()
    fig4_variants()
    fig5_pruning()
    fig6_class_space(golden_stats())
    fig8_net_loss()


if __name__ == "__main__":
    main()