#!/usr/bin/env python3
"""E2E harness: drive the ncurses aitetris binary under a pty.

Includes a minimal terminal emulator (cursor positioning + erase only,
which is all ncurses emits for this UI) so tests assert on what the
player would actually see on screen, not on raw escape bytes.

Usage: python3 tests/e2e_pty.py <path-to-aitetris-binary>
Exit code 0 = all E2E checks passed.
"""
import fcntl
import os
import pty
import re
import select
import struct
import sys
import termios
import time

ROWS, COLS = 30, 100


class Screen:
    """Minimal VT100-ish screen: tracks a char grid via cursor moves."""

    def __init__(self):
        self.grid = [[" "] * COLS for _ in range(ROWS)]
        self.cr, self.cc = 0, 0

    def _put(self, ch):
        if 0 <= self.cr < ROWS and 0 <= self.cc < COLS:
            self.grid[self.cr][self.cc] = ch
        self.cc += 1
        if self.cc >= COLS:
            self.cc = 0
            self.cr = min(self.cr + 1, ROWS - 1)

    def feed(self, data):
        i, n = 0, len(data)
        while i < n:
            b = data[i]
            if b == 0x1B:  # ESC sequence
                if i + 2 < n and data[i + 1 : i + 2] in (b"(", b")", b"*", b"+", b"%", b".", b"/"):
                    i += 3  # charset designator, e.g. ESC ( 0 / ESC ( B
                    continue
                m = re.match(rb"\[([0-9;?]*)([A-Za-z])", data[i + 1 : i + 16])
                if m:
                    params, final = m.group(1).decode(), m.group(2).decode()
                    if final in ("H", "f"):
                        parts = [p for p in params.split(";") if p != ""]
                        r = int(parts[0]) - 1 if len(parts) > 0 else 0
                        c = int(parts[1]) - 1 if len(parts) > 1 else 0
                        self.cr, self.cc = max(r, 0), max(c, 0)
                    elif final == "J":
                        self.grid = [[" "] * COLS for _ in range(ROWS)]
                        self.cr, self.cc = 0, 0
                    elif final == "K":
                        for c in range(self.cc, COLS):
                            self.grid[self.cr][c] = " "
                    i += m.end() + 1
                    continue
                i += 2  # unknown 2-byte escape: skip
                continue
            if b == 0x0D:
                self.cc = 0
            elif b == 0x0A:
                self.cr = min(self.cr + 1, ROWS - 1)
            elif b >= 0x20:
                self._put(chr(b))
            i += 1

    def text(self):
        return ["".join(row).strip() for row in self.grid]

    def has(self, needle):
        return any(needle in line for line in self.text())

    def value_after(self, label):
        """Numeric value cell drawn directly below a box label.

        Box borders are ACS chars (letters like l/q/k/x/m/j in the VT100
        charset); the value cell holds digits, so extract the first digit
        run from the line below the label.
        """
        lines = self.text()
        for idx, line in enumerate(lines):
            if label in line and idx + 1 < len(lines):
                m = re.search(r"[0-9]+", lines[idx + 1])
                return m.group(0) if m else None
        return None


def drain(fd, screen, timeout=0.05):
    """Read whatever the child emitted; return False if child exited."""
    r, _, _ = select.select([fd], [], [], timeout)
    if not r:
        return True
    try:
        chunk = os.read(fd, 65536)
    except OSError:
        return False
    if not chunk:
        return False
    screen.feed(chunk)
    return True


def set_winsize(fd):
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))


def run_session(binary, args, key_script):
    """Run binary under a pty. key_script: list of (delay_s, bytes).

    Returns (exit_code, Screen). Exit code -1 if killed by signal.
    """
    pid, fd = pty.fork()
    if pid == 0:
        os.execvp(binary, [binary] + args)
        os._exit(127)
    set_winsize(fd)
    screen = Screen()
    alive = True
    deadline = time.time() + 120
    for delay, keys in key_script:
        time.sleep(delay)
        if keys and alive:
            try:
                os.write(fd, keys)
            except OSError:
                alive = False
        while alive and time.time() < deadline:
            alive = drain(fd, screen)
            if not alive:
                break
            r, _, _ = select.select([fd], [], [], 0.05)
            if not r:
                break
    # Final drain.
    while alive and time.time() < deadline:
        alive = drain(fd, screen, timeout=0.1)
    if alive:
        os.kill(pid, 9)
    os.close(fd)
    _, status = os.waitpid(pid, 0)
    code = os.WEXITSTATUS(status) if os.WIFEXITED(status) else -1
    return code, screen


