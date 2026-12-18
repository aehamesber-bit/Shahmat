#include "shahmat.h"

namespace shahmat {
namespace bb {

Bitboard pawn_attacks[COLOR_NB][64];
Bitboard knight_attacks[64];
Bitboard king_attacks[64];
Bitboard between[64][64];
Bitboard line[64][64];

namespace {

constexpr int DIRS[8][2] = {{0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}};
// N, NE, E, SE, S, SW, W, NW — N/NE/E/NW raise the square index (NW is +7, not -7)
constexpr bool POSITIVE[8] = {true, true, true, false, false, false, false, true};

Bitboard RAYS[8][64];

Bitboard ray_from(Square s, int df, int dr) {
    Bitboard b = 0;
    int f = file_of(s) + df, r = rank_of(s) + dr;
    while (f >= 0 && f < 8 && r >= 0 && r < 8) {
        b |= square_bb(make_square(f, r));
        f += df;
        r += dr;
    }
    return b;
}

Bitboard ray_attacks(int dir, Square s, Bitboard occ) {
    Bitboard ray = RAYS[dir][s];
    Bitboard blockers = ray & occ;
    if (blockers) {
        Square b = POSITIVE[dir] ? Square(lsb(blockers)) : Square(msb(blockers));
        ray ^= RAYS[dir][b];
    }
    return ray;
}

}  // namespace

void init() {
    for (int d = 0; d < 8; ++d)
        for (int s = 0; s < 64; ++s) RAYS[d][s] = ray_from(Square(s), DIRS[d][0], DIRS[d][1]);

    for (int s = 0; s < 64; ++s) {
        Bitboard b = 0;
        for (int d = 0; d < 8; ++d) {
            const int nf = file_of(s) + DIRS[d][0], nr = rank_of(s) + DIRS[d][1];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) b |= square_bb(make_square(nf, nr));
        }
        king_attacks[s] = b;

        // knight
        Bitboard n = 0;
        const int f = file_of(s), r = rank_of(s);
        const int df[8] = {1, 2, 2, 1, -1, -2, -2, -1};
        const int dr[8] = {2, 1, -1, -2, -2, -1, 1, 2};
        for (int i = 0; i < 8; ++i) {
            int nf = f + df[i], nr = r + dr[i];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) n |= square_bb(make_square(nf, nr));
        }
        knight_attacks[s] = n;

        // pawns
        pawn_attacks[WHITE][s] = 0;
        pawn_attacks[BLACK][s] = 0;
        if (r < 7) {
            if (f > 0) pawn_attacks[WHITE][s] |= square_bb(make_square(f - 1, r + 1));
            if (f < 7) pawn_attacks[WHITE][s] |= square_bb(make_square(f + 1, r + 1));
        }
        if (r > 0) {
            if (f > 0) pawn_attacks[BLACK][s] |= square_bb(make_square(f - 1, r - 1));
            if (f < 7) pawn_attacks[BLACK][s] |= square_bb(make_square(f + 1, r - 1));
        }
    }

    for (int a = 0; a < 64; ++a) {
        for (int b = 0; b < 64; ++b) {
            between[a][b] = 0;
            line[a][b] = 0;
            if (a == b) continue;
            const int fa = file_of(a), ra = rank_of(a), fb = file_of(b), rb = rank_of(b);
            const int df = fb - fa, dr = rb - ra;
            if (df == 0 || dr == 0 || df == dr || df == -dr) {
                const int step_f = (df > 0) - (df < 0);
                const int step_r = (dr > 0) - (dr < 0);
                int f = fa + step_f, r = ra + step_r;
                Bitboard mid = 0;
                while (make_square(f, r) != b) {
                    mid |= square_bb(make_square(f, r));
                    f += step_f;
                    r += step_r;
                }
                between[a][b] = mid;
                Bitboard ln = 0;
                int lf = fa, lr = ra;
                while (lf >= 0 && lf < 8 && lr >= 0 && lr < 8) {
                    ln |= square_bb(make_square(lf, lr));
                    lf -= step_f;
                    lr -= step_r;
                }
                lf = fa + step_f;
                lr = ra + step_r;
                while (lf >= 0 && lf < 8 && lr >= 0 && lr < 8) {
                    ln |= square_bb(make_square(lf, lr));
                    lf += step_f;
                    lr += step_r;
                }
                line[a][b] = ln;
            }
        }
    }
}

Bitboard bishop_attacks(Square s, Bitboard occ) {
    return ray_attacks(1, s, occ) | ray_attacks(3, s, occ) | ray_attacks(5, s, occ) | ray_attacks(7, s, occ);
}

Bitboard rook_attacks(Square s, Bitboard occ) {
    return ray_attacks(0, s, occ) | ray_attacks(2, s, occ) | ray_attacks(4, s, occ) | ray_attacks(6, s, occ);
}

Bitboard attacks_bb(PieceType pt, Square s, Bitboard occ) {
    switch (pt) {
        case PAWN: return pawn_attacks[WHITE][s] | pawn_attacks[BLACK][s];
        case KNIGHT: return knight_attacks[s];
        case BISHOP: return bishop_attacks(s, occ);
        case ROOK: return rook_attacks(s, occ);
        case QUEEN: return queen_attacks(s, occ);
        case KING: return king_attacks[s];
        default: return 0;
    }
}

}  // namespace bb

std::string square_name(Square s) {
    if (!is_ok(s)) return "-";
    std::string out(2, ' ');
    out[0] = char('a' + file_of(s));
    out[1] = char('1' + rank_of(s));
    return out;
}

Square parse_square(const std::string& s) {
    if (s.size() < 2) return NO_SQUARE;
    int f = s[0] - 'a', r = s[1] - '1';
    if (f < 0 || f > 7 || r < 0 || r > 7) return NO_SQUARE;
    return make_square(f, r);
}

std::string move_to_uci(Move m) {
    if (m == 0) return "0000";
    std::string out = square_name(from_sq(m)) + square_name(to_sq(m));
    if (is_promotion(m)) {
        const char* p = "nbrq";
        out += p[move_flags(m) & 3];
    }
    return out;
}

Move parse_move(const std::string& s, const std::vector<Move>& legal) {
    for (Move m : legal)
        if (move_to_uci(m) == s) return m;
    return 0;
}

}  // namespace shahmat
