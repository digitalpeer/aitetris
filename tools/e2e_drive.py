#!/usr/bin/env python3
"""Drive aitetris train/autoplay modes through a PTY for e2e checks.

Usage: e2e_drive.py <mode-args...>   e.g.
  e2e_drive.py train --session e2e-rec
  e2e_drive.py autoplay --session e2e-rec -v
Sends a scripted key sequence, then quits (q + y for train; q for autoplay).
"""
import os
import pty
import select
import sys
import time

def main():
    args = sys.argv[1:]
    mode = args[0] if args else "train"
    pid, fd = pty.fork()
    if pid == 0:
        os.execvp("./build/aitetris", ["aitetris"] + args)
    # 24x80 terminal
    import fcntl, termios, struct
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))

    out = bytearray()
    def drain(timeout=0.05):
        end = time.time() + timeout
        while time.time() < end:
            r, _, _ = select.select([fd], [], [], 0.02)
            if r:
                try:
                    data = os.read(fd, 65536)
                except OSError:
                    return
                if not data:
                    return
                out.extend(data)

    def send(keys, delay=0.04):
        for k in keys:
            os.write(fd, k)
            time.sleep(delay)
            drain(0.02)

    if mode == "train":
        # Lock ~8 pieces: rotate, shuffle, soft-drop.
        for i in range(8):
            send([b"a"], 0.05)
            send([b"l"] * (i % 5), 0.03)
            send([b"j"] * 22, 0.02)  # soft-drop to floor (locks on landing)
            time.sleep(0.15)
            drain(0.1)
        send([b"q", b"y"], 0.2)
    else:
        # autoplay: let it run ~6 s, then Enter (covers -v's getchar
        # gate) and quit with q.
        time.sleep(6)
        drain(0.5)
        os.write(fd, b"\n")
        time.sleep(0.3)
        os.write(fd, b"q")
        time.sleep(0.5)

    drain(1.0)
    try:
        os.close(fd)
    except OSError:
        pass
    _, status = os.waitpid(pid, 0)
    text = bytes(out).decode("utf-8", "replace")
    # Strip ANSI for a readable tail
    import re
    clean = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", text)
    clean = re.sub(r"\x1b[()][0B]", "", clean)
    sys.stderr.write(clean[-2000:])
    sys.exit(os.waitstatus_to_exitcode(status) if hasattr(os, "waitstatus_to_exitcode") else (status >> 8))

if __name__ == "__main__":
    main()