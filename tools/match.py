#!/usr/bin/env python3
"""Play shahmat against Stockfish and estimate the Elo difference.

  tools/match.py --games 200 --elo 2000 --movetime 100
  tools/match.py --games 200 --elo 2200 --clock 10 --inc 0.1 --pgn /tmp/m.pgn

Score is reported from shahmat's point of view; the Elo gap uses the usual
logistic conversion and a 95% interval from the binomial standard error.
"""

from __future__ import annotations

import argparse
import json
import math
import random
import sys
import time
from pathlib import Path

import chess
import chess.engine
import chess.pgn

OPENINGS = [
    ["e2e4", "e7e5", "g1f3", "b8c6", "f1b5"],
    ["e2e4", "c7c5", "g1f3", "d7d6", "d2d4"],
    ["e2e4", "e7e6", "d2d4", "d7d5", "b1c3"],
    ["e2e4", "c7c6", "d2d4", "d7d5", "b1c3"],
    ["d2d4", "d7d5", "c2c4", "e7e6", "b1c3"],
    ["d2d4", "g8f6", "c2c4", "g7g6", "b1c3"],
    ["d2d4", "d7d5", "g1f3", "g8f6", "c1f4"],
    ["c2c4", "e7e5", "b1c3", "g8f6", "g2g3"],
    ["g1f3", "d7d5", "g2g3", "g8f6", "f1g2"],
    ["e2e4", "e7e5", "f2f4", "e5f4", "g1f3"],
    ["d2d4", "f7f5", "g2g3", "g8f6", "f1g2"],
    ["e2e4", "d7d5", "e4d5", "d8d5", "b1c3"],
    ["e2e4", "e7e5", "g1f3", "g8f6", "f3e5"],
    ["d2d4", "g8f6", "c2c4", "e7e6", "g1f3"],
    ["c2c4", "c7c5", "g1f3", "b8c6", "d2d4"],
    ["c2c4", "e7e5", "b1c3", "b8c6", "g2g3"],
    ["b2b3", "e7e5", "c1b2", "b8c6", "e2e3"],
    ["f2f4", "d7d5", "g1f3", "g8f6", "e2e3"],
    ["g2g3", "d7d5", "f1g2", "g8f6", "c2c4"],
    ["e2e4", "c7c5", "b1c3", "d7d6", "f2f4"],
    ["d2d4", "d7d5", "c1f4", "g8f6", "e2e3"],
    ["e2e4", "c7c6", "d2d4", "d7d5", "e4e5"],
    ["e2e4", "e7e6", "d2d4", "d7d5", "e4e5"],
    ["d2d4", "g8f6", "c2c4", "e7e6", "g1f3"],
]


def paired_opening_indices(games: int) -> list[int]:
    """Return a seeded shuffled schedule, with each opening shared by an opposite-colour pair."""
    pair_count = (games + 1) // 2
    order = []
    while len(order) < pair_count:
        batch = list(range(len(OPENINGS)))
        random.shuffle(batch)
        order.extend(batch)
    return order[:pair_count]


def elo_diff(score: float) -> float:
    score = min(max(score, 1e-4), 1 - 1e-4)
    return -400.0 * math.log10(1.0 / score - 1.0)


