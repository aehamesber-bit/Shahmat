#include <algorithm>
#include <cstring>
#include <sstream>

#include "shahmat.h"

namespace shahmat {

namespace {

uint64_t Z_PIECE[PIECE_NB][64];
uint64_t Z_SIDE;
uint64_t Z_CASTLE[16];
uint64_t Z_EP[8];
bool zobrist_ready = false;

// SplitMix64 — deterministic, dependency-free key generation.
uint64_t splitmix64(uint64_t& x) {
    uint64_t z = (x += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

void init_zobrist() {
    if (zobrist_ready) return;
    uint64_t seed = 0x5A17A17ULL;
    for (int p = 0; p < PIECE_NB; ++p)
        for (int s = 0; s < 64; ++s) Z_PIECE[p][s] = splitmix64(seed);
    Z_SIDE = splitmix64(seed);
    for (int i = 0; i < 16; ++i) Z_CASTLE[i] = splitmix64(seed);
    for (int i = 0; i < 8; ++i) Z_EP[i] = splitmix64(seed);
    zobrist_ready = true;
}

int castling_mask[64];
bool tables_ready = false;

void init_tables() {
    if (tables_ready) return;
    bb::init();
    init_zobrist();
    for (int s = 0; s < 64; ++s) castling_mask[s] = 0xF;
    castling_mask[0] = ~W_OOO & 0xF;
    castling_mask[4] = ~(W_OO | W_OOO) & 0xF;
    castling_mask[7] = ~W_OO & 0xF;
    castling_mask[56] = ~B_OOO & 0xF;
    castling_mask[60] = ~(B_OO | B_OOO) & 0xF;
    castling_mask[63] = ~B_OO & 0xF;
    tables_ready = true;
}

Piece piece_from_char(char c) {
    switch (c) {
        case 'P': return W_PAWN;
        case 'N': return W_KNIGHT;
        case 'B': return W_BISHOP;
        case 'R': return W_ROOK;
        case 'Q': return W_QUEEN;
        case 'K': return W_KING;
        case 'p': return B_PAWN;
        case 'n': return B_KNIGHT;
        case 'b': return B_BISHOP;
        case 'r': return B_ROOK;
        case 'q': return B_QUEEN;
        case 'k': return B_KING;
        default: return EMPTY;
    }
}

char char_from_piece(Piece p) {
    const char* tbl = "PNBRQKpnbrqk";
    return (p >= W_PAWN && p <= B_KING) ? tbl[int(p)] : '.';
}

bool ep_is_capturable(const Position& pos, Color side, Square ep) {
    if (!is_ok(ep) || !pos.empty(ep)) return false;
    const Square captured = make_square(file_of(ep), rank_of(ep) + (side == WHITE ? -1 : 1));
    if (!is_ok(captured) || pos.piece_on(captured) != make_piece(Color(side ^ 1), PAWN)) return false;

    const Square king = pos.king_sq(side);
    if (!is_ok(king)) return false;
    Bitboard candidates = bb::pawn_attacks[Color(side ^ 1)][ep] & pos.pieces(side, PAWN);
    while (candidates) {
        const Square from = bb::pop_lsb(candidates);
        Bitboard occ = pos.occupied() & ~square_bb(from) & ~square_bb(captured);
        occ |= square_bb(ep);
        const Bitboard attackers =
            pos.attackers_to(king, occ) & pos.pieces(Color(side ^ 1)) & ~square_bb(captured);
        if (!attackers) return true;
    }
    return false;
}

}  // namespace

uint64_t zobrist_piece(Piece p, Square s) {
    init_tables();
    return Z_PIECE[p][s];
}

Position::Position() { set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"); }

Position::Position(const Position& o) : side_(o.side_), ply_(o.ply_) {
    std::memcpy(board_, o.board_, sizeof(board_));
    std::memcpy(by_type_, o.by_type_, sizeof(by_type_));
    std::memcpy(by_color_, o.by_color_, sizeof(by_color_));
    std::memcpy(states_, o.states_, sizeof(states_));
    st_ = states_ + (o.st_ - o.states_);
}

Position& Position::operator=(const Position& o) {
    if (this == &o) return *this;
    std::memcpy(board_, o.board_, sizeof(board_));
    std::memcpy(by_type_, o.by_type_, sizeof(by_type_));
    std::memcpy(by_color_, o.by_color_, sizeof(by_color_));
    std::memcpy(states_, o.states_, sizeof(states_));
    side_ = o.side_;
    ply_ = o.ply_;
    st_ = states_ + (o.st_ - o.states_);
    return *this;
}

void Position::put_piece(Piece p, Square s) {
    board_[s] = p;
    by_type_[type_of(p)] |= square_bb(s);
    by_color_[color_of(p)] |= square_bb(s);
}

void Position::remove_piece(Square s) {
    Piece p = board_[s];
    by_type_[type_of(p)] &= ~square_bb(s);
    by_color_[color_of(p)] &= ~square_bb(s);
    board_[s] = EMPTY;
}

void Position::move_piece(Square from, Square to) {
    Piece p = board_[from];
    Bitboard from_to = square_bb(from) | square_bb(to);
    by_type_[type_of(p)] ^= from_to;
    by_color_[color_of(p)] ^= from_to;
    board_[to] = p;
    board_[from] = EMPTY;
}

void Position::set_fen(const std::string& fen) {
    init_tables();
    std::fill(std::begin(board_), std::end(board_), EMPTY);
    for (int i = 0; i < PIECE_TYPE_NB; ++i) by_type_[i] = 0;
    by_color_[WHITE] = by_color_[BLACK] = 0;

    std::istringstream ss(fen);
    std::string placement, side, castling, ep;
    int halfmove = 0, fullmove = 1;
    ss >> placement >> side >> castling >> ep;
    ss >> halfmove >> fullmove;

    int rank = 7, file = 0;
    for (char c : placement) {
        if (c == '/') {
            --rank;
            file = 0;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
        } else {
            Piece p = piece_from_char(c);
            if (p != EMPTY && rank >= 0 && file < 8) put_piece(p, make_square(file, rank));
            ++file;
        }
    }

    side_ = (side == "b") ? BLACK : WHITE;

    int cr = 0;
    if (castling.find('K') != std::string::npos) cr |= W_OO;
    if (castling.find('Q') != std::string::npos) cr |= W_OOO;
    if (castling.find('k') != std::string::npos) cr |= B_OO;
    if (castling.find('q') != std::string::npos) cr |= B_OOO;

    Square ep_sq = NO_SQUARE;
    if (ep != "-" && ep.size() >= 2) ep_sq = parse_square(ep);

    st_ = states_;
    std::memset(st_, 0, sizeof(StateInfo));
    st_->castling = cr;
    st_->ep = ep_sq;
    st_->halfmove = halfmove;
    st_->fullmove = fullmove > 0 ? fullmove : 1;
    st_->captured = EMPTY;
    st_->null_move = false;
    st_->king_sq[WHITE] = NO_SQUARE;
    st_->king_sq[BLACK] = NO_SQUARE;
    for (int s = 0; s < 64; ++s) {
        if (board_[s] == W_KING) st_->king_sq[WHITE] = s;
        if (board_[s] == B_KING) st_->king_sq[BLACK] = s;
    }
    ply_ = 0;

    uint64_t k = 0;
    for (int s = 0; s < 64; ++s)
        if (board_[s] != EMPTY) k ^= Z_PIECE[board_[s]][s];
    if (side_ == BLACK) k ^= Z_SIDE;
    k ^= Z_CASTLE[cr & 0xF];
    if (ep_is_capturable(*this, side_, ep_sq)) k ^= Z_EP[file_of(ep_sq)];
    st_->key = k;

    update_checkers();
}

std::string Position::fen() const {
    std::string out;
    for (int r = 7; r >= 0; --r) {
        int empty = 0;
        for (int f = 0; f < 8; ++f) {
            Piece p = board_[make_square(f, r)];
            if (p == EMPTY) {
                ++empty;
            } else {
                if (empty) {
                    out += char('0' + empty);
                    empty = 0;
                }
                out += char_from_piece(p);
            }
        }
        if (empty) out += char('0' + empty);
        if (r) out += '/';
    }
    out += (side_ == WHITE) ? " w " : " b ";

    std::string cr;
    if (st_->castling & W_OO) cr += 'K';
    if (st_->castling & W_OOO) cr += 'Q';
    if (st_->castling & B_OO) cr += 'k';
    if (st_->castling & B_OOO) cr += 'q';
    out += cr.empty() ? "-" : cr;
    out += ' ';
    out += (st_->ep == NO_SQUARE) ? "-" : square_name(st_->ep);
    out += ' ';
    out += std::to_string(st_->halfmove);
    out += ' ';
    out += std::to_string(st_->fullmove);
    return out;
}

Bitboard Position::attackers_to(Square s, Bitboard occ) const {
    return (bb::pawn_attacks[BLACK][s] & pieces(WHITE, PAWN)) |
           (bb::pawn_attacks[WHITE][s] & pieces(BLACK, PAWN)) |
           (bb::knight_attacks[s] & pieces(KNIGHT)) | (bb::king_attacks[s] & pieces(KING)) |
           (bb::bishop_attacks(s, occ) & (pieces(BISHOP) | pieces(QUEEN))) |
           (bb::rook_attacks(s, occ) & (pieces(ROOK) | pieces(QUEEN)));
}

bool Position::square_attacked(Square s, Color by, Bitboard occ) const {
    if (bb::pawn_attacks[Color(by ^ 1)][s] & pieces(by, PAWN)) return true;
    if (bb::knight_attacks[s] & pieces(by, KNIGHT)) return true;
    if (bb::king_attacks[s] & pieces(by, KING)) return true;
    if (bb::bishop_attacks(s, occ) & (pieces(by, BISHOP) | pieces(by, QUEEN))) return true;
    if (bb::rook_attacks(s, occ) & (pieces(by, ROOK) | pieces(by, QUEEN))) return true;
    return false;
}

void Position::update_checkers() {
    Square k = st_->king_sq[side_];
    st_->checkers = (k == NO_SQUARE) ? 0 : (attackers_to(k, occupied()) & pieces(Color(side_ ^ 1)));
}

bool Position::has_non_pawn_material(Color c) const {
    return (pieces(c) & ~(pieces(c, PAWN) | pieces(c, KING))) != 0;
}

bool Position::is_draw() const {
    if (st_->halfmove >= 100) return true;
    const int w = bb::popcount(pieces(WHITE)), b = bb::popcount(pieces(BLACK));
    if (w == 1 && b == 1) return true;  // bare kings
    // K+N or K+B vs K
    if (w == 2 && b == 1 && (pieces(WHITE, KNIGHT) | pieces(WHITE, BISHOP))) return true;
    if (b == 2 && w == 1 && (pieces(BLACK, KNIGHT) | pieces(BLACK, BISHOP))) return true;

    // A threefold repetition needs the same side to move, pieces, castling rights, and
    // en-passant state. Only reversible moves can lead back to the same position, so the
    // halfmove clock bounds the scan. A null move is search-only and breaks real history.
    int occurrences = 1;
    const int available = int(st_ - states_);
    const int scan_limit = std::min(std::max(st_->halfmove, 0), available);
    for (int distance = 1; distance <= scan_limit; ++distance) {
        const StateInfo* transition = st_ - distance + 1;
        const StateInfo* prior = st_ - distance;
        if (transition->null_move || prior->null_move) break;
        if ((distance & 1) == 0 && prior->key == st_->key && ++occurrences >= 3) return true;
    }
    return false;
}

bool Position::is_legal(Move m) const {
    if (m == 0) return false;
    Position copy = *this;
    return copy.make_move(m);
}

// The state array is a fixed-size history. Search never goes deep enough to fill it, but
// replaying a long UCI game does; collapsing the history is safe because nothing in the
// engine looks further back than the current state.
StateInfo* Position::push_state() {
    if (st_ + 1 >= states_ + kMaxStates) {
        states_[0] = *st_;
        st_ = states_;
    }
    StateInfo* st = st_ + 1;
    *st = *st_;
    st->captured = EMPTY;
    st->ep = NO_SQUARE;
    st->null_move = false;
    return st;
}

void Position::apply(Move m) {
    const Square from = from_sq(m), to = to_sq(m);
    const int flags = move_flags(m);
    const Color us = side_, them = Color(us ^ 1);
    const Piece moving = board_[from];

    StateInfo* prev = st_;
    StateInfo* st = push_state();

    uint64_t k = prev->key;
    k ^= Z_CASTLE[prev->castling & 0xF];
    if (ep_is_capturable(*this, us, prev->ep)) k ^= Z_EP[file_of(prev->ep)];

    Square cap_sq = NO_SQUARE;
    if (flags == EP_CAPTURE) {
        cap_sq = make_square(file_of(to), rank_of(from));
    } else if (is_capture(m)) {
        cap_sq = to;
    }
    if (cap_sq != NO_SQUARE) {
        st->captured = board_[cap_sq];
        k ^= Z_PIECE[st->captured][cap_sq];
        remove_piece(cap_sq);
    }

    k ^= Z_PIECE[moving][from];
    move_piece(from, to);
    k ^= Z_PIECE[moving][to];

    if (is_promotion(m)) {
        remove_piece(to);
        Piece promo = make_piece(us, promo_piece(m));
        put_piece(promo, to);
        k ^= Z_PIECE[promo][to];
    }

    if (flags == KING_CASTLE) {
        Square rf = make_square(7, rank_of(from)), rt = make_square(5, rank_of(from));
        k ^= Z_PIECE[board_[rf]][rf] ^ Z_PIECE[board_[rf]][rt];
        move_piece(rf, rt);
    } else if (flags == QUEEN_CASTLE) {
        Square rf = make_square(0, rank_of(from)), rt = make_square(3, rank_of(from));
        k ^= Z_PIECE[board_[rf]][rf] ^ Z_PIECE[board_[rf]][rt];
        move_piece(rf, rt);
    }

    int cr = prev->castling & castling_mask[from] & castling_mask[to];
    st->castling = cr;

    if (flags == DOUBLE_PUSH) {
        st->ep = make_square(file_of(from), (rank_of(from) + rank_of(to)) / 2);
    }

    st->halfmove = (type_of(moving) == PAWN || st->captured != EMPTY) ? 0 : prev->halfmove + 1;
    st->fullmove = prev->fullmove + (us == BLACK ? 1 : 0);

    if (type_of(moving) == KING) st->king_sq[us] = to;

    side_ = them;
    k ^= Z_SIDE;
    k ^= Z_CASTLE[cr & 0xF];
    if (ep_is_capturable(*this, side_, st->ep)) k ^= Z_EP[file_of(st->ep)];
    st->key = k;

    st_ = st;
    ++ply_;
}

void Position::undo(Move m) {
    const Square from = from_sq(m), to = to_sq(m);
    const int flags = move_flags(m);
    const Color them = side_, us = Color(them ^ 1);
    // captured lives in the state pushed by this move, so read it before popping
    const int captured = st_->captured;

    --ply_;
    st_ = st_ - 1;
    side_ = us;

    if (flags == KING_CASTLE) {
        Square rf = make_square(7, rank_of(from)), rt = make_square(5, rank_of(from));
        move_piece(rt, rf);
    } else if (flags == QUEEN_CASTLE) {
        Square rf = make_square(0, rank_of(from)), rt = make_square(3, rank_of(from));
        move_piece(rt, rf);
    }

    if (is_promotion(m)) {
        remove_piece(to);
        put_piece(make_piece(us, PAWN), from);
    } else {
        move_piece(to, from);
    }

    if (captured != EMPTY) {
        Square cap_sq = (flags == EP_CAPTURE) ? make_square(file_of(to), rank_of(from)) : to;
        put_piece(Piece(captured), cap_sq);
    }

    if (type_of(board_[from]) == KING) st_->king_sq[us] = from;
}

bool Position::make_null() {
    if (st_->checkers) return false;

    StateInfo* st = push_state();
    const StateInfo& prev = *(st - 1);
    st->halfmove = prev.halfmove;  // a search-only null move is not a game ply
    st->fullmove = prev.fullmove;
    st->ep = NO_SQUARE;
    st->null_move = true;
    st->checkers = 0;  // the side that just passed was not in check, so neither is the mover
    st->key = prev.key ^ Z_SIDE;
    if (ep_is_capturable(*this, side_, prev.ep)) st->key ^= Z_EP[file_of(prev.ep)];
    st_ = st;
    side_ = Color(side_ ^ 1);
    ++ply_;
    return true;
}

void Position::unmake_null() {
    --ply_;
    st_ = st_ - 1;
    side_ = Color(side_ ^ 1);
}

bool Position::make_move(Move m) {
    if (m == 0) return false;
    const Color us = side_;
    apply(m);
    if (square_attacked(st_->king_sq[us], Color(us ^ 1), occupied())) {
        undo(m);
        return false;
    }
    update_checkers();
    return true;
}

void Position::unmake_move(Move m) {
    undo(m);
    update_checkers();
}

uint64_t Position::perft(int depth) {
    if (depth == 0) return 1;
    std::vector<Move> moves;
    generate_legal_moves(*this, moves);
    if (depth == 1) return moves.size();
    uint64_t nodes = 0;
    for (Move m : moves) {
        make_move(m);
        nodes += perft(depth - 1);
        unmake_move(m);
    }
    return nodes;
}

}  // namespace shahmat