def top_out(binary, start_level="9", budget=60.0):
    """Spawn the game, soft-drop-spam until GAME OVER appears.

    Returns (screen, reached_game_over). Child left running on game over.
    """
    pid, fd = pty.fork()
    if pid == 0:
        os.execvp(binary, [binary, "play", start_level])
        os._exit(127)
    set_winsize(fd)
    screen = Screen()
    t0 = time.time()
    game_over = False
    while time.time() - t0 < budget and not game_over:
        try:
            os.write(fd, b"j")
        except OSError:
            break
        time.sleep(0.005)
        # Inner drain loop must stay budget-bounded: under continuous
        # key spam the game emits a frame per keypress, so select() is
        # always readable and an unbounded loop here stalls forever.
        while time.time() - t0 < budget:
            if not drain(fd, screen, timeout=0.01):
                break
            if screen.has("GAME OVER"):
                game_over = True
                break
            r, _, _ = select.select([fd], [], [], 0.01)
            if not r:
                break
        if not game_over:
            game_over = screen.has("GAME OVER")
    return pid, fd, screen, game_over



# Characters the VT100 border charset leaks into the interior sampling
# window in a C locale (q/j/x/l/m/k are ACS box letters). Block glyphs
# (any encoding) never consist solely of these.
_LEAK = set("qjxlmk")

# Play-layout geometry mirrored from src/ui.cpp: bordered board
# (2*kBoardWidth+2 cols) + 2-col gutter + 10-col panel, centred in the
# terminal. The board interior is rows oy+1..oy+18, cols ox+1..ox+20.
TOTAL_W, TOTAL_H = 34, 20


def playfield_origin():
    """Top-left corner of the centred play layout (mirrors playOrigin)."""
    return (ROWS - TOTAL_H) // 2, (COLS - TOTAL_W) // 2


def occupied_playfield_rows(screen):
    """Row indices (playfield interior 18 rows) holding piece cells."""
    oy, ox = playfield_origin()
    rows = set()
    for y in range(oy + 1, oy + 19):
        for x in range(ox + 1, ox + 21):  # double-width cells: cols 2x+1, 2x+2
            c = screen.grid[y][x]
            if c != " " and c not in _LEAK:
                rows.add(y)
                break
    return rows


def fall_check(binary):
    """No-input session: pieces must fall and stack at the bottom.

    User-reported bug was 'pieces not falling, just seeing pieces at the
    bottom'. At start level 9 gravity is 11 frames/row (~0.18 s/row), so
    the bottom playfield row (grid row 18, interior cols 1..20) is empty
    early and occupied after a few seconds of no input. Glyph-agnostic:
    only space vs non-space in the interior.
    """
    pid, fd = pty.fork()
    if pid == 0:
        os.execvp(binary, [binary, "play", "9"])
        os._exit(127)
    set_winsize(fd)
    screen = Screen()
    early = late = None
    t0 = time.time()
    while time.time() - t0 < 8.0:
        drain(fd, screen, timeout=0.05)
        el = time.time() - t0
        if early is None and el >= 1.0:
            early = occupied_playfield_rows(screen)
        if el >= 6.0:
            late = occupied_playfield_rows(screen)
            break
    os.kill(pid, 9)
    os.waitpid(pid, 0)
    os.close(fd)
    oy, ox = playfield_origin()
    check("bottom row empty early (no input)", (oy + 18) not in (early or set()),
          f"early rows={sorted(early) if early else None}")
    # The active piece must be VISIBLE falling from the top early on.
    # A build that never renders the active piece (the original bug)
    # fails here even though locked cells still appear at the bottom.
    check("active piece visible near top early", bool(early & set(range(oy + 1, oy + 7))),
          f"early rows={sorted(early) if early else None}")
    check("pieces fall and stack at the bottom", bool(late) and (oy + 18) in late,
          f"late rows={sorted(late) if late else None}")


FAILURES = []


def check(name, cond, detail=""):
    status = "PASS" if cond else "FAIL"
    print(f"[{status}] {name}" + (f" -- {detail}" if detail and not cond else ""))
    if not cond:
        FAILURES.append(name)


