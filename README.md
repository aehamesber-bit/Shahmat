# Shahmat — C++20 chess engine (UCI, ARMv7)

[![CI](https://github.com/aehamesber-bit/Shahmat/actions/workflows/ci.yml/badge.svg)](https://github.com/aehamesber-bit/Shahmat/actions/workflows/ci.yml)

A from-scratch chess engine: bitboards, alpha-beta search with pruning, and a neural
evaluation (NNUE) loaded from Stockfish network files. Targets phones as well as desktops —
the same source builds for x86-64 (AVX2) and ARMv7 (NEON).

Measured strength: **~2926 Elo** against Stockfish 14 at `UCI_Elo 3000`
(100 games, 10W 59D 31L, 100 ms/move; 95% CI 2852–2994).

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

Measured now: perft suite passes 26/26, unit tests 203 checks / 0 failures, search gates 25/25,
6.3 Mnps perft on x86 (0.57 under qemu-arm), depth 9 in one second from the start position.
Strength: 40 games against Stockfish at `UCI_Elo 2500` scored 51.25% (17W 7D 16L) with the
handcrafted evaluation and **87.5% (31W 8D 1L)** with the NNUE evaluation, i.e. about
**2510 vs 2840 Elo**: the network alone is worth +329 Elo. Clock play is implemented
(`go wtime/btime/winc/binc`).

## NNUE

The engine loads a pre-trained network from the Stockfish project and evaluates with it by
default. Two families are supported and picked automatically from the file header:

| file | layout | |
|---|---|---|
| `nets/nn-3475407dc199.nnue` (46 MB) | HalfKAv2 45056→512×2→16→32→1, 8 material stacks | **default** |
| `nets/nn-halfkp.nnue` (21 MB) | HalfKP 41024→256×2→32→32→1 | fallback |

`setoption name EvalFile value <file>` switches between them at runtime. The HalfKAv2 net is
worth **+172 Elo** (58W 59D 3L over 120 games) for about 10% of the nodes per second. Accumulators are updated incrementally down the search
tree (0.4 us per evaluation, 2.4 Mnps of search), so the network costs depth but not much of it; `setoption name UseNNUE value false` falls back to the
handcrafted evaluation, which is how the two were compared. `tools/nnue_verify.py` checks our
evaluation against the reference implementation: worst difference 1 cp over 20 random positions,
against Stockfish 12 for HalfKP and Stockfish 14 for HalfKAv2. `build/shahmat_nnue_tests [net]`
runs 14 gates against either network, including 6,147 moves checked byte-for-byte against a full
refresh. See `docs/M5.md`, `docs/M6.md` and `docs/M7.md`.
The engine searches for bundled networks in the current directory and beside the executable or
its project root, so launching `build/shahmat` from another working directory still loads NNUE.

```bash
tools/match.py --games 40 --elo 2200 --movetime 150    # strength gate
tools/match.py --games 20 --elo 2400 --clock 15 --inc 0.5   # real clock
```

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
tools/nnue_verify.py --reference /path/to/stockfish --positions 20
```

## Play

Any UCI GUI (Arena, CuteChess, BanksiaGUI) or:

```bash
printf 'uci\nisready\nposition startpos\ngo depth 6\nquit\n' | ./build/shahmat
```

## Layout

```
src/shahmat.h    types + the contract every module implements
src/bitboard.cpp attack tables, ray attacks, move encoding
src/position.cpp FEN, make/unmake, zobrist, perft
src/movegen.cpp  pseudo-legal + legal move generation
src/eval.cpp     evaluation (material baseline, tapered PST next)
src/search.cpp   search (random mover placeholder, alpha-beta next)
src/uci.cpp      UCI protocol loop
tests/perft.cpp  perft suite (ground truth)
tests/unit.cpp   invariants
```

## Notes

- Positions are cheap to copy (`StateInfo` stack of 256, explicit copy ctor that
  re-points `st_` into the copy's own stack).
- Sliding attacks use ray tables; magic bitboards are a later speed step.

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
