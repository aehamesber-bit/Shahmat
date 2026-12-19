// Unit tests for board representation. No external framework: keep it dependency-free.
#include <cstdio>
#include <string>
#include <vector>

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

Move find_move(Position& pos, const std::string& uci) {
    std::vector<Move> moves;
    generate_legal_moves(pos, moves);
    for (Move m : moves)
        if (move_to_uci(m) == uci) return m;
    return 0;
}

bool play_move(Position& pos, const std::string& uci) {
    const Move move = find_move(pos, uci);
    return move != 0 && pos.make_move(move);
}

void test_fen_roundtrip() {
    const char* fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
        "4k3/8/8/8/8/8/8/4K2R b K - 0 1",
    };
    for (const char* f : fens) {
        Position p;
        p.set_fen(f);
        check(p.fen() == f, std::string("full FEN roundtrip: ") + f);
    }
}

void test_startpos_counts() {
    Position p;
    check(bb::popcount(p.pieces(WHITE)) == 16, "startpos white pieces = 16");
    check(bb::popcount(p.pieces(BLACK)) == 16, "startpos black pieces = 16");
    check(p.king_sq(WHITE) == parse_square("e1"), "white king on e1");
    check(p.king_sq(BLACK) == parse_square("e8"), "black king on e8");
    check(p.side_to_move() == WHITE, "white to move");
}

void test_attackers() {
    Position p;
    p.set_fen("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1");
    Bitboard att = p.attackers_to(parse_square("d3"), p.occupied());
    check(att & p.pieces(WHITE, PAWN), "e2 pawn attacks d3");
    p.set_fen("4k3/8/8/8/8/8/8/R3K3 w Q - 0 1");
    check(p.square_attacked(parse_square("a8"), WHITE, p.occupied()), "rook on a1 attacks a8");
    check(!p.square_attacked(parse_square("b8"), WHITE, p.occupied()), "a1 rook does not attack b8");
}

void test_make_unmake() {
    const char* fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    };
    for (const char* f : fens) {
        Position p;
        p.set_fen(f);
        std::vector<Move> moves;
        generate_legal_moves(p, moves);
        const std::string before = p.fen();
        const uint64_t key_before = p.key();
        for (Move m : moves) {
            p.make_move(m);
            p.unmake_move(m);
            check(p.fen() == before, "make/unmake restores fen: " + move_to_uci(m));
            check(p.key() == key_before, "make/unmake restores key: " + move_to_uci(m));
        }
    }
}

void test_incremental_key() {
    Position p;
    p.set_fen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    std::vector<Move> moves;
    generate_legal_moves(p, moves);
    for (Move m : moves) {
        p.make_move(m);
        Position copy;
        copy.set_fen(p.fen());
        check(copy.key() == p.key(), "incremental zobrist matches recomputed: " + move_to_uci(m));
        p.unmake_move(m);
    }
}

void test_movegen_counts() {
    Position p;
    std::vector<Move> moves;
    const std::string start_fen = p.fen();
    const uint64_t start_key = p.key();
    generate_legal_moves(p, moves);
    check(moves.size() == 20, "startpos has 20 legal moves");
    check(p.fen() == start_fen && p.key() == start_key,
          "in-place legal generation restores the position");
    const Position& const_pos = p;
    std::vector<Move> const_moves;
    generate_legal_moves(const_pos, const_moves);
    check(const_moves.size() == 20 && p.fen() == start_fen && p.key() == start_key,
          "const legal generation preserves the source position");

    p.set_fen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    moves.clear();
    const std::string kiwipete_fen = p.fen();
    const uint64_t kiwipete_key = p.key();
    generate_legal_moves(p, moves);
    check(moves.size() == 48, "kiwipete has 48 legal moves");
    check(p.fen() == kiwipete_fen && p.key() == kiwipete_key,
          "in-place Kiwipete generation restores the position");

    // checkmate: no legal moves
    p.set_fen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3");
    moves.clear();
    generate_legal_moves(p, moves);
    check(moves.empty(), "fool's mate has no legal moves");
}

void test_eval_symmetry() {
    Position p;
    p.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    check(evaluate(p) == 0, "startpos eval is 0");
    p.set_fen("4k3/8/8/8/8/8/8/4K2R w K - 0 1");
    check(evaluate(p) > 0, "extra rook is positive for white");
    p.set_fen("4k3/8/8/8/8/8/8/4K2R b K - 0 1");
    check(evaluate(p) < 0, "same position with black to move is negative");
}

void test_fullmove_number() {
    Position pos;
    check(pos.fen().ends_with(" 0 1"), "start position starts at fullmove 1");
    check(play_move(pos, "e2e4"), "white's first move is legal");
    check(pos.fen().ends_with(" 0 1"), "fullmove number does not advance after White moves");
    check(play_move(pos, "e7e5"), "Black's first move is legal");
    check(pos.fen().ends_with(" 0 2"), "fullmove number advances after Black moves");
}