def main():
    os.environ["TERM"] = os.environ.get("TERM") or "xterm-256color"
    # C locale: ncurses emits single-byte ACS box characters, which is
    # what the byte-per-cell emulator expects. In a UTF-8 locale ncurses
    # emits multi-byte box drawing and the emulator grid corrupts.
    os.environ["LC_ALL"] = "C"
    binary = sys.argv[1] if len(sys.argv) > 1 else "./build-gcc/aitetris"
    print(f"E2E harness for: {binary}")

    # 1. Start level via CLI is displayed and Esc/y quits cleanly.
    code, scr = run_session(binary, ["play", "9"],
                            [(0.5, b""), (0.2, b"\x1b"), (0.3, b""), (0.2, b"y")])
    check("play 9 exits 0 on Esc,y", code == 0, f"exit={code}")
    check("play 9 shows LEVEL 9", scr.value_after("LEVEL") == "9",
          f"LEVEL value={scr.value_after('LEVEL')!r}")

    # 2. Start level above 9 is clamped to 9 (GB A-TYPE range).
    code, scr = run_session(binary, ["play", "15"],
                            [(0.5, b""), (0.2, b"\x1b"), (0.3, b""), (0.2, b"y")])
    check("play 15 clamps LEVEL to 9", code == 0 and scr.value_after("LEVEL") == "9",
          f"exit={code} LEVEL={scr.value_after('LEVEL')!r}")

    # 3. Invalid start level: error message, nonzero exit.
    code, scr = run_session(binary, ["play", "abc"], [(0.5, b"")])
    check("play abc exits nonzero", code == 1, f"exit={code}")
    check("play abc prints error", scr.has("error"), "no 'error' on screen")

    # 4. Quit confirm: Esc prompts, n cancels, Esc prompts again, y quits.
    code, scr = run_session(
        binary, ["play", "0"],
        [(0.5, b""), (0.2, b"\x1b"), (0.3, b""), (0.2, b"n"), (0.3, b""),
         (0.2, b"\x1b"), (0.3, b""), (0.2, b"y")])
    check("quit-confirm Esc->n->Esc->y exits 0", code == 0, f"exit={code}")

    # 5. p pauses and unpauses; Esc then y quits.
    code, scr = run_session(binary, ["play", "0"],
                            [(0.5, b""), (0.2, b"p"), (0.3, b""),
                             (0.2, b"p"), (0.2, b"\x1b"), (0.3, b""), (0.2, b"y")])
    check("p pause toggle + Esc,y exits 0", code == 0, f"exit={code}")

    # 5b. q is the pause toggle (like p): it must NOT open the quit
    # prompt, and a second q resumes play. End with Esc,y so the
    # session exits instead of stalling to the 120 s deadline.
    code, scr = run_session(binary, ["play", "0"],
                            [(0.5, b""), (0.2, b"q"), (0.3, b""),
                             (0.2, b"q"), (0.4, b""), (0.2, b"\x1b"),
                             (0.3, b""), (0.2, b"y")])
    check("q toggles pause (no quit prompt)",
          code == 0 and not scr.has("PAUSED") and not scr.has("QUIT?"),
          f"exit={code} PAUSED={scr.has('PAUSED')} QUIT?={scr.has('QUIT?')}")

    # 6. Game over: soft-drop spam tops out the board; q at game over quits.
    pid, fd, screen, game_over = top_out(binary)
    check("game over reached by soft-drop spam", game_over)
    if game_over:
        time.sleep(0.3)
        try:
            os.write(fd, b"q")
        except OSError:
            pass
        alive = True
        t0 = time.time()
        while alive and time.time() - t0 < 5:
            alive = drain(fd, screen, timeout=0.1)
        os.close(fd)
        _, status = os.waitpid(pid, 0)
        code = os.WEXITSTATUS(status) if os.WIFEXITED(status) else -1
        check("q at game-over exits 0", code == 0, f"exit={code}")
    else:
        os.kill(pid, 9)
        os.waitpid(pid, 0)
        os.close(fd)
        check("q at game-over exits 0", False, "game over never reached")

    # 7. Game-over restart keeps the chosen start level.
    pid, fd, screen, game_over = top_out(binary)
    if game_over:
        time.sleep(0.3)
        os.write(fd, b" ")  # any key restarts
        # Under load the game can pause mid-frame; drain for a fixed
        # window so the sampled screen is a complete frame.
        t_end = time.time() + 3.0
        while time.time() < t_end:
            if not drain(fd, screen, timeout=0.05):
                break
        restarted_ok = (not screen.has("GAME OVER")) and screen.value_after("LEVEL") == "9"
        check("restart keeps start level 9", restarted_ok,
              f"LEVEL={screen.value_after('LEVEL')!r} gameover={screen.has('GAME OVER')}")
        os.write(fd, b"q")  # q pauses now — must NOT quit from play
        time.sleep(0.2)
        os.write(fd, b"\x1b")  # Esc opens the quit prompt
        time.sleep(0.2)
        os.write(fd, b"y")
        time.sleep(0.3)
        alive = True
        t0 = time.time()
        while alive and time.time() - t0 < 5:
            alive = drain(fd, screen, timeout=0.1)
        os.close(fd)
        _, status = os.waitpid(pid, 0)
        code = os.WEXITSTATUS(status) if os.WIFEXITED(status) else -1
        check("restart then Esc,y exits 0", code == 0, f"exit={code}")
    else:
        os.kill(pid, 9)
        os.waitpid(pid, 0)
        os.close(fd)
        check("restart keeps start level 9", False, "game over never reached")
        check("restart then Esc,y exits 0", False, "game over never reached")

    # 8. The active piece visibly falls over time (no input).
    fall_check(binary)

    print()
    if FAILURES:
        print(f"E2E: {len(FAILURES)} FAILURE(S): {FAILURES}")
        return 1
    print("E2E: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
