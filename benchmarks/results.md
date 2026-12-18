# Measured results

Every number here was produced by a match, not by feel. `tools/match.py` plays N games with
alternating colours against Stockfish configured with `UCI_LimitStrength=true` and
`UCI_Elo=<target>`, then reports the score, the Elo difference and its 95% confidence interval.

```
python3 tools/match.py --games 100 --elo 3000 --movetime 100 --json out.json
```

`--movetime` is milliseconds per move; `--clock 15 --inc 0.5` plays a real time control
instead. `--engine`/`--opponent` take two binaries and `--our-option`/`--opponent-option`
set UCI options, which is how two versions of the engine are compared directly
(`--elo 0` disables the Stockfish side entirely).

## Strength by milestone

| milestone | what changed | opponent | games | W-D-L | score | result |
|---|---|---|---|---|---|---|
| M2 | alpha-beta, qsearch, TT | `UCI_Elo 2000` | 200 | — | 0.40 | ≈1930 Elo (95% CI 1820–2040) |
| M3 | pruning + tapered evaluation | `UCI_Elo 2200` | 80 | — | 0.8375 | ≈2485 Elo |
| M3 | same | `UCI_Elo 2500` | 200 | — | 0.558 | ≈2558 Elo |
| M5 | handcrafted → HalfKP NNUE | `UCI_Elo 2500` | 40 | 31-8-1 | 0.875 | +329 Elo (≈2510 → ≈2875) |
| M6 | incremental accumulators | self, 120 games | 120 | 20-84-16 | 0.5167 | +11.6 Elo, CI [−50.9, +74.8] |
| M7 | HalfKAv2 network (SF14) | self, HalfKP net | 120 | 58-59-3 | 0.7292 | **+172 Elo**, CI [+107, +250] |
| M7 | HalfKAv2 network (SF14) | `UCI_Elo 3000` | 100 | 10-59-31 | 0.395 | **≈2926 Elo**, CI 2852–2994 |

Two of those intervals include zero (M6) or barely exclude it (M7 vs 3000), which is stated
rather than rounded away: 100 games at 100 ms/move is a noisy instrument.

## Speed

| build | perft | evaluation | search |
|---|---|---|---|
| x86-64 (AVX2) | 6.3 Mnps | 0.4 us, 2.37 Mnps search, depth 12 in 1 s | — |
| ARMv7 under qemu | 0.57 Mnps | — | depth 6 in ~1 s |

## Gates that run in CI

`shahmat_perft` (26 cases), `shahmat_tests` (1005 checks), `shahmat_eval_tests` (12),
`shahmat_search_tests` (25), `shahmat_nnue_tests` (14, once per network layout) and a UCI
conformance check on x86-64 and on the ARMv7 cross build under qemu.