void test_repetition_draw() {
    Position pos;
    const char* cycle[] = {"g1f3", "g8f6", "f3g1", "f6g8"};
    for (const char* move : cycle) check(play_move(pos, move), std::string("first cycle ") + move);
    check(!pos.is_draw(), "two occurrences are not yet a threefold repetition");
    for (const char* move : cycle) check(play_move(pos, move), std::string("second cycle ") + move);
    check(pos.is_draw(), "third occurrence of the start position is a draw");

    Position null_line;
    check(null_line.make_null(), "first search null move is allowed");
    check(null_line.make_null(), "second search null move is allowed");
    check(!null_line.is_draw(), "search-only null moves do not count as repetitions");

    Position null_loop;
    check(null_loop.make_null(), "null-loop search move is allowed");
    const char* cycle_from_null[] = {"g8f6", "g1f3", "f6g8", "f3g1"};
    for (int repeat = 0; repeat < 2; ++repeat)
        for (const char* move : cycle_from_null)
            check(play_move(null_loop, move), std::string("post-null cycle ") + move);
    check(!null_loop.is_draw(), "a null position is not counted as a real repetition");
}

void test_null_move_state() {
    Position no_ep;
    no_ep.set_fen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 17");
    Position no_ep_capturer;
    no_ep_capturer.set_fen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 17");
    check(no_ep.key() == no_ep_capturer.key(),
          "uncapturable en-passant target does not distinguish repetition keys");

    Position pos;
    pos.set_fen("4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 17");
    Position without_ep;
    without_ep.set_fen("4k3/8/8/8/3pP3/8/8/4K3 b - - 0 17");
    check(pos.key() != without_ep.key(), "legal en-passant right is part of the repetition key");
    Position pinned_ep;
    pinned_ep.set_fen("8/8/8/8/k2pP2R/8/8/K7 b - e3 0 1");
    Position pinned_without_ep;
    pinned_without_ep.set_fen("8/8/8/8/k2pP2R/8/8/K7 b - - 0 1");
    check(pinned_ep.key() == pinned_without_ep.key(),
          "illegal en-passant due to a pin does not change the repetition key");

    Position after_double_push;
    after_double_push.set_fen("4k3/8/8/8/3p4/8/4P3/4K3 w - - 0 1");
    check(play_move(after_double_push, "e2e4"), "double pawn push is legal");
    Position rebuilt_after_push;
    rebuilt_after_push.set_fen(after_double_push.fen());
    check(after_double_push.key() == rebuilt_after_push.key(),
          "incremental double-push key matches its FEN");
    check(after_double_push.key() != without_ep.key(),
          "double push hashes a capturable en-passant right");

    const std::string before = pos.fen();
    const uint64_t key_before = pos.key();
    check(pos.make_null(), "null move is allowed outside check");
    check(pos.ep_square() == NO_SQUARE, "null move clears the en-passant square");
    Position rebuilt;
    rebuilt.set_fen(pos.fen());
    check(pos.key() == rebuilt.key(), "null move Zobrist key matches its FEN");
    check(pos.halfmove_clock() == 0, "null move does not advance the fifty-move clock");
    check(pos.fen().ends_with(" 0 17"), "null move does not advance the FEN fullmove number");
    pos.unmake_null();
    check(pos.fen() == before && pos.key() == key_before, "unmaking null restores FEN and key");
}

void test_long_game_history() {
    // A UCI move list can be longer than the position's fixed state array; replaying it must
    // not run off the end (it did: a 256-ply game corrupted the Position).
    Position pos;
    pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    const char* cycle[] = {"g1f3", "g8f6", "f3g1", "f6g8"};
    const std::string fen_before = pos.fen();
    for (int i = 0; i < 400; ++i) {
        const std::string text = cycle[i % 4];
        std::vector<Move> moves;
        generate_legal_moves(pos, moves);
        Move chosen = 0;
        for (Move m : moves)
            if (square_name(from_sq(m)) + square_name(to_sq(m)) == text) chosen = m;
        check(chosen != 0, std::string("cycle move ") + text + " is legal");
        if (chosen == 0) return;
        check(pos.make_move(chosen), std::string("apply ") + text);
    }
    check(pos.fen().substr(0, pos.fen().find(' ')) == fen_before.substr(0, fen_before.find(' ')),
          "400 plies of shuffling return to the start position");
    check(pos.halfmove_clock() == 400, "the halfmove clock survives the collapsed history");
    check(pos.fen().ends_with(" 400 201"), "fullmove number survives the collapsed history");
}

}  // namespace

int main() {
    test_fen_roundtrip();
    test_startpos_counts();
    test_attackers();
    test_make_unmake();
    test_incremental_key();
    test_movegen_counts();
    test_eval_symmetry();
    test_fullmove_number();
    test_repetition_draw();
    test_null_move_state();
    test_long_game_history();
    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
