// shahmat — core types, board representation, and public interfaces.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace shahmat {

using Bitboard = uint64_t;
using Square = int;
using Move = uint16_t;

constexpr Square NO_SQUARE = 64;

enum Color : int { WHITE = 0, BLACK = 1, COLOR_NB = 2 };
enum PieceType : int { PAWN = 0, KNIGHT, BISHOP, ROOK, QUEEN, KING, PIECE_TYPE_NB = 6 };
enum Piece : int {
    W_PAWN = 0, W_KNIGHT, W_BISHOP, W_ROOK, W_QUEEN, W_KING,
    B_PAWN, B_KNIGHT, B_BISHOP, B_ROOK, B_QUEEN, B_KING,
    EMPTY = 12, PIECE_NB = 13
};

// --- squares -------------------------------------------------------------
constexpr Square make_square(int file, int rank) { return rank * 8 + file; }
constexpr int file_of(Square s) { return s & 7; }
constexpr int rank_of(Square s) { return s >> 3; }
constexpr bool is_ok(Square s) { return s >= 0 && s < 64; }
std::string square_name(Square s);
Square parse_square(const std::string& s);

constexpr Bitboard file_bb(int f) { return 0x0101010101010101ULL << f; }
constexpr Bitboard rank_bb(int r) { return 0xFFULL << (8 * r); }
constexpr Bitboard square_bb(Square s) { return 1ULL << s; }

// --- pieces --------------------------------------------------------------
constexpr Piece make_piece(Color c, PieceType pt) { return Piece(int(c) * 6 + int(pt)); }
constexpr PieceType type_of(Piece p) { return PieceType(int(p) % 6); }
constexpr Color color_of(Piece p) { return Color(int(p) / 6); }
constexpr bool is_ok(Piece p) { return p >= W_PAWN && p <= B_KING; }

// --- moves ---------------------------------------------------------------
// bits 0-5 from, 6-11 to, 12-15 flags
enum MoveFlag : int {
    QUIET = 0,
    DOUBLE_PUSH = 1,
    KING_CASTLE = 2,
    QUEEN_CASTLE = 3,
    CAPTURE = 4,
    EP_CAPTURE = 5,
    PROMO_N = 8, PROMO_B = 9, PROMO_R = 10, PROMO_Q = 11,
    PROMO_CAPTURE_N = 12, PROMO_CAPTURE_B = 13, PROMO_CAPTURE_R = 14, PROMO_CAPTURE_Q = 15
};

constexpr Move make_move(Square from, Square to, int flags = QUIET) {
    return Move((from & 0x3F) | ((to & 0x3F) << 6) | ((flags & 0xF) << 12));
}
constexpr Square from_sq(Move m) { return m & 0x3F; }
constexpr Square to_sq(Move m) { return (m >> 6) & 0x3F; }
constexpr int move_flags(Move m) { return (m >> 12) & 0xF; }
constexpr bool is_capture(Move m) { return (move_flags(m) & CAPTURE) != 0; }
constexpr bool is_promotion(Move m) { return (move_flags(m) & 8) != 0; }
constexpr bool is_ep(Move m) { return move_flags(m) == EP_CAPTURE; }
constexpr bool is_castle(Move m) { return move_flags(m) == KING_CASTLE || move_flags(m) == QUEEN_CASTLE; }
constexpr PieceType promo_piece(Move m) { return PieceType((move_flags(m) & 3) + KNIGHT); }
std::string move_to_uci(Move m);
Move parse_move(const std::string& s, const std::vector<Move>& legal);

// --- scores --------------------------------------------------------------
constexpr int INF = 32000;
constexpr int MATE = 31000;
constexpr int MATE_IN_MAX = MATE - 256;
constexpr int VALUE_DRAW = 0;

// --- NNUE accumulator ----------------------------------------------------
// One 256-wide int16 vector per perspective, indexed by the perspective colour.
struct Accumulator {
    // Wide enough for both supported networks: HalfKP uses 256, HalfKAv2 512.
    int16_t v[2][512];
    int32_t psqt[2][8];  // per-bucket material term, HalfKAv2 only
};

// The features a move changes, captured before the move is played.
struct NnueDelta {
    Color us;
    PieceType moved;
    Square from;
    Square to;
    PieceType captured;   // PIECE_TYPE_NB when nothing is captured
    Square captured_sq;
    PieceType promo;      // PIECE_TYPE_NB when not a promotion
    Square rook_from;     // 64 when the move is not a castle
    Square rook_to;
};

