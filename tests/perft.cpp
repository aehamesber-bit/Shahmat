// Perft — the ground truth for move generation. Any mismatch here is a bug.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "shahmat.h"

using namespace shahmat;

namespace {

struct Case {
    const char* name;
    const char* fen;
    int depth;
    uint64_t expected;
};

const char* STARTPOS = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
const char* KIWIPETE = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
const char* POS3 = "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1";
const char* POS4 = "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1";
const char* POS5 = "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8";
const char* POS6 = "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10";

const Case SUITE[] = {
    {"startpos d1", STARTPOS, 1, 20},
    {"startpos d2", STARTPOS, 2, 400},
    {"startpos d3", STARTPOS, 3, 8902},
    {"startpos d4", STARTPOS, 4, 197281},
    {"startpos d5", STARTPOS, 5, 4865609},
    {"kiwipete d1", KIWIPETE, 1, 48},
    {"kiwipete d2", KIWIPETE, 2, 2039},
    {"kiwipete d3", KIWIPETE, 3, 97862},
    {"kiwipete d4", KIWIPETE, 4, 4085603},
    {"pos3 d1", POS3, 1, 14},
    {"pos3 d2", POS3, 2, 191},
    {"pos3 d3", POS3, 3, 2812},
    {"pos3 d4", POS3, 4, 43238},
    {"pos3 d5", POS3, 5, 674624},
    {"pos4 d1", POS4, 1, 6},
    {"pos4 d2", POS4, 2, 264},
    {"pos4 d3", POS4, 3, 9467},
    {"pos4 d4", POS4, 4, 422333},
    {"pos5 d1", POS5, 1, 44},
    {"pos5 d2", POS5, 2, 1486},
    {"pos5 d3", POS5, 3, 62379},
    {"pos5 d4", POS5, 4, 2103487},
    {"pos6 d1", POS6, 1, 46},
    {"pos6 d2", POS6, 2, 2079},
    {"pos6 d3", POS6, 3, 89890},
    {"pos6 d4", POS6, 4, 3894594},
};

double elapsed_ms(std::chrono::steady_clock::time_point start) {
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(now - start).count();
}

int divide(const std::string& fen, int depth) {
    Position pos;
    pos.set_fen(fen);
    std::vector<Move> moves;
    generate_legal_moves(pos, moves);
    std::sort(moves.begin(), moves.end(), [](Move a, Move b) { return move_to_uci(a) < move_to_uci(b); });
    uint64_t total = 0;
    auto start = std::chrono::steady_clock::now();
    for (Move m : moves) {
        pos.make_move(m);
        uint64_t n = pos.perft(depth - 1);
        pos.unmake_move(m);
        total += n;
        std::printf("%s %llu\n", move_to_uci(m).c_str(), (unsigned long long)n);
    }
    double ms = elapsed_ms(start);
    std::printf("\nMoves: %zu   Nodes: %llu   %.0f nps\n", moves.size(), (unsigned long long)total,
                ms > 0 ? total / (ms / 1000.0) : 0.0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "divide") == 0) {
        if (argc < 4) {
            std::fprintf(stderr, "usage: %s divide <fen> <depth>\n", argv[0]);
            return 2;
        }
        return divide(argv[2], std::atoi(argv[3]));
    }
    if (argc >= 3) {
        Position pos;
        pos.set_fen(argv[1]);
        int depth = std::atoi(argv[2]);
        auto start = std::chrono::steady_clock::now();
        uint64_t n = pos.perft(depth);
        double ms = elapsed_ms(start);
        std::printf("perft(%d) = %llu   %.1f ms   %.0f nps\n", depth, (unsigned long long)n, ms,
                    ms > 0 ? n / (ms / 1000.0) : 0.0);
        return 0;
    }

    int failed = 0;
    std::printf("%-14s %12s %12s %8s\n", "case", "expected", "got", "result");
    std::printf("%s\n", std::string(50, '-').c_str());
    for (const Case& c : SUITE) {
        Position pos;
        pos.set_fen(c.fen);
        uint64_t got = pos.perft(c.depth);
        bool ok = got == c.expected;
        if (!ok) ++failed;
        std::printf("%-14s %12llu %12llu %8s\n", c.name, (unsigned long long)c.expected,
                    (unsigned long long)got, ok ? "ok" : "FAIL");
        std::fflush(stdout);
    }
    std::printf("%s\n%s\n", std::string(50, '-').c_str(),
                failed ? "PERFT FAILED" : "PERFT PASSED");
    return failed ? 1 : 0;
}
