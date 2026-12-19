// Search gates. Expected best moves were verified against Stockfish 17.1 at depth 14.
#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

#include "search.h"
#include "shahmat.h"
#include "tt.h"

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

struct Tactic {
    const char* name;
    const char* fen;
    const char* best;
    int depth;
    int min_score;  // from the side to move; MATE-10 means "must claim mate"
};

const Tactic TACTICS[] = {
    {"mate1_backrank", "6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1", "a1a8", 4, MATE - 10},
    {"mate1_scholar", "r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5Q2/PPPP1PPP/RNB1K1NR w KQkq - 4 4", "f3f7", 4, MATE - 10},
    {"win_queen", "8/8/8/3q4/4P3/8/8/4K2k w - - 0 1", "e4d5", 4, 150},
    {"mate3_rook", "r5rk/5p1p/5R2/4B3/8/8/7P/7K w - - 0 1", "f6a6", 8, MATE - 20},
    {"mate3_black", "r1b1kb1r/pppp1ppp/5q2/4n3/3KP3/2N3PN/PPP4P/R1BQ1B1R b kq - 0 1", "f8c5", 8, MATE - 20},
};

void test_tactics() {
    TranspositionTable tt;
    tt.resize(16);
    for (const Tactic& t : TACTICS) {
        Position pos;
        pos.set_fen(t.fen);
        Limits lim;
        lim.depth = t.depth;
        tt.clear();
        SearchResult r = search(pos, lim, &tt);
        check(r.move != 0, std::string(t.name) + ": returned a move");
        check(move_to_uci(r.move) == t.best,
              std::string(t.name) + ": expected " + t.best + " got " + move_to_uci(r.move) +
                  " (score " + std::to_string(r.score) + ")");
        check(r.score >= t.min_score,
              std::string(t.name) + ": score " + std::to_string(r.score) + " >= " +
                  std::to_string(t.min_score));
    }
}

void test_startpos_sanity() {
    Position pos;
    Limits lim;
    lim.depth = 5;
    TranspositionTable tt;
    tt.resize(16);
    SearchResult r = search(pos, lim, &tt);
    check(r.move != 0, "startpos: returned a move");
    std::vector<Move> legal;
    generate_legal_moves(pos, legal);
    bool found = false;
    for (Move m : legal)
        if (m == r.move) found = true;
    check(found, "startpos: move is legal");
    check(r.nodes > 1000, "startpos: searched more than 1000 nodes (" + std::to_string(r.nodes) + ")");
    check(r.depth == 5, "startpos: reached the requested depth");
}

void test_external_stop() {
    Position pos;
    TranspositionTable tt;
    tt.resize(1);
    std::atomic<bool> stop{true};
    Limits lim;
    lim.depth = 64;
    lim.stop = &stop;
    SearchResult r = search(pos, lim, &tt);
    std::vector<Move> legal;
    generate_legal_moves(pos, legal);
    bool found = false;
    for (Move m : legal)
        if (m == r.move) found = true;
    check(found, "external stop: returns a legal fallback move");
    check(r.nodes == 0, "external stop: stops before searching nodes");
}

void test_tt_basics() {
    const uint64_t zobrist = 0x1234567890ABCDEFULL;
    check(TranspositionTable::make_key(zobrist, 17) ==
              TranspositionTable::make_key(zobrist, 17),
          "tt: same board and halfmove clock produce the same key");
    check(TranspositionTable::make_key(zobrist, 17) !=
              TranspositionTable::make_key(zobrist, 99),
          "tt: different fifty-move horizons produce different keys");

    TranspositionTable tt;
    tt.resize(1);
    check(tt.entries() > 100, "tt: resize(1MB) allocates entries");
    const uint64_t key17 = TranspositionTable::make_key(zobrist, 17);
    const uint64_t key99 = TranspositionTable::make_key(zobrist, 99);
    Move m = make_move(parse_square("e2"), parse_square("e4"));
    tt.store(key17, 7, 42, TT_EXACT, m, 0);
    int score = 0;
    Move hit = 0;
    bool ok = tt.probe(key17, 7, -100, 100, 0, score, hit);
    check(ok, "tt: exact hit");
    check(score == 42, "tt: score round-trips");
    check(hit == m, "tt: move round-trips");
    int s2 = 0;
    Move h2 = 0;
    check(!tt.probe(key99, 7, -100, 100, 0, s2, h2),
          "tt: position with a different halfmove clock misses");
    check(!tt.probe(0x1111111111111111ULL, 7, -100, 100, 0, s2, h2), "tt: miss on unknown key");
    tt.clear();
    check(!tt.probe(key17, 7, -100, 100, 0, s2, h2), "tt: clear empties the table");
}

}  // namespace

int main() {
    test_tt_basics();
    test_tactics();
    test_startpos_sanity();
    test_external_stop();
    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
