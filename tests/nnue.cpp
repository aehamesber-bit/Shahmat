// NNUE gates: the net loads, evaluates sanely, and is exactly colour-symmetric.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "nnue.h"
#include "search.h"
#include "shahmat.h"

using namespace shahmat;

namespace {

int failures = 0;
int checks = 0;

void check(bool cond, const std::string& what) {
    ++checks;
    if (!cond) {
        ++failures;
        std::printf("FAIL  %s\n", what.c_str());
    }
}

// HalfKP orients the board by a 180-degree rotation for the black perspective, so the
// colour-swapped equivalent of a position is its 180-degree rotation: reverse the rank
// order, reverse each rank, and swap the case of every piece.
std::string mirror_fen(const std::string& fen, int flip_mask = 63) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : fen) {
        if (c == ' ') {
            parts.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    parts.push_back(cur);
    if (parts.size() < 4) return fen;

    std::vector<std::string> ranks;
    std::string rank;
    for (char c : parts[0]) {
        if (c == '/') {
            ranks.push_back(rank);
            rank.clear();
        } else {
            rank += c;
        }
    }
    ranks.push_back(rank);

    std::string board;
    for (size_t i = ranks.size(); i-- > 0;) {
        if (!board.empty()) board += '/';
        for (size_t j = 0; j < ranks[i].size(); ++j) {
            const size_t jj = (flip_mask == 63) ? ranks[i].size() - 1 - j : j;
            const char c = ranks[i][jj];
            if (c >= 'a' && c <= 'z')
                board += char(c - 'a' + 'A');
            else if (c >= 'A' && c <= 'Z')
                board += char(c - 'A' + 'a');
            else
                board += c;
        }
    }

    const std::string side = (parts[1] == "w") ? "b" : "w";
    return board + " " + side + " - - 0 1";
}

int eval_of(const char* fen) {
    Position pos;
    pos.set_fen(fen);
    return evaluate(pos);
}

const char* kPositions[] = {
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4",
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    "4k3/8/8/3q4/4P3/8/8/4K3 w - - 0 1",
    "r2q1rk1/pp2ppbp/2n2np1/2pp4/3P1B2/2PBPN2/PP1N1PPP/R2Q1RK1 w - - 0 9",
};

}  // namespace

