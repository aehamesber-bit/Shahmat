# Shahmat — C++20 chess engine (UCI, ARMv7)

[![CI](https://github.com/aehamesber-bit/Shahmat/actions/workflows/ci.yml/badge.svg)](https://github.com/aehamesber-bit/Shahmat/actions/workflows/ci.yml)

A from-scratch chess engine: bitboards, alpha-beta search with pruning, and a neural
evaluation (NNUE) loaded from Stockfish network files. Targets phones as well as desktops —
the same source builds for x86-64 (AVX2) and ARMv7 (NEON).

Archived strength estimate: **~2926 Elo** against Stockfish 14 at `UCI_Elo 3000`
(100 games, 10W 59D 31L, 100 ms/move; 95% CI 2852–2994). This short match is a noisy
estimate, not a current independent reproduction; see `benchmarks/results.md`.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j4
./build/shahmat            # UCI on stdin/stdout
```

See `ROADMAP.md` for the milestone plan and Elo gates, `docs/` for the notes written while
building each milestone.

## Status

| Milestone | Gate | State |
|---|---|---|
| M0 skeleton | builds x86 + ARMv7, UCI handshake | done |
| M1 move generation | perft suite exact (26 cases) | **done** |
| M2 search | alpha-beta + qsearch + TT | **done — ~1930 Elo** |
| M3 pruning + eval | score > 60% vs Stockfish 2200 | **done — 83.75%, ~2485 Elo** |
| M4 pruning depth + tuning | SPRT vs 2500 | done — ~2510 Elo |
| M5 NNUE evaluation | integrate a pre-trained net | **done — ~2875 Elo** |
| M6 incremental accumulators | recover the lost nps | **done — 2.4 Mnps, +12 Elo** |
| M7 HalfKAv2 network | Stockfish 14 net, 512-wide, 8 stacks | **done — ~2926 Elo, +172 over M6** |

Current verification: CTest passes all 8 registered suites; perft is exact for all 26 cases,
unit tests pass 1,049 checks, evaluation 12, search 30, and each NNUE layout 14. On the local
x86-64 sandbox (GCC 12.2, AVX2), start-position perft depth 5 measured a median 13.8 Mnps over
five runs; a 1-second NNUE search reached depth 11 at a median 1.53 Mnps over three runs. These
are machine-specific throughput measurements, not Elo estimates. The historical 40-game result
against `UCI_Elo 2500` scored 51.25% (17W 7D 16L) with handcrafted evaluation and **87.5%
(31W 8D 1L)** with NNUE, an estimated +329 Elo for the network. Clock play is implemented
(`go wtime/btime/winc/binc`).

## NNUE

The engine loads a pre-trained network from the Stockfish project and evaluates with it by
default. Two families are supported and picked automatically from the file header:

| file | layout | |
|---|---|---|
| `nets/nn-3475407dc199.nnue` (46 MB) | HalfKAv2 45056→512×2→16→32→1, 8 material stacks | **default** |
| `nets/nn-halfkp.nnue` (21 MB) | HalfKP 41024→256×2→32→32→1 | fallback |

`setoption name EvalFile value <file>` switches between them at runtime. The archived 120-game
A/B result for HalfKAv2 is **+172 Elo** over HalfKP (95% CI +107…+250); see
`benchmarks/results.md` for the sample sizes and caveats. Accumulators are updated incrementally
down the search tree, and `setoption name UseNNUE value false` switches to the handcrafted
evaluation. `tools/nnue_verify.py` compares our evaluation with a reference build; the recorded
result is at most 1 cp over 20 positions for each supported network. The command
`./build/shahmat_nnue_tests [net]` runs 14 gates per layout, including 6,147 moves compared with
a full refresh. See
`docs/M5.md`, `docs/M6.md` and `docs/M7.md` for the historical implementation notes. The engine
searches for bundled networks in the current directory and beside the executable or its project
root, so launching `build/shahmat` from another working directory still loads NNUE.

```bash
# Fast tuning smoke test; too small/short for a stable rating claim.
python3 tools/match.py --games 40 --elo 2200 --movetime 150

# Longer rating run: at least 200 games, paired colours per opening, varied openings.
python3 tools/match.py --games 200 --elo 2500 --clock 10 --inc 0.1 --seed 1 --json results.json
```

Match runs require `python-chess` (`python3 -m pip install python-chess`).

## Build

```bash
# x86-64
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j4

# ARMv7 phone (armv7-a + NEON, hard float)
cmake -DCMAKE_TOOLCHAIN_FILE=cmake/armv7.cmake -B build-arm -DCMAKE_BUILD_TYPE=Release
cmake --build build-arm -j4

# run the ARM binary on a PC
qemu-arm-static -L /usr/arm-linux-gnueabihf build-arm/shahmat
```

## Verify

Run the complete registered suite (perft, unit/eval/search, both NNUE layouts, and UCI tests):

```bash
ctest --test-dir build --output-on-failure
```

Individual gates are also available:

```bash
./build/shahmat_perft                          # perft suite, must print PERFT PASSED
./build/shahmat_perft divide "<fen>" 4         # per-move breakdown for debugging
./build/shahmat_tests                          # unit tests (FEN, make/unmake, zobrist, castling, long games)
./build/shahmat_eval_tests                     # evaluation gates
./build/shahmat_search_tests                   # search gates (mates, tactics)
./build/shahmat_nnue_tests                     # 14 NNUE gates on the default net
./build/shahmat_nnue_tests nets/nn-halfkp.nnue # ... and on the other layout
python3 tests/uci_stop.py ./build/shahmat      # stop must return bestmove promptly
```

The network verifier compares our evaluation with a reference Stockfish build:

```bash
python3 tools/nnue_verify.py --reference /path/to/stockfish --positions 20
```

## Play

Load `build/shahmat` in any UCI GUI (Arena, CuteChess, BanksiaGUI), or run it interactively:

```bash
./build/shahmat
```

Send `uci`, `isready`, `position startpos`, then `go depth 6`; wait for `bestmove` before sending
`quit`. The UCI test in `tests/uci_protocol.py` demonstrates a complete, synchronized command
sequence.

## Layout

```
src/shahmat.h    core types, Position/state, move and NNUE accumulator contracts
src/bitboard.cpp leaper tables, ray-based sliding attacks, square/move helpers
src/position.cpp FEN, make/unmake, Zobrist, repetition/draw detection, perft
src/movegen.cpp  pseudo-legal generation and legal filtering
src/eval.cpp     tapered handcrafted evaluation and NNUE dispatch/options
src/nnue.h/.cpp  HalfKP/HalfKAv2 loader, feature indexing, incremental accumulators, SIMD inference
src/search.h/.cpp iterative-deepening PVS, quiescence, pruning, move ordering, TT integration
src/tt.h/.cpp    fixed-size transposition table and rule-50-aware search keys
src/uci.h/.cpp   threaded UCI loop, options, clocks, stop/join handling
src/main.cpp     engine entry point
tests/           perft, unit, eval, search, NNUE, UCI protocol and stop tests
tools/           match runner and NNUE reference verifier
docs/            historical milestone implementation notes
benchmarks/      archived match results and current verification measurements
cmake/           ARMv7 cross-compilation toolchain
```

## Notes

- `Position` owns a 256-entry `StateInfo` stack; its explicit copy operations re-point `st_` into
the copy's own stack. The hot mutable legal-move path tests candidates with make/unmake and
restores the position instead of copying the full stack for every candidate. A const overload
uses one private copy to preserve its input.
- Sliding attacks use ray tables rather than magic bitboards.

## Networks

The two bundled `.nnue` files come from the Stockfish project and are distributed under the
same licence as Stockfish (GPLv3):

| file | architecture | source |
|---|---|---|
| `nets/nn-3475407dc199.nnue` | HalfKAv2 (Stockfish 14) | Stockfish `nn-3475407dc199.nnue` |
| `nets/nn-halfkp.nnue` | HalfKP (Stockfish 12 era) | Stockfish `nn-62ef826d1a6d.nnue` |

Both are unmodified. The engine reads the layout from the file header, so either can be loaded
with `setoption name EvalFile value <file>`; the HalfKAv2 one is the default. No Stockfish source
code is included or linked — `docs/M5.md` and `docs/M7.md` describe the formats as they were
reverse-engineered from the files and cross-checked against the reference builds.

## Licence

GPLv3 (`LICENSE`), because the bundled networks are GPLv3. Copyright (C) 2026 AehamEsper.
Project maintainer: AehamEsper.
