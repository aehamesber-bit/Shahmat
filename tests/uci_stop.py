#!/usr/bin/env python3
"""Check that the UCI loop services stop while a search is running."""

import os
import selectors
import subprocess
import sys
import time

STARTPOS_MOVES = {
    "a2a3", "a2a4", "b2b3", "b2b4", "c2c3", "c2c4", "d2d3", "d2d4",
    "e2e3", "e2e4", "f2f3", "f2f4", "g2g3", "g2g4", "h2h3", "h2h4",
    "b1a3", "b1c3", "g1f3", "g1h3",
}


def read_line(proc, selector, timeout):
    deadline = time.monotonic() + timeout
    data = bytearray()
    while time.monotonic() < deadline:
        ready = selector.select(max(0.0, deadline - time.monotonic()))
        if not ready:
            return None
        chunk = os.read(proc.stdout.fileno(), 1)
        if not chunk:
            return None
        data.extend(chunk)
        if b"\n" in data:
            return bytes(data).split(b"\n", 1)[0].decode("utf-8", errors="replace")
    return None


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: uci_stop.py PATH_TO_ENGINE")
    proc = subprocess.Popen(
        [sys.argv[1]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        bufsize=0,
    )
    selector = selectors.DefaultSelector()
    selector.register(proc.stdout, selectors.EVENT_READ)
    try:
        proc.stdin.write(b"uci\n")
        while True:
            line = read_line(proc, selector, 5.0)
            if line is None:
                raise AssertionError("UCI handshake timed out")
            if line == "uciok":
                break

        proc.stdin.write(b"position startpos\n")
        while True:
            line = read_line(proc, selector, 10.0)
            if line is None:
                raise AssertionError("position setup timed out")
            if line.startswith("info string NNUE") or line.startswith("info string warning: NNUE"):
                break

        proc.stdin.write(b"go movetime 10000\nisready\n")
        while True:
            line = read_line(proc, selector, 5.0)
            if line is None:
                raise AssertionError("search start did not return to the UCI loop")
            if line == "readyok":
                break
        time.sleep(0.1)
        started = time.monotonic()
        proc.stdin.write(b"stop\n")
        bestmove = None
        while time.monotonic() - started < 2.0:
            line = read_line(proc, selector, 0.25)
            if line and line.startswith("bestmove "):
                bestmove = line
                break
        elapsed = time.monotonic() - started
        if bestmove is None:
            raise AssertionError("bestmove not returned promptly after stop")
        move = bestmove.split()[1]
        if move not in STARTPOS_MOVES:
            raise AssertionError(f"stop returned an illegal start-position move: {move}")
        print(f"UCI stop passed: {bestmove}, response {elapsed * 1000:.0f} ms after stop")
    finally:
        selector.close()
        if proc.poll() is None:
            proc.stdin.write(b"quit\n")
            try:
                proc.wait(timeout=2.0)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


if __name__ == "__main__":
    main()
