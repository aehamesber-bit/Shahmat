#include "search.h"

#include "nnue.h"

namespace shahmat {

namespace {

// Piece-square tables are written from White's side with rank 8 on the first row,
// so a white piece maps to (7 - rank) * 8 + file and a black piece to rank * 8 + file.
constexpr int PAWN_PST[64] = {
      0,   0,   0,   0,   0,   0,   0,   0,
     50,  50,  50,  50,  50,  50,  50,  50,
     10,  10,  20,  30,  30,  20,  10,  10,
      5,   5,  10,  25,  25,  10,   5,   5,
      0,   0,   0,  20,  20,   0,   0,   0,
      5,  -5, -10,   0,   0, -10,  -5,   5,
      5,  10,  10, -20, -20,  10,  10,   5,
      0,   0,   0,   0,   0,   0,   0,   0,
};

constexpr int KNIGHT_PST[64] = {
    -50, -40, -30, -30, -30, -30, -40, -50,
    -40, -20,   0,   0,   0,   0, -20, -40,
    -30,   0,  10,  15,  15,  10,   0, -30,
    -30,   5,  15,  20,  20,  15,   5, -30,
    -30,   0,  15,  20,  20,  15,   0, -30,
    -30,   5,  10,  15,  15,  10,   5, -30,
    -40, -20,   0,   5,   5,   0, -20, -40,
    -50, -40, -30, -30, -30, -30, -40, -50,
};

constexpr int BISHOP_PST[64] = {
    -20, -10, -10, -10, -10, -10, -10, -20,
    -10,   0,   0,   0,   0,   0,   0, -10,
    -10,   0,   5,  10,  10,   5,   0, -10,
    -10,   5,   5,  10,  10,   5,   5, -10,
    -10,   0,  10,  10,  10,  10,   0, -10,
    -10,  10,  10,  10,  10,  10,  10, -10,
    -10,   5,   0,   0,   0,   0,   5, -10,
    -20, -10, -10, -10, -10, -10, -10, -20,
};

constexpr int ROOK_PST[64] = {
      0,   0,   0,   0,   0,   0,   0,   0,
      5,  10,  10,  10,  10,  10,  10,   5,
     -5,   0,   0,   0,   0,   0,   0,  -5,
     -5,   0,   0,   0,   0,   0,   0,  -5,
     -5,   0,   0,   0,   0,   0,   0,  -5,
     -5,   0,   0,   0,   0,   0,   0,  -5,
     -5,   0,   0,   0,   0,   0,   0,  -5,
      0,   0,   0,   5,   5,   0,   0,   0,
};

constexpr int QUEEN_PST[64] = {
    -20, -10, -10,  -5,  -5, -10, -10, -20,
    -10,   0,   0,   0,   0,   0,   0, -10,
    -10,   0,   5,   5,   5,   5,   0, -10,
     -5,   0,   5,   5,   5,   5,   0,  -5,
      0,   0,   5,   5,   5,   5,   0,  -5,
    -10,   5,   5,   5,   5,   5,   0, -10,
    -10,   0,   5,   0,   0,   0,   0, -10,
    -20, -10, -10,  -5,  -5, -10, -10, -20,
};

constexpr int KING_MG_PST[64] = {
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -20, -30, -30, -40, -40, -30, -30, -20,
    -10, -20, -20, -20, -20, -20, -20, -10,
     20,  20,   0,   0,   0,   0,  20,  20,
     20,  30,  10,   0,   0,  10,  30,  20,
};

constexpr int KING_EG_PST[64] = {
    -50, -40, -30, -20, -20, -30, -40, -50,
    -30, -20, -10,   0,   0, -10, -20, -30,
    -30, -10,  20,  30,  30,  20, -10, -30,
    -30, -10,  30,  40,  40,  30, -10, -30,
    -30, -10,  30,  40,  40,  30, -10, -30,
    -30, -10,  20,  30,  30,  20, -10, -30,
    -30, -30,   0,   0,   0,   0, -30, -30,
    -50, -30, -30, -30, -30, -30, -30, -50,
};

constexpr int MG_VALUE[PIECE_TYPE_NB] = {100, 320, 330, 500, 900, 0};
constexpr int EG_VALUE[PIECE_TYPE_NB] = {120, 300, 320, 530, 950, 0};

constexpr int MOBILITY[PIECE_TYPE_NB] = {0, 4, 3, 2, 1, 0};
constexpr int MAX_MOBILITY[PIECE_TYPE_NB] = {0, 8, 13, 14, 27, 0};

// Phase weights: 24 is the opening, 0 is a bare king endgame.
constexpr int PHASE_WEIGHT[PIECE_TYPE_NB] = {0, 1, 1, 2, 4, 0};
constexpr int MAX_PHASE = 24;

constexpr int BISHOP_PAIR_MG = 25;
constexpr int BISHOP_PAIR_EG = 45;
constexpr int DOUBLED_PAWN = 12;
constexpr int ISOLATED_PAWN = 14;
constexpr int PASSED_PER_STEP = 8;  // squared by advance distance
constexpr int SHIELD_PAWN = 10;

int pst_index(Color us, Square s) {
    const int f = file_of(s);
    const int r = rank_of(s);
    return (us == WHITE) ? (7 - r) * 8 + f : r * 8 + f;
}

int relative_rank(Color us, Square s) { return (us == WHITE) ? rank_of(s) : 7 - rank_of(s); }

bool is_passed(const Position& pos, Color us, Square s) {
    const Bitboard enemy_pawns = pos.pieces(Color(us ^ 1), PAWN);
    const int f = file_of(s);
    const int r = rank_of(s);
    Bitboard front = 0;
    for (int rr = (us == WHITE ? r + 1 : 0); rr < (us == WHITE ? 8 : r); ++rr) front |= rank_bb(rr);
    Bitboard span = file_bb(f);
    if (f > 0) span |= file_bb(f - 1);
    if (f < 7) span |= file_bb(f + 1);
    return !(enemy_pawns & front & span);
}

// Score from White's point of view, split by game phase.
struct SplitScore {
    int mg = 0;
    int eg = 0;
};

SplitScore evaluate_side(const Position& pos, Color us, int phase) {
    SplitScore out;
    const Bitboard occ = pos.occupied();
    const Bitboard own_pawns = pos.pieces(us, PAWN);
    const int sign = (us == WHITE) ? 1 : -1;

    for (int pt = PAWN; pt <= KING; ++pt) {
        const PieceType type = PieceType(pt);
        Bitboard pieces = pos.pieces(us, type);
        while (pieces) {
            const Square s = bb::pop_lsb(pieces);
            const int idx = pst_index(us, s);
            int pst = 0;
            switch (type) {
                case PAWN: pst = PAWN_PST[idx]; break;
                case KNIGHT: pst = KNIGHT_PST[idx]; break;
                case BISHOP: pst = BISHOP_PST[idx]; break;
                case ROOK: pst = ROOK_PST[idx]; break;
                case QUEEN: pst = QUEEN_PST[idx]; break;
                default: break;
            }
            if (type == KING) {
                pst = (KING_MG_PST[idx] * phase + KING_EG_PST[idx] * (MAX_PHASE - phase)) / MAX_PHASE;
            }
            out.mg += sign * (MG_VALUE[type] + pst);
            out.eg += sign * (EG_VALUE[type] + pst);

            if (pt != PAWN && pt != KING) {
                Bitboard attacks = 0;
                switch (type) {
                    case KNIGHT: attacks = bb::knight_attacks[s]; break;
                    case BISHOP: attacks = bb::bishop_attacks(s, occ); break;
                    case ROOK: attacks = bb::rook_attacks(s, occ); break;
                    case QUEEN: attacks = bb::queen_attacks(s, occ); break;
                    default: break;
                }
                const int squares = bb::popcount(attacks & ~pos.pieces(us) & ~own_pawns);
                const int capped = squares < MAX_MOBILITY[type] ? squares : MAX_MOBILITY[type];
                out.mg += sign * capped * MOBILITY[type];
                out.eg += sign * capped * MOBILITY[type];
            }
        }
    }

    if (bb::popcount(pos.pieces(us, BISHOP)) >= 2) {
        out.mg += sign * BISHOP_PAIR_MG;
        out.eg += sign * BISHOP_PAIR_EG;
    }

    // Pawn structure: doubled, isolated, passed.
    for (int f = 0; f < 8; ++f) {
        const int count = bb::popcount(own_pawns & file_bb(f));
        if (count > 1) {
            out.mg -= sign * DOUBLED_PAWN * (count - 1);
            out.eg -= sign * DOUBLED_PAWN * (count - 1);
        }
        if (count == 0) continue;
        Bitboard neighbours = 0;
        if (f > 0) neighbours |= file_bb(f - 1);
        if (f < 7) neighbours |= file_bb(f + 1);
        if (!(own_pawns & neighbours)) {
            out.mg -= sign * ISOLATED_PAWN * count;
            out.eg -= sign * ISOLATED_PAWN * count;
        }
    }
    Bitboard pawns = own_pawns;
    while (pawns) {
        const Square s = bb::pop_lsb(pawns);
        if (!is_passed(pos, us, s)) continue;
        const int advance = relative_rank(us, s) - 1;
        if (advance <= 0) continue;
        const int bonus = advance * advance * PASSED_PER_STEP;
        out.mg += sign * bonus;
        out.eg += sign * bonus * 2;
    }

    // King safety: friendly pawns on the three files around the king.
    const Square king = pos.king_sq(us);
    if (king != NO_SQUARE) {
        const int kf = file_of(king);
        Bitboard shield_files = file_bb(kf);
        if (kf > 0) shield_files |= file_bb(kf - 1);
        if (kf < 7) shield_files |= file_bb(kf + 1);
        const int r = rank_of(king);
        const int dir = (us == WHITE) ? 1 : -1;
        Bitboard zone = 0;
        for (int step = 1; step <= 2; ++step) {
            const int rr = r + dir * step;
            if (rr >= 0 && rr < 8) zone |= rank_bb(rr);
        }
        const int shield = bb::popcount(own_pawns & shield_files & zone);
        out.mg += sign * shield * SHIELD_PAWN;
    }

    return out;
}

}  // namespace

// Tapered evaluation: material, piece squares, mobility, pawn structure, king safety.
int evaluate_handcrafted(const Position& pos) {
    int phase = 0;
    for (int pt = KNIGHT; pt <= QUEEN; ++pt)
        phase += PHASE_WEIGHT[pt] * (bb::popcount(pos.pieces(WHITE, PieceType(pt))) +
                                     bb::popcount(pos.pieces(BLACK, PieceType(pt))));
    if (phase > MAX_PHASE) phase = MAX_PHASE;

    const SplitScore white = evaluate_side(pos, WHITE, phase);
    const SplitScore black = evaluate_side(pos, BLACK, phase);

    // evaluate_side already signed its terms, so the two halves add up.
    const int mg = white.mg + black.mg;
    const int eg = white.eg + black.eg;
    const int score = (mg * phase + eg * (MAX_PHASE - phase)) / MAX_PHASE;
    return (pos.side_to_move() == WHITE) ? score : -score;
}

namespace {


bool g_use_nnue = true;

}  // namespace

bool load_nnue(const std::string& path) { return nnue().load(path); }
void set_use_nnue(bool enabled) { g_use_nnue = enabled; }
bool nnue_enabled() { return g_use_nnue; }
bool nnue_loaded() { return nnue().loaded(); }
const char* nnue_description() { return nnue().description().c_str(); }
const char* nnue_architecture() { return nnue().architecture(); }
int nnue_orientation_mask() { return nnue().orientation_mask(); }

int evaluate_with(const Position& pos, const Accumulator& acc) {
    if (g_use_nnue && nnue().loaded()) return nnue().evaluate(pos, acc);
    return evaluate(pos);
}

int evaluate(const Position& pos) {
    if (g_use_nnue && nnue().loaded()) return nnue().evaluate(pos);
    return evaluate_handcrafted(pos);
}

}  // namespace shahmat
