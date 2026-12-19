#!/usr/bin/env python3
"""Exercise a complete UCI handshake and wait for a finished fixed-depth search."""

import os
import re
import selectors
import subprocess
import sys
import time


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


def wait_for(proc, selector, prefix, timeout, lines):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        line = read_line(proc, selector, deadline - time.monotonic())
        if line is None:
            break
        lines.append(line)
        if line.startswith(prefix):
            return line
    raise AssertionError(f"timed out waiting for {prefix!r}; output: {lines[-20:]}")


def main():
    if len(sys.argv) < 2:
        raise SystemExit("usage: uci_protocol.py ENGINE [ENGINE_ARGS ...]")

    proc = subprocess.Popen(
        sys.argv[1:], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        bufsize=0,
    )
    selector = selectors.DefaultSelector()
    selector.register(proc.stdout, selectors.EVENT_READ)
    lines = []
    try:
        proc.stdin.write(b"uci\nisready\n")
        wait_for(proc, selector, "uciok", 5.0, lines)
        wait_for(proc, selector, "readyok", 5.0, lines)

        proc.stdin.write(b"position startpos moves e2e4 e7e5\ngo depth 8\n")
        bestmove = wait_for(proc, selector, "bestmove ", 30.0, lines)
        info = [line for line in lines if line.startswith("info depth ")]
        if not info:
            raise AssertionError(f"engine returned no completed-search info: {lines[-20:]}")
        match = re.match(r"info depth (\d+)\b", info[-1])
        if not match or int(match.group(1)) < 8:
            raise AssertionError(f"fixed-depth search did not reach depth 8: {info[-1]}")
        if not re.fullmatch(r"bestmove [a-h][1-8][a-h][1-8][qrbn]?", bestmove):
            raise AssertionError(f"unexpected bestmove for a legal non-terminal position: {bestmove}")

        print(f"UCI protocol passed: {info[-1]}, {bestmove}")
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
