#include "shahmat.h"

namespace shahmat {

namespace {

void append_moves(Square from, Bitboard targets, Bitboard occupied, std::vector<Move>& out) {
    while (targets) {
        Square to = bb::pop_lsb(targets);
        int flags = (occupied & square_bb(to)) ? CAPTURE : QUIET;
        out.push_back(make_move(from, to, flags));
    }
}

void generate_pawn_moves(const Position& pos, std::vector<Move>& out) {
    Color us = pos.side_to_move();
    Color them = Color(us ^ 1);
    int dir = (us == WHITE) ? 1 : -1;
    int promo_rank = (us == WHITE) ? 7 : 0;
    int start_rank = (us == WHITE) ? 1 : 6;
    Bitboard pawns = pos.pieces(us, PAWN);
    Bitboard enemy_bb = pos.pieces(them);
    while (pawns) {
        Square s = bb::pop_lsb(pawns);
        int f = file_of(s);
        int r = rank_of(s);
        Square ahead = make_square(f, r + dir);
        if (is_ok(ahead) && pos.empty(ahead)) {
            if (rank_of(ahead) == promo_rank) {
                for (int i = 0; i < 4; ++i) out.push_back(make_move(s, ahead, PROMO_N + i));
            } else {
                out.push_back(make_move(s, ahead, QUIET));
                if (r == start_rank) {
                    Square ahead2 = make_square(f, r + 2 * dir);
                    if (is_ok(ahead2) && pos.empty(ahead2)) out.push_back(make_move(s, ahead2, DOUBLE_PUSH));
                }
            }
        }
        Bitboard caps = bb::pawn_attacks[us][s] & enemy_bb;
        while (caps) {
            Square to = bb::pop_lsb(caps);
            if (rank_of(to) == promo_rank) {
                for (int i = 0; i < 4; ++i) out.push_back(make_move(s, to, PROMO_CAPTURE_N + i));
            } else {
                out.push_back(make_move(s, to, CAPTURE));
            }
        }
        Square ep = pos.ep_square();
        if (ep != NO_SQUARE) {
            int ef = file_of(ep);
            int er = rank_of(ep);
            if (er == r + dir && (ef == f - 1 || ef == f + 1)) {
                Square cap_sq = make_square(ef, r);
                Piece cap = pos.piece_on(cap_sq);
                if (is_ok(cap) && color_of(cap) == them && type_of(cap) == PAWN) {
                    out.push_back(make_move(s, ep, EP_CAPTURE));
                }
            }
        }
    }
}

void generate_piece_moves(Square s, PieceType pt, Bitboard own, Bitboard occupied, std::vector<Move>& out) {
    Bitboard targets;
    switch (pt) {
        case KNIGHT: targets = bb::knight_attacks[s]; break;
        case BISHOP: targets = bb::bishop_attacks(s, occupied); break;
        case ROOK: targets = bb::rook_attacks(s, occupied); break;
        case QUEEN: targets = bb::queen_attacks(s, occupied); break;
        default: return;
    }
    targets &= ~own;
    append_moves(s, targets, occupied, out);
}

void generate_king_moves(const Position& pos, Color us, Bitboard own, Bitboard occupied, std::vector<Move>& out) {
    Square s = pos.king_sq(us);
    Bitboard targets = bb::king_attacks[s] & ~own;
    append_moves(s, targets, occupied, out);

    int cr = pos.castling_rights();
    if (pos.in_check()) return;
    int rank = (us == WHITE) ? 0 : 7;
    Square e = make_square(4, rank);
    if (s != e) return;
    Color them = Color(us ^ 1);
    auto attacked = [&](Square sq) { return pos.square_attacked(sq, them, occupied); };

    if ((cr & (us == WHITE ? W_OO : B_OO)) &&
        pos.piece_on(make_square(7, rank)) == make_piece(us, ROOK) &&
        pos.empty(make_square(5, rank)) && pos.empty(make_square(6, rank)) &&
        !attacked(make_square(5, rank)) && !attacked(make_square(6, rank))) {
        out.push_back(make_move(e, make_square(6, rank), KING_CASTLE));
    }
    if ((cr & (us == WHITE ? W_OOO : B_OOO)) &&
        pos.piece_on(make_square(0, rank)) == make_piece(us, ROOK) &&
        pos.empty(make_square(1, rank)) && pos.empty(make_square(2, rank)) && pos.empty(make_square(3, rank)) &&
        !attacked(make_square(3, rank)) && !attacked(make_square(2, rank))) {
        out.push_back(make_move(e, make_square(2, rank), QUEEN_CASTLE));
    }
}

}  // namespace

void generate_pseudo_legal_moves(const Position& pos, std::vector<Move>& out) {
    Color us = pos.side_to_move();
    Bitboard own = pos.pieces(us);
    Bitboard occupied = pos.occupied();

    generate_pawn_moves(pos, out);

    Bitboard knights = pos.pieces(us, KNIGHT);
    while (knights) {
        Square s = bb::pop_lsb(knights);
        generate_piece_moves(s, KNIGHT, own, occupied, out);
    }
    Bitboard bishops = pos.pieces(us, BISHOP);
    while (bishops) {
        Square s = bb::pop_lsb(bishops);
        generate_piece_moves(s, BISHOP, own, occupied, out);
    }
    Bitboard rooks = pos.pieces(us, ROOK);
    while (rooks) {
        Square s = bb::pop_lsb(rooks);
        generate_piece_moves(s, ROOK, own, occupied, out);
    }
    Bitboard queens = pos.pieces(us, QUEEN);
    while (queens) {
        Square s = bb::pop_lsb(queens);
        generate_piece_moves(s, QUEEN, own, occupied, out);
    }

    generate_king_moves(pos, us, own, occupied, out);
}

void generate_legal_moves(Position& pos, std::vector<Move>& out) {
    std::vector<Move> pseudo;
    generate_pseudo_legal_moves(pos, pseudo);
    for (Move m : pseudo) {
        if (pos.make_move(m)) {
            out.push_back(m);
            pos.unmake_move(m);
        }
    }
}

void generate_legal_moves(const Position& pos, std::vector<Move>& out) {
    Position copy = pos;
    generate_legal_moves(copy, out);
}

}  // namespace shahmat