int main(int argc, char** argv) {
    const std::string net = argc > 1 ? argv[1] : "nets/nn-3475407dc199.nnue";
    if (!load_nnue(net)) {
        std::printf("FAIL  could not load %s\n1 checks, 1 failures\n", net.c_str());
        return 1;
    }
    set_use_nnue(true);
    check(nnue_loaded(), "the net is loaded");
    check(std::string(nnue_architecture()) == (net.find("halfkp") != std::string::npos ? "HalfKP" : "HalfKAv2"),
          std::string("the net is loaded as ") + nnue_architecture());

    const int start = eval_of(kPositions[0]);
    check(start > -150 && start < 150, "the start position is near zero (" + std::to_string(start) + ")");

    for (const char* fen : kPositions) {
        Position pos, mirrored;
        pos.set_fen(fen);
        mirrored.set_fen(mirror_fen(fen, nnue_orientation_mask()));
        const int a = evaluate(pos);
        const int b = evaluate(mirrored);
        check(a == b, std::string("colour symmetry on ") + fen + " (" + std::to_string(a) + " vs " +
                          std::to_string(b) + ")");
    }

    const int base = eval_of("4k3/pp6/8/8/8/8/PP6/4K3 w - - 0 1");
    const int knight_gain = eval_of("4k3/pp6/8/8/8/8/PP2N3/4K3 w - - 0 1") - base;
    const int rook_gain = eval_of("4k3/pp6/8/8/8/8/PP2R3/4K3 w - - 0 1") - base;
    const int queen_gain = eval_of("4k3/pp6/8/8/8/8/PP2Q3/4K3 w - - 0 1") - base;
    const int black_queen_gain = eval_of("4k3/pp2q3/8/8/8/8/PP6/4K3 w - - 0 1") - base;
    check(base > -60 && base < 60, "a balanced pawn position is near zero (" + std::to_string(base) + ")");
    check(knight_gain > 100 && rook_gain > knight_gain && queen_gain > 500,
          "material gains knight=" + std::to_string(knight_gain) + " rook=" + std::to_string(rook_gain) +
              " queen=" + std::to_string(queen_gain));
    check(black_queen_gain < -500,
          "a black queen is negative for white (" + std::to_string(black_queen_gain) + ")");

    // Incremental accumulators must reproduce the from-scratch ones exactly. Walk random
    // games so captures, promotions, castles, en passant and king moves all get exercised.
    {
        uint64_t rng = 0x9E3779B97F4A7C15ull;
        int mismatches = 0;
        long long steps = 0;
        for (int game = 0; game < 6; ++game) {
            Position walk;
            walk.set_fen(kPositions[game % 6]);
            Accumulator live, next, fresh;
            nnue().refresh(walk, live);
            for (int ply = 0; ply < 160; ++ply) {
                std::vector<Move> legal;
                generate_legal_moves(walk, legal);
                if (legal.empty() || walk.is_draw()) break;
                rng = rng * 6364136223846793005ull + 1442695040888963407ull;
                const Move m = legal[(rng >> 33) % legal.size()];

                const NnueDelta delta = NNUE::make_delta(walk, m);
                walk.make_move(m);
                nnue().update(walk, delta, live, next);
                live = next;

                nnue().refresh(walk, fresh);
                ++steps;
                if (std::memcmp(&live, &fresh, sizeof(Accumulator)) != 0 ||
                    nnue().evaluate(walk, live) != nnue().evaluate(walk)) {
                    ++mismatches;
                    if (mismatches == 1) {
                        for (int pc = 0; pc < 2; ++pc) {
                            for (int i = 0; i < 256; ++i) {
                                if (live.v[pc][i] != fresh.v[pc][i]) {
                                    std::printf("FAIL  %s move=%s persp=%d lane=%d live=%d fresh=%d\n",
                                                walk.fen().c_str(), move_to_uci(m).c_str(), pc, i,
                                                int(live.v[pc][i]), int(fresh.v[pc][i]));
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }
        check(mismatches == 0, "incremental accumulators match a full refresh over " +
                                   std::to_string(steps) + " positions (" +
                                   std::to_string(mismatches) + " mismatches)");
    }

    // The search reuses one accumulator across sibling moves, so check every legal move at
    // every node of the walk, not just the one that gets played.
    {
        uint64_t rng = 0x2545F4914F6CDD1Dull;
        int mismatches = 0;
        long long checked_moves = 0;
        for (int game = 0; game < 3; ++game) {
            Position walk;
            walk.set_fen(kPositions[game % 6]);
            Accumulator live, child, fresh;
            nnue().refresh(walk, live);
            for (int ply = 0; ply < 60; ++ply) {
                std::vector<Move> legal;
                generate_legal_moves(walk, legal);
                if (legal.empty() || walk.is_draw()) break;
                for (Move m : legal) {
                    const NnueDelta delta = NNUE::make_delta(walk, m);
                    walk.make_move(m);
                    nnue().update(walk, delta, live, child);
                    nnue().refresh(walk, fresh);
                    ++checked_moves;
                    if (std::memcmp(&child, &fresh, sizeof(Accumulator)) != 0) {
                        ++mismatches;
                        if (mismatches == 1) {
                            std::printf("FAIL  sibling accumulator mismatch after %s in %s\n",
                                        move_to_uci(m).c_str(), walk.fen().c_str());
                        }
                    }
                    walk.unmake_move(m);
                }
                rng = rng * 6364136223846793005ull + 1442695040888963407ull;
                const Move m = legal[(rng >> 33) % legal.size()];
                const NnueDelta delta = NNUE::make_delta(walk, m);
                walk.make_move(m);
                nnue().update(walk, delta, live, child);
                live = child;
            }
        }
        check(mismatches == 0, "every legal move keeps the accumulator exact (" +
                                   std::to_string(checked_moves) + " moves, " +
                                   std::to_string(mismatches) + " mismatches)");
    }

    // Throughput, printed for the efficiency comparison against the handcrafted eval.
    Position pos;
    pos.set_fen(kPositions[2]);
    const auto t0 = std::chrono::steady_clock::now();
    int sink = 0;
    for (int i = 0; i < 20000; ++i) sink += evaluate(pos);
    const auto t1 = std::chrono::steady_clock::now();
    const double secs = std::chrono::duration<double>(t1 - t0).count();
    std::printf("\nNNUE evaluation (from scratch): %.0f evals/s (%.1f us each, sink %d)\n",
                20000 / secs, secs * 1e6 / 20000, sink);

    Accumulator warm;
    nnue().refresh(pos, warm);
    const auto t2 = std::chrono::steady_clock::now();
    int sink2 = 0;
    for (int i = 0; i < 20000; ++i) sink2 += nnue().evaluate(pos, warm);
    const auto t3 = std::chrono::steady_clock::now();
    const double secs2 = std::chrono::duration<double>(t3 - t2).count();
    std::printf("NNUE evaluation (accumulator ready): %.0f evals/s (%.1f us each, sink %d)\n",
                20000 / secs2, secs2 * 1e6 / 20000, sink2);

    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
