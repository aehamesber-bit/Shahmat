# Shahmat — roadmap

Chess engine in C++20: UCI, ARMv7 phones, target ≈3000 Elo.

Roles: **master** (the agent) sets scope and verifies, **opencode** implements the heavy
modules, an independent **reviewer** model audits every milestone with numbers.

The table below is the original plan, kept for the reasoning. What was actually built, with
measured numbers, is the status table in `README.md`; the notes per milestone are in `docs/`.

## Reality check on "3000 Elo"

3000 is Stockfish territory (Stockfish 17.1 measures ~3600+ on CCRL). A hand-written classical
engine plateaus around **2400–2700**. Everything above that needs a neural evaluation (NNUE) plus
tens of millions of tuning games. So the plan reaches ~2700 honestly, then switches to NNUE as a
separate, clearly-scoped phase. No milestone is declared done without a measured number.

## Milestones and gates

| # | Scope | Gate (objective) |
|---|---|---|
| **M0** | Skeleton: build system (x86 + ARMv7), board, FEN, make/unmake, Zobrist, UCI handshake, perft harness | builds on both targets; `uciok`/`readyok`; `bestmove` legal |
| **M1** | Move generation: all pieces, castling, en passant, promotions, legality | **perft suite exact** (26 cases incl. Kiwipete + positions 3–6) |
| **M2** | Search core: negamax alpha-beta, iterative deepening, quiescence, TT, MVV-LVA, killers, history | mates found in ≤ depth 5; NPS baseline; first Elo measurement |
| **M3** | Pruning: null-move, LMR, futility, razoring, SEE, aspiration windows, check extensions | Elo ≥ 2200 vs Stockfish limited |
| **M4** | Evaluation: tapered PST, pawn structure, king safety, mobility, passed pawns, bishop pair | Elo ≥ 2500 |
| **M5** | Tuning: SPSA / Texel on self-play data, time management | Elo ≥ 2650 |
| **M6** | NNUE: inference + net (public or self-trained), SIMD-free fallback for ARMv7 | Elo ≥ 2800 |
| **M7** | ARMv7 hardening: NEON paths, memory limits, on-device benchmark | same Elo on ARM as x86 within noise |

## Elo measurement protocol

Never compare by feel. `tools/match.py` plays N games (colours alternating) against
Stockfish with `UCI_LimitStrength=true` and `UCI_Elo=<target>`, then reports:

- score, W/D/L,
- Elo difference with a 95% confidence interval,
- the implied engine rating (opponent rating + difference).

Rules: ≥ 200 games for a milestone gate, time control 10s+0.1s, opening book of ≥ 20 diverse
positions so games are not all the same, and every result archived under `benchmarks/`.

## Correctness gates that never regress

1. `shahmat_perft` — all cases exact (CI-style hard gate).
2. `shahmat_tests` — unit tests: FEN roundtrip, make/unmake symmetry, incremental Zobrist,
   castling rights, en passant edge cases.
3. UCI conformance: `uci`, `isready`, `position startpos moves ...`, `go depth N`, `bestmove`.

## Layout

```
src/      engine (shahmat.h is the contract; movegen/eval/search/uci modules)
tests/    perft.cpp (ground truth), unit.cpp (invariants)
tools/    match.py (UCI match + Elo CI), bench.sh
cmake/    armv7.cmake cross toolchain
builds/   produced binaries
docs/     milestone notes, benchmark archives
```
