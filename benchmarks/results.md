# Results and verification

## Strength by milestone

The rating rows below are archived milestone matches, not reruns for the current maintenance
changes. Sample size and time control matter: short, fast samples are useful for tuning, but are
not strong standalone rating claims. The project's target protocol is at least 200 games at
10s+0.1s over 20 or more diverse openings.

`tools/match.py` plays alternating colours against Stockfish configured with
`UCI_LimitStrength=true` and `UCI_Elo=<target>`, then reports W/D/L, score, an Elo difference, and
a 95% interval. It now schedules 24 seeded openings in pairs, with the engines swapping colours
for the second game of each pair. For a longer run (requires `python-chess`):

```bash
python3 tools/match.py --games 200 --elo 3000 --clock 10 --inc 0.1 --seed 1 --json out.json
```

`--movetime` is milliseconds per move; `--clock 10 --inc 0.1` requests 10 seconds plus a
0.1-second increment. `--engine`/`--opponent` take two binaries and `--our-option`/
`--opponent-option` set UCI options; `--elo 0` disables Stockfish strength limits for an A/B
comparison. The match runner's default `--games` is 200. Historical rows with fewer games or
shorter controls are retained as exploratory milestone results, not presented as meeting the
current target protocol.

| milestone | what changed | opponent | games | W-D-L | score | result |
|---|---|---|---:|---|---:|---|
| M2 | alpha-beta, qsearch, TT | `UCI_Elo 2000` | 200 | — | 0.40 | ≈1930 Elo (95% CI 1820–2040) |
| M3 | pruning + tapered evaluation | `UCI_Elo 2200` | 80 | — | 0.8375 | ≈2485 Elo |
| M3 | same | `UCI_Elo 2500` | 200 | — | 0.558 | ≈2558 Elo |
| M5 | handcrafted → HalfKP NNUE | `UCI_Elo 2500` | 40 | 31-8-1 | 0.875 | +329 Elo (≈2510 → ≈2875) |
| M6 | incremental accumulators | self, 120 games | 120 | 20-84-16 | 0.5167 | +11.6 Elo, CI [−50.9, +74.8] |
| M7 | HalfKAv2 network (SF14) | self, HalfKP net | 120 | 58-59-3 | 0.7292 | **+172 Elo**, CI [+107, +250] |
| M7 | HalfKAv2 network (SF14) | `UCI_Elo 3000` | 100 | 10-59-31 | 0.395 | **≈2926 Elo**, CI 2852–2994 |

The M6 interval includes zero. The M7 result against `UCI_Elo 3000` is based on 100 games at
100 ms/move and is noisy; its reported interval only narrowly excludes the opponent rating.

## Current local throughput

Maintenance verification was run on an x86-64 Intel Xeon Processor @ 2.60 GHz sandbox with GCC
12.2.0, Release optimization, and AVX2. Values are environment-specific; they are throughput
checks, not strength measurements.

| check | observed result |
|---|---|
| Start-position perft depth 5 | 4,865,609 nodes; median **13.8 Mnps** over five runs (~2.2× the earlier 6.22 Mnps single-run baseline) |
| Start-position search, 1-second movetime | depth 11; median **1.53 Mnps** over three runs |
| HalfKAv2 NNUE eval with ready accumulator | median **1.93 million evals/s** (≈0.52 μs/eval, five runs) |

No Stockfish match was run for this maintenance revision, so these measurements do not establish
a new Elo estimate. ARMv7 was not available in the local sandbox; the ARM figures in the historical
milestone notes remain archived results, not fresh measurements for this revision.

## Verification gates

On the local x86-64 build, `ctest --test-dir build --output-on-failure` passed **8/8** tests:

| gate | result |
|---|---:|
| `shahmat_perft` | 26/26 cases exact |
| `shahmat_tests` | 1,049 checks, 0 failures |
| `shahmat_eval_tests` | 12 checks, 0 failures |
| `shahmat_search_tests` | 30 checks, 0 failures |
| `shahmat_nnue_tests` | 14 checks per layout; HalfKP and HalfKAv2 both pass |
| UCI protocol | handshake, `isready`, and completed depth-8 search pass |
| UCI stop | returns a legal `bestmove` promptly |

CI uses CTest for the x86-64 suite and builds an ARMv7 binary; when QEMU is present, the same
completed-search UCI protocol check is run under emulation.
