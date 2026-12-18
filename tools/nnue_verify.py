"""Compare shahmat's NNUE evaluation with the reference engine on random positions.

The reference is Stockfish 12, the implementation the HalfKP file format was defined by,
loading the very same network. The reference reports pawns with two decimals from white's
point of view; shahmat reports centipawns from the side to move's point of view.
"""
import argparse
import random
import re
import subprocess

import chess

REF_PATTERN = re.compile(r"NNUE evaluation:\s+(-?\d+\.\d+)")
OUR_PATTERN = re.compile(r"info string eval (-?\d+)")


def ask(proc, fen, pattern):
    proc.stdin.write(f"position fen {fen}\neval\n")
    proc.stdin.flush()
    while True:
        line = proc.stdout.readline()
        if not line:
            raise RuntimeError("engine closed its output")
        m = pattern.search(line)
        if m:
            return m


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--reference", default="/tmp/sf12/src/stockfish")
    ap.add_argument("--engine", default="./build/shahmat")
    ap.add_argument("--net", default="nn-halfkp.nnue")
    ap.add_argument("--positions", type=int, default=30)
    ap.add_argument("--max-plies", type=int, default=40)
    ap.add_argument("--seed", type=int, default=7)
    ap.add_argument("--tolerance", type=int, default=3)
    args = ap.parse_args()

    random.seed(args.seed)
    boards = []
    while len(boards) < args.positions:
        b = chess.Board()
        for _ in range(random.randint(4, args.max_plies)):
            moves = list(b.legal_moves)
            if not moves or b.is_game_over():
                break
            b.push(random.choice(moves))
        if not b.is_game_over() and b.is_valid():
            boards.append(b)

    ref = subprocess.Popen([args.reference], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL, text=True)
    ref.stdin.write(f"uci\nsetoption name EvalFile value {args.net}\nisready\n")
    ref.stdin.flush()
    ours = subprocess.Popen([args.engine], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.DEVNULL, text=True)
    ours.stdin.write("uci\nisready\n")
    ours.stdin.flush()

    worst = 0
    bad = 0
    for b in boards:
        ref_cp = round(float(ask(ref, b.fen(), REF_PATTERN).group(1)) * 100)
        our_cp = int(ask(ours, b.fen(), OUR_PATTERN).group(1))
        our_cp_white = our_cp if b.turn == chess.WHITE else -our_cp
        diff = abs(ref_cp - our_cp_white)
        worst = max(worst, diff)
        if diff > args.tolerance:
            bad += 1
            print(f"diff {diff:4d}  ref {ref_cp:5d}  ours {our_cp_white:5d}  {b.fen()}")

    for proc in (ref, ours):
        proc.stdin.write("quit\n")
        proc.stdin.flush()
        proc.wait(timeout=10)

    print(f"\n{len(boards)} positions, worst difference {worst} cp, {bad} beyond tolerance "
          f"{args.tolerance} cp")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
