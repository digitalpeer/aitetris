#!/usr/bin/env python3
"""ga_weights.py — genetic-algorithm pilot for the teacher eval weights
(feedback §3: "tune the weights with GA against bench_autoplay").

Objective: bench_autoplay mean pieces/game (tree actor, 60 games,
fixed seed). Per evaluation:
  1. AITETRIS_EVAL_W=<w0..w4> gen_search gasess 50000 <seed> ...
     (1-piece lookahead labels; the teacher value uses the weights)
  2. bench_autoplay --session gasess --games 60 --seed <seed>
     (trains a fresh tree on those labels, plays, prints the mean)

Search: (1+λ) hill climbing with log-normal multiplicative mutation of
all five weights (linesGained, holes, bump, sumHeights, maxHeight),
starting from the shipped defaults. Best-so-far is the parent.

usage: ga_weights.py [--pop N] [--gens G] [--rows R] [--out FILE]
"""
import argparse
import math
import os
import random
import re
import subprocess
import sys
import time

DEFAULT_W = [12.0, 2.4, 0.5, 0.07, 0.8]
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
SESSION = "gasess"
CSV = os.path.join(ROOT, "sessions", SESSION, "training.csv")


def fmt_w(w):
    return " ".join(f"{x:.6g}" for x in w)


def run(cmd, env=None, log=None):
    e = dict(os.environ)
    if env:
        e.update(env)
    t0 = time.time()
    p = subprocess.run(cmd, cwd=ROOT, env=e, capture_output=True, text=True)
    dt = time.time() - t0
    if log:
        with open(log, "a") as f:
            f.write(p.stdout)
            if p.stderr:
                f.write(p.stderr)
    return p.returncode, dt


def pieces_game(log_path):
    """Parse 'mean pieces/game:  N' from a bench log."""
    try:
        with open(log_path) as f:
            text = f.read()
    except OSError:
        return None
    m = re.search(r"mean pieces/game:\s+([0-9.]+)", text)
    return float(m.group(1)) if m else None


def evaluate(w, rows, seed, tag, ga_log):
    env = {"AITETRIS_EVAL_W": fmt_w(w)}
    os.makedirs(os.path.dirname(CSV), exist_ok=True)
    if os.path.exists(CSV):
        os.remove(CSV)  # gen_search appends; keep one eval per CSV
    rc, dt = run([os.path.join(BUILD, "gen_search"), SESSION, str(rows),
                  str(seed), "1000000"], env=env)
    if rc != 0:
        print(f"[{tag}] gen_search FAILED rc={rc}", flush=True)
        return None
    bench_log = os.path.join(ROOT, "build", f"ga_bench_{tag}.log")
    if os.path.exists(bench_log):
        os.remove(bench_log)
    rc, dt2 = run([os.path.join(BUILD, "bench_autoplay"), "--session",
                   SESSION, "--games", "60", "--seed", str(seed)], env=env,
                  log=bench_log)
    fit = pieces_game(bench_log)
    msg = (f"[{tag}] w=({fmt_w(w)}) fit={fit} "
           f"gen={dt:.0f}s bench={dt2:.0f}s")
    print(msg, flush=True)
    with open(ga_log, "a") as f:
        f.write(msg + "\n")
    return fit


def mutate(w, rng, sigma=0.4):
    out = []
    for x in w:
        v = x * math.exp(rng.gauss(0.0, sigma))
        out.append(max(1e-4, min(v, 1e4)))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pop", type=int, default=6)
    ap.add_argument("--gens", type=int, default=2)
    ap.add_argument("--rows", type=int, default=50000)
    ap.add_argument("--seed", type=int, default=20261225)
    ap.add_argument("--out", default=os.path.join(ROOT, "sessions",
                                                  "ga_results.txt"))
    args = ap.parse_args()

    rng = random.Random(12345)
    ga_log = args.out
    with open(ga_log, "a") as f:
        f.write(f"# ga_weights pilot pop={args.pop} gens={args.gens} "
                f"rows={args.rows} seed={args.seed}\n")

    best_w = list(DEFAULT_W)
    best_fit = evaluate(best_w, args.rows, args.seed, "g0_base", ga_log)
    print(f"baseline fit={best_fit}", flush=True)

    for g in range(1, args.gens + 1):
        for i in range(args.pop):
            w = mutate(best_w, rng)
            fit = evaluate(w, args.rows, args.seed, f"g{g}_p{i}", ga_log)
            if fit is not None and (best_fit is None or fit > best_fit):
                best_fit = fit
                best_w = w
                print(f"  new best: fit={best_fit} w=({fmt_w(w)})",
                      flush=True)

    print(f"FINAL best fit={best_fit} w=({fmt_w(best_w)})", flush=True)
    with open(ga_log, "a") as f:
        f.write(f"FINAL best fit={best_fit} w=({fmt_w(best_w)})\n")


if __name__ == "__main__":
    sys.exit(main())