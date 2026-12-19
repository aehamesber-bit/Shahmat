# Shahmat — roadmap

Chess engine in C++20: UCI, ARMv7 phones, target ≈3000 Elo.

Project owner and maintainer: **AehamEsper**. Project decisions, implementation, and milestone
verification are maintained under this identity.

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

For a rating claim, use ≥ 200 games at 10s+0.1s and at least 20 diverse openings, and archive
the result and seed under `benchmarks/`. The runner now schedules 24 seeded openings in pairs,
with the engines swapping colours for the second game of each pair. Shorter or faster matches are
useful for tuning, but must be labelled as preliminary rather than a stable rating estimate.

## Correctness gates that never regress

1. `shahmat_perft` — all cases exact (CI-style hard gate).
2. `shahmat_tests` — unit tests: FEN roundtrip, make/unmake symmetry, incremental Zobrist,
   castling rights, en passant edge cases.
3. UCI conformance: `uci`, `isready`, `position startpos moves ...`, `go depth N`, `bestmove`.

## Layout

```
src/       engine modules (Position, move generation, evaluation, search, TT, UCI)
tests/    perft, unit/eval/search/NNUE gates, and UCI integration tests
tools/    match.py (UCI match + Elo CI), nnue_verify.py (reference checks)
cmake/    armv7.cmake cross toolchain
build/    CMake output (ignored by Git)
docs/     historical milestone notes
benchmarks/ archived strength data and current verification measurements
```
