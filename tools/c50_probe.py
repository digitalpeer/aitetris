#!/usr/bin/env python3
"""Probe the C5.0 demo binaries' interactive protocols.

Drives `predict -f STEM` over a pty: it prompts for attribute values on
demand (tree-order), prints results, then asks Retry/new/quit.
Usage: c50_probe.py <bindir> <stem> <names-attr-order-csv> ...
For now: hardcoded experiments.
"""
import os, pty, select, subprocess, sys, time

BIN = sys.argv[1] if len(sys.argv) > 1 else "/tmp/c50extract/C50Release1/bin"

def drive_predict(stem, cases, attrs, timeout=10.0):
    """cases: list of dict attr->value. attrs: ordered list of attribute names.
    Returns list of class strings (or None per case)."""
    mfd, sfd = pty.openpty()
    p = subprocess.Popen([os.path.join(BIN, "predict"), "-f", stem],
                         stdin=sfd, stdout=sfd, stderr=sfd, close_fds=True)
    os.close(sfd)
    os.set_blocking(mfd, False)
    buf = ""
    results = []
    case_idx = 0
    deadline = time.time() + timeout
    answered = set()
    while time.time() < deadline and case_idx < len(cases):
        try:
            chunk = os.read(mfd, 65536)
            if chunk:
                buf += chunk.decode(errors="replace")
        except BlockingIOError:
            time.sleep(0.005)
        except OSError:
            break
        # respond to attribute prompts: buffer ends with "attr: " (no newline)
        consumed = False
        for a in attrs:
            if buf.endswith(a + ": "):
                v = cases[case_idx].get(a, "?")
                os.write(mfd, (str(v) + "\n").encode())
                answered.add(a)
                buf = ""
                consumed = True
                break
        if consumed:
            continue
        if "Retry, new case or quit" in buf:
            # capture result line just before the retry prompt
            i = buf.rfind("->")
            if i >= 0:
                seg = buf[i + 2:].split("[")[0].strip()
                if seg:
                    results.append(seg)
            case_idx += 1
            if case_idx >= len(cases):
                os.write(mfd, b"q\n")
            else:
                os.write(mfd, b"n\n")
            buf = ""
            continue
        if "Please enter 'r', 'n' or 'q'" in buf:
            # our input was rejected; resend
            pass
        time.sleep(0.002)
    try:
        p.wait(timeout=2)
    except subprocess.TimeoutExpired:
        p.kill()
    return results

if __name__ == "__main__":
    pass