def play_game(white, black, opening, limits, max_plies, engine_names, clocks=None, inc=0.0):
    board = chess.Board()
    for uci in opening:
        move = chess.Move.from_uci(uci)
        if move not in board.legal_moves:
            break
        board.push(move)

    while not board.is_game_over(claim_draw=True) and board.ply() < max_plies:
        engine = white if board.turn == chess.WHITE else black
        name = engine_names["white" if board.turn == chess.WHITE else "black"]
        if clocks is not None:
            if clocks[board.turn] <= 0:
                return (0.0 if board.turn == chess.WHITE else 1.0), board, f"{name} flagged"
            limit = chess.engine.Limit(white_clock=clocks[chess.WHITE], black_clock=clocks[chess.BLACK],
                                       white_inc=inc, black_inc=inc)
        else:
            limit = limits[board.turn]
        started = time.time()
        try:
            result = engine.play(board, limit)
        except Exception as exc:  # crash, protocol error or timeout
            print(f"    {name} failed: {type(exc).__name__}: {exc}", file=sys.stderr)
            return (0.0 if board.turn == chess.WHITE else 1.0), board, f"{name} error"
        if clocks is not None:
            clocks[board.turn] -= (time.time() - started) - inc
        if result.move is None or result.move not in board.legal_moves:
            print(f"    {name} played an illegal move: {result.move}", file=sys.stderr)
            return (0.0 if board.turn == chess.WHITE else 1.0), board, f"{name} illegal"
        board.push(result.move)

    outcome = board.outcome(claim_draw=True)
    if outcome is None:
        return 0.5, board, "adjudicated draw (ply cap)"
    if outcome.winner is None:
        return 0.5, board, outcome.termination.name
    return (1.0 if outcome.winner == chess.WHITE else 0.0), board, outcome.termination.name


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--engine", default="./build/shahmat")
    ap.add_argument("--opponent", default="/usr/games/stockfish")
    ap.add_argument("--games", type=int, default=200)
    ap.add_argument("--elo", type=int, default=2000, help="Stockfish UCI_Elo")
    ap.add_argument("--movetime", type=int, default=100, help="ms per move for both engines")
    ap.add_argument("--depth", type=int, default=0, help="use fixed depth for shahmat instead")
    ap.add_argument("--max-plies", type=int, default=300)
    ap.add_argument("--clock", type=float, default=0.0, help="play on a clock of this many seconds")
    ap.add_argument("--inc", type=float, default=0.0, help="increment in seconds for --clock")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--pgn", default="")
    ap.add_argument("--json", default="")
    ap.add_argument("--our-option", action="append", default=[], metavar="NAME=VALUE",
                    help="UCI option for shahmat, e.g. UseNNUE=false")
    ap.add_argument("--opponent-option", action="append", default=[], metavar="NAME=VALUE",
                    help="UCI option for the opponent (ignored for Stockfish strength limits)")
    args = ap.parse_args()
    if args.games < 1:
        ap.error("--games must be at least 1")

    random.seed(args.seed)
    opening_indices = paired_opening_indices(args.games)
    limit_white = chess.engine.Limit(time=args.movetime / 1000)
    our_limit = chess.engine.Limit(depth=args.depth) if args.depth else limit_white

    ours = chess.engine.SimpleEngine.popen_uci(args.engine)
    theirs = chess.engine.SimpleEngine.popen_uci(args.opponent)
    if args.elo > 0:
        theirs.configure({"UCI_LimitStrength": True, "UCI_Elo": args.elo})
    else:
        # elo 0 means the opponent is another build/configuration of our own engine
        theirs_options = {"Hash": 128}
        for item in args.opponent_option:
            key, _, val = item.partition("=")
            theirs_options[key] = val if val not in ("true", "false") else (val == "true")
        theirs.configure(theirs_options)
    options = {"Hash": 128}
    for item in args.our_option:
        key, _, val = item.partition("=")
        options[key] = val if val not in ("true", "false") else (val == "true")
    ours.configure(options)

    games_pgn = []
    score = 0.0
    wins = draws = losses = 0
    started = time.time()

    try:
        for i in range(args.games):
            opening = OPENINGS[opening_indices[i // 2]]
            ours_is_white = i % 2 == 0
            white, black = (ours, theirs) if ours_is_white else (theirs, ours)
            other = f"sf{args.elo}" if args.elo > 0 else "opponent"
            names = {"white": "shahmat" if ours_is_white else other,
                     "black": other if ours_is_white else "shahmat"}
            limits = {
                chess.WHITE: our_limit if ours_is_white else limit_white,
                chess.BLACK: limit_white if ours_is_white else our_limit,
            }
            clocks = {chess.WHITE: args.clock, chess.BLACK: args.clock} if args.clock else None
            result, board, reason = play_game(white, black, opening, limits, args.max_plies, names,
                                              clocks, args.inc)
            our_score = result if ours_is_white else 1.0 - result
            score += our_score
            if our_score == 1.0:
                wins += 1
            elif our_score == 0.5:
                draws += 1
            else:
                losses += 1

            n = i + 1
            running = score / n
            print(f"[{n:4d}/{args.games}] {'W' if our_score == 1 else ('D' if our_score == .5 else 'L')} "
                  f"as {'white' if ours_is_white else 'black'} in {board.ply()} plies ({reason}) "
                  f"| total W{ wins } D{ draws } L{ losses } | score {running:.3f} | "
                  f"elo {elo_diff(running):+.0f}", flush=True)

            if args.pgn:
                game = chess.pgn.Game.from_board(board)
                game.headers["White"] = names["white"]
                game.headers["Black"] = names["black"]
                game.headers["Event"] = f"shahmat vs stockfish {args.elo}"
                games_pgn.append(game)
    finally:
        ours.quit()
        theirs.quit()

    n = args.games
    p = score / n
    se = math.sqrt(max(p * (1 - p), 1e-9) / n)
    lo = elo_diff(max(p - 1.96 * se, 1e-3))
    hi = elo_diff(min(p + 1.96 * se, 1 - 1e-3))
    summary = {
        "games": n, "wins": wins, "draws": draws, "losses": losses,
        "opening_count": len(OPENINGS), "paired_colours": True, "seed": args.seed,
        "score": round(p, 4), "elo_diff": round(elo_diff(p), 1),
        "elo_ci95": [round(lo, 1), round(hi, 1)],
        "opponent_elo": args.elo, "movetime_ms": args.movetime, "depth": args.depth,
        "seconds": round(time.time() - started, 1),
    }
    print("\n" + json.dumps(summary, indent=2))
    if args.pgn:
        Path(args.pgn).write_text("\n\n".join(str(g) for g in games_pgn) + "\n")
    if args.json:
        Path(args.json).write_text(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
