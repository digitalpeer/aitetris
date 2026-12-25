#!/usr/bin/env python3
"""Debug repro for e2e check 5b (q pause toggle) and check 7 (restart)."""
import sys
import time

sys.path.insert(0, "tests")
import importlib.util

spec = importlib.util.spec_from_file_location("e2e", "tests/e2e_pty.py")
e2e = importlib.util.module_from_spec(spec)
spec.loader.exec_module(e2e)

binary = "build/aitetris"

print("=== 5b: q,q,Esc,y ===")
code, scr = e2e.run_session(binary, ["play", "0"],
                            [(0.5, b""), (0.2, b"q"), (0.3, b""),
                             (0.2, b"q"), (0.4, b""), (0.2, b"\x1b"),
                             (0.3, b""), (0.2, b"y")])
print(f"exit={code} PAUSED={scr.has('PAUSED')} QUIT={scr.has('QUIT?')}")
for i, line in enumerate(scr.text()):
    if line.strip():
        print(f"{i:3d}|{line}")

print("=== control: p,p,Esc,y ===")
code, scr = e2e.run_session(binary, ["play", "0"],
                            [(0.5, b""), (0.2, b"p"), (0.3, b""),
                             (0.2, b"p"), (0.2, b"\x1b"), (0.3, b""), (0.2, b"y")])
print(f"exit={code} PAUSED={scr.has('PAUSED')} QUIT={scr.has('QUIT?')}")

print("=== 5b variant: q alone then Esc,y ===")
code, scr = e2e.run_session(binary, ["play", "0"],
                            [(0.5, b""), (0.2, b"q"), (0.3, b""),
                             (0.2, b"\x1b"), (0.3, b""), (0.2, b"y")])
print(f"exit={code} PAUSED={scr.has('PAUSED')} QUIT={scr.has('QUIT?')}")