// --- castling rights -----------------------------------------------------
enum CastleRight : int { W_OO = 1, W_OOO = 2, B_OO = 4, B_OOO = 8 };

// --- bitboards -----------------------------------------------------------
namespace bb {
void init();
extern Bitboard pawn_attacks[COLOR_NB][64];
extern Bitboard knight_attacks[64];
extern Bitboard king_attacks[64];
extern Bitboard between[64][64];  // squares strictly between two aligned squares, else 0
extern Bitboard line[64][64];     // full line through two aligned squares, else 0

inline int lsb(Bitboard b) { return __builtin_ctzll(b); }
inline int msb(Bitboard b) { return 63 - __builtin_clzll(b); }
inline int popcount(Bitboard b) { return __builtin_popcountll(b); }
inline Square pop_lsb(Bitboard& b) {
    Square s = lsb(b);
    b &= b - 1;
    return s;
}
inline bool more_than_one(Bitboard b) { return (b & (b - 1)) != 0; }

Bitboard bishop_attacks(Square s, Bitboard occ);
Bitboard rook_attacks(Square s, Bitboard occ);
inline Bitboard queen_attacks(Square s, Bitboard occ) { return bishop_attacks(s, occ) | rook_attacks(s, occ); }
Bitboard attacks_bb(PieceType pt, Square s, Bitboard occ);
}  // namespace bb

// --- position ------------------------------------------------------------
struct StateInfo {
    uint64_t key;
    int castling;
    Square ep;
    int halfmove;
    int fullmove;  // FEN move number (advances after Black's move)
    int captured;  // Piece, or EMPTY
    Square king_sq[COLOR_NB];
    Bitboard checkers;
    bool null_move;  // this state was reached by a search-only null move
};

class Position {
   public:
    Position();
    Position(const Position& other);
    Position& operator=(const Position& other);
    void set_fen(const std::string& fen);
    std::string fen() const;

    Color side_to_move() const { return side_; }
    Square king_sq(Color c) const { return st_->king_sq[c]; }
    int castling_rights() const { return st_->castling; }
    Square ep_square() const { return st_->ep; }
    int halfmove_clock() const { return st_->halfmove; }
    uint64_t key() const { return st_->key; }
    Bitboard checkers() const { return st_->checkers; }
    bool in_check() const { return st_->checkers != 0; }
    bool is_draw() const;
    bool has_non_pawn_material(Color c) const;

    Bitboard pieces(PieceType pt) const { return by_type_[pt]; }
    Bitboard pieces(Color c) const { return by_color_[c]; }
    Bitboard pieces(Color c, PieceType pt) const { return by_color_[c] & by_type_[pt]; }
    Bitboard occupied() const { return by_color_[WHITE] | by_color_[BLACK]; }
    Piece piece_on(Square s) const { return board_[s]; }
    bool empty(Square s) const { return board_[s] == EMPTY; }

    Bitboard attackers_to(Square s, Bitboard occ) const;
    bool square_attacked(Square s, Color by, Bitboard occ) const;

    bool make_move(Move m);   // returns false (and leaves the board untouched) if illegal
    void unmake_move(Move m);

    // Null move: hand the turn over without moving a piece. Refused when in check.
    bool make_null();
    void unmake_null();
    bool is_legal(Move m) const;

    // For tests / perft
    uint64_t perft(int depth);

   private:
    void apply(Move m);
    void undo(Move m);
    void put_piece(Piece p, Square s);
    void remove_piece(Square s);
    void move_piece(Square from, Square to);
    StateInfo* push_state();
    void update_checkers();

    Piece board_[64];
    Bitboard by_type_[PIECE_TYPE_NB];
    Bitboard by_color_[COLOR_NB];
    Color side_;
    static constexpr int kMaxStates = 256;
    StateInfo states_[kMaxStates];
    StateInfo* st_;
    int ply_;
};

uint64_t zobrist_piece(Piece p, Square s);

// --- move generation (implemented in movegen.cpp) ------------------------
// The mutable overload tests moves in-place and always restores the position. The const overload
// preserves its input by testing moves on one private copy.
void generate_legal_moves(Position& pos, std::vector<Move>& out);
void generate_legal_moves(const Position& pos, std::vector<Move>& out);
void generate_pseudo_legal_moves(const Position& pos, std::vector<Move>& out);

}  // namespace shahmat
