#include "search.h"

#include "nnue.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstring>
#include <utility>
#include <vector>

namespace shahmat {

namespace {

constexpr int MAX_PLY = 128;

bool g_use_accumulator = true;
const int PIECE_VALUE[PIECE_TYPE_NB] = {100, 320, 330, 500, 900, 20000};

struct SearchContext {
    Position* pos = nullptr;
    TranspositionTable* tt = nullptr;
    const std::atomic<bool>* external_stop = nullptr;
    long long nodes = 0;
    long long node_limit = 0;
    long long movetime_ms = 0;
    std::chrono::steady_clock::time_point start;
    bool stopped = false;
    Move killers[MAX_PLY][2];
    int history[COLOR_NB][64][64];
    // Incremental NNUE accumulators, one per ply. Kept here rather than in Position so the
    // board stays free of evaluation state.
    std::vector<Accumulator> acc;
    bool use_acc = false;
};

inline uint64_t tt_key(const Position& pos) {
    return TranspositionTable::make_key(pos.key(), pos.halfmove_clock());
}

// Static evaluation of the current position, reusing the accumulator when it is maintained.
inline int eval_at(const SearchContext& ctx, int ply) {
    if (!ctx.use_acc || ply >= int(ctx.acc.size())) return evaluate(*ctx.pos);
    return evaluate_with(*ctx.pos, ctx.acc[ply]);
}

bool time_up(const SearchContext& ctx) {
    if (ctx.movetime_ms <= 0) return false;
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - ctx.start).count();
    return elapsed >= ctx.movetime_ms;
}

bool should_stop(SearchContext& ctx) {
    if (ctx.stopped) return true;
    if (ctx.external_stop && ctx.external_stop->load(std::memory_order_relaxed)) {
        ctx.stopped = true;
        return true;
    }
    if (ctx.node_limit > 0 && ctx.nodes >= ctx.node_limit) {
        ctx.stopped = true;
        return true;
    }
    if ((ctx.nodes & 2047) == 0 && time_up(ctx)) {
        ctx.stopped = true;
        return true;
    }
    return false;
}

int mvv_lva(const Position& pos, Move m) {
    const Square from = from_sq(m);
    const Square to = to_sq(m);
    const Square cap_sq = is_ep(m) ? make_square(file_of(to), rank_of(from)) : to;
    const Piece victim = pos.piece_on(cap_sq);
    const Piece attacker = pos.piece_on(from);
    const int vv = (victim == EMPTY) ? (is_ep(m) ? PIECE_VALUE[PAWN] : 0) : PIECE_VALUE[type_of(victim)];
    const int av = (attacker == EMPTY) ? 0 : PIECE_VALUE[type_of(attacker)];
    return vv * 10 - av / 100;
}

// Value of the remaining exchange on `target`, from `side`'s point of view.
// `target_value` is the value of the piece currently sitting on the target.
int see_exchange(const Position& pos, Bitboard occ, Square target, Color side, int target_value) {
    const Bitboard attackers = pos.attackers_to(target, occ) & pos.pieces(side) & occ;
    if (!attackers) return 0;

    PieceType pt = PIECE_TYPE_NB;
    Square from = NO_SQUARE;
    for (int p = PAWN; p <= KING; ++p) {
        const Bitboard b = attackers & pos.pieces(side, PieceType(p));
        if (b) {
            pt = PieceType(p);
            from = bb::lsb(b);
            break;
        }
    }
    if (from == NO_SQUARE) return 0;

    // A king can capture but can never be recaptured.
    if (pt == KING) return target_value;

    int value = PIECE_VALUE[pt];
    // A pawn capturing onto the last rank promotes; assume a queen.
    if (pt == PAWN && rank_of(target) == (side == WHITE ? 7 : 0))
        value = PIECE_VALUE[QUEEN];

    occ &= ~square_bb(from);
    const int their_gain = see_exchange(pos, occ, target, Color(side ^ 1), value);
    return std::max(0, target_value - their_gain);
}

// Static exchange evaluation for a capture, from the moving side's point of view.
int see(const Position& pos, Move m) {
    if (!is_capture(m)) return 0;
    const Square from = from_sq(m);
    const Square to = to_sq(m);
    const Square cap_sq = is_ep(m) ? make_square(file_of(to), rank_of(from)) : to;
    const Piece victim = pos.piece_on(cap_sq);
    const Piece attacker = pos.piece_on(from);
    if (attacker == EMPTY) return 0;

    int gain = (victim == EMPTY) ? (is_ep(m) ? PIECE_VALUE[PAWN] : 0)
                                 : PIECE_VALUE[type_of(victim)];
    if (is_promotion(m)) gain += PIECE_VALUE[promo_piece(m)] - PIECE_VALUE[PAWN];

    Bitboard occ = pos.occupied();
    occ &= ~square_bb(from);
    if (cap_sq != to) occ &= ~square_bb(cap_sq);
    occ |= square_bb(to);

    const Color them = Color(pos.side_to_move() ^ 1);
    const int attacker_value =
        is_promotion(m) ? PIECE_VALUE[promo_piece(m)] : PIECE_VALUE[type_of(attacker)];

    return gain - see_exchange(pos, occ, to, them, attacker_value);
}

int move_order_score(const SearchContext& ctx, Move m, Move tt_move, int ply) {
    if (m == tt_move) return 2000000;
    if (is_capture(m)) {
        const int s = see(*ctx.pos, m);
        const int score = mvv_lva(*ctx.pos, m);
        // Winning/equal captures before killers, losing captures after quiets.
        return (s >= 0 ? 1000000 : -100000) + s + score;
    }
    if (is_promotion(m)) return 900000 + PIECE_VALUE[promo_piece(m)];
    if (ply >= 0 && ply < MAX_PLY) {
        if (m == ctx.killers[ply][0]) return 800000;
        if (m == ctx.killers[ply][1]) return 790000;
    }
    const Color us = ctx.pos->side_to_move();
    return ctx.history[us][from_sq(m)][to_sq(m)];
}

void order_moves(SearchContext& ctx, std::vector<Move>& moves, Move tt_move, int ply) {
    std::vector<std::pair<int, Move>> scored;
    scored.reserve(moves.size());
    for (Move m : moves) scored.emplace_back(move_order_score(ctx, m, tt_move, ply), m);
    std::stable_sort(scored.begin(), scored.end(),
                     [](const std::pair<int, Move>& a, const std::pair<int, Move>& b) {
                         return a.first > b.first;
                     });
    for (size_t i = 0; i < moves.size(); ++i) moves[i] = scored[i].second;
}

int quiescence(SearchContext& ctx, int alpha, int beta, int ply) {
    if (should_stop(ctx)) return 0;

    ++ctx.nodes;
    if (should_stop(ctx)) return 0;

    Position& pos = *ctx.pos;
    if (ply > 0 && pos.is_draw()) return VALUE_DRAW;
    if (ply >= MAX_PLY) return eval_at(ctx, ply);

    const bool in_check = pos.in_check();
    const int stand_pat = in_check ? -INF : eval_at(ctx, ply);

    if (!in_check) {
        if (stand_pat >= beta) return stand_pat;
        if (stand_pat > alpha) alpha = stand_pat;
    }

    Move tt_move = 0;
    if (ctx.tt) {
        int tt_score = 0;
        if (ctx.tt->probe(tt_key(pos), 0, alpha, beta, ply, tt_score, tt_move)) return tt_score;
    }

    std::vector<Move> moves;
    generate_pseudo_legal_moves(pos, moves);

    std::vector<Move> candidates;
    candidates.reserve(moves.size());
    if (in_check) {
        candidates = moves;  // must evade check
    } else {
        for (Move m : moves) {
            if (!is_capture(m) && !(is_promotion(m) && promo_piece(m) == QUEEN)) continue;
            if (is_capture(m) && see(pos, m) < 0) continue;
            candidates.push_back(m);
        }
    }

    order_moves(ctx, candidates, tt_move, ply);

    int best = in_check ? -INF : stand_pat;
    Move best_move = 0;
    int legal = 0;

    for (Move m : candidates) {
        const NnueDelta delta = ctx.use_acc ? NNUE::make_delta(pos, m) : NnueDelta{};
        if (!pos.make_move(m)) continue;
        if (ctx.use_acc) {
            assert(ply + 1 < int(ctx.acc.size()));
            nnue().update(pos, delta, ctx.acc[ply], ctx.acc[ply + 1]);
        }
        ++legal;

        const int score = -quiescence(ctx, -beta, -alpha, ply + 1);
        pos.unmake_move(m);
        if (ctx.stopped) return 0;

        if (score > best) {
            best = score;
            best_move = m;
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) break;
    }

    if (in_check && legal == 0) return -MATE + ply;

    // Store qsearch result (optional but harmless/useful).
    if (ctx.tt && !ctx.stopped) {
        const uint64_t key = tt_key(pos);
        if (best >= beta)
            ctx.tt->store(key, 0, best, TT_LOWER, best_move, ply);
        else if (best_move != 0)
            ctx.tt->store(key, 0, best, TT_UPPER, best_move, ply);
    }

    return best;
}

int negamax(SearchContext& ctx, int depth, int alpha, int beta, int ply, bool is_pv,
            bool null_allowed) {
    if (should_stop(ctx)) return 0;

    ++ctx.nodes;
    if (should_stop(ctx)) return 0;

    Position& pos = *ctx.pos;
    if (ply > 0 && pos.is_draw()) return VALUE_DRAW;

    const bool in_check = pos.in_check();
    if (in_check && depth < MAX_PLY - ply - 1) ++depth;  // check extension (capped)

    if (depth <= 0) return quiescence(ctx, alpha, beta, ply);

    if (ply >= MAX_PLY) return eval_at(ctx, ply);

    const uint64_t key = tt_key(pos);
    const int original_alpha = alpha;
    Move tt_move = 0;

    if (ctx.tt) {
        int tt_score = 0;
        if (ctx.tt->probe(key, depth, alpha, beta, ply, tt_score, tt_move)) {
            if (!is_pv) return tt_score;
        }
        // probe may have set tt_move even on non-usable bound; try a shallow probe for move only
        if (tt_move == 0) {
            int dummy = 0;
            Move m2 = 0;
            if (ctx.tt->probe(key, 0, -INF, INF, ply, dummy, m2) && m2 != 0) tt_move = m2;
        }
    }

    // Null move pruning: give the opponent a free move and see if the position is
    // still good enough to cut off. Never two nulls in a row.
    const bool pure_pawn_endgame =
        !pos.has_non_pawn_material(WHITE) && !pos.has_non_pawn_material(BLACK);
    if (depth >= 3 && null_allowed && !in_check && beta < MATE_IN_MAX && !pure_pawn_endgame &&
        pos.has_non_pawn_material(pos.side_to_move())) {
        const int R = 2 + depth / 4;
        int null_depth = depth - 1 - R;
        if (null_depth < 0) null_depth = 0;
        if (pos.make_null()) {
            // Nothing moved, so the accumulators carry over unchanged.
            if (ctx.use_acc) ctx.acc[ply + 1] = ctx.acc[ply];
            const int score = -negamax(ctx, null_depth, -beta, -beta + 1, ply + 1, false, false);
            pos.unmake_null();
            if (ctx.stopped) return 0;
            if (score >= beta) return beta;
        }
    }

    std::vector<Move> moves;
    generate_pseudo_legal_moves(pos, moves);
    order_moves(ctx, moves, tt_move, ply);

    int best_score = -INF;
    Move best_move = 0;
    int legal_count = 0;

    for (Move m : moves) {
        const NnueDelta delta = ctx.use_acc ? NNUE::make_delta(pos, m) : NnueDelta{};
        if (!pos.make_move(m)) continue;
        if (ctx.use_acc) {
            assert(ply + 1 < int(ctx.acc.size()));
            nnue().update(pos, delta, ctx.acc[ply], ctx.acc[ply + 1]);
        }
        ++legal_count;

        // Late move reductions for quiet moves that are not the first few.
        const bool quiet = !is_capture(m) && !is_promotion(m);
        int reduction = 0;
        if (!in_check && quiet && legal_count > 3 && depth >= 3) {
            reduction = 1;
            if (legal_count > 6 && depth >= 6) reduction = 2;
        }
        const int new_depth = depth - 1 - reduction;

        int score;
        if (legal_count == 1) {
            score = -negamax(ctx, new_depth, -beta, -alpha, ply + 1, is_pv, true);
        } else {
            // PVS: null window search (reduced for late quiet moves).
            score = -negamax(ctx, new_depth, -alpha - 1, -alpha, ply + 1, false, true);
            if (reduction > 0 && score > alpha && !ctx.stopped) {
                score = -negamax(ctx, depth - 1, -alpha - 1, -alpha, ply + 1, false, true);
            }
            if (score > alpha && score < beta && !ctx.stopped) {
                score = -negamax(ctx, depth - 1, -beta, -alpha, ply + 1, true, true);
            }
        }

        pos.unmake_move(m);
        if (ctx.stopped) return 0;

        if (score > best_score) {
            best_score = score;
            best_move = m;
        }

        if (score > alpha) {
            alpha = score;
        }

        if (alpha >= beta) {
            if (!is_capture(m) && !is_promotion(m)) {
                const int kp = ply < MAX_PLY ? ply : MAX_PLY - 1;
                if (ctx.killers[kp][0] != m) {
                    ctx.killers[kp][1] = ctx.killers[kp][0];
                    ctx.killers[kp][0] = m;
                }
                const Color us = pos.side_to_move();
                ctx.history[us][from_sq(m)][to_sq(m)] += depth * depth;
            }
            break;
        }
    }

    if (legal_count == 0) {
        return in_check ? (-MATE + ply) : VALUE_DRAW;
    }

    if (ctx.tt && !ctx.stopped) {
        int flag = TT_EXACT;
        if (best_score <= original_alpha)
            flag = TT_UPPER;
        else if (best_score >= beta)
            flag = TT_LOWER;
        else
            flag = TT_EXACT;
        ctx.tt->store(key, depth, best_score, flag, best_move, ply);
    }

    return best_score;
}

int search_root(SearchContext& ctx, int depth, Move prev_best, int alpha, int beta,
                Move& out_best_move) {
    Position& pos = *ctx.pos;
    const bool in_check = pos.in_check();
    int root_depth = depth;
    if (in_check && root_depth < MAX_PLY - 1) ++root_depth;

    Move tt_move = 0;
    if (ctx.tt) {
        int tt_score = 0;
        Move m2 = 0;
        // Just try to get a TT move hint.
        if (ctx.tt->probe(tt_key(pos), 0, -INF, INF, 0, tt_score, m2)) tt_move = m2;
        else if (m2 != 0) tt_move = m2;
    }
    if (prev_best != 0) tt_move = prev_best; // prefer last iteration's best

    std::vector<Move> moves;
    generate_pseudo_legal_moves(pos, moves);
    order_moves(ctx, moves, tt_move, 0);

    int best_score = -INF;
    Move best_move = 0;
    int legal_count = 0;
    const int original_alpha = alpha;
    const int original_beta = beta;

    for (Move m : moves) {
        const NnueDelta delta = ctx.use_acc ? NNUE::make_delta(pos, m) : NnueDelta{};
        if (!pos.make_move(m)) continue;
        if (ctx.use_acc) nnue().update(pos, delta, ctx.acc[0], ctx.acc[1]);
        ++legal_count;

        int score;
        if (legal_count == 1) {
            score = -negamax(ctx, root_depth - 1, -beta, -alpha, 1, true, true);
        } else {
            score = -negamax(ctx, root_depth - 1, -alpha - 1, -alpha, 1, false, true);
            if (score > alpha && score < beta && !ctx.stopped) {
                score = -negamax(ctx, root_depth - 1, -beta, -alpha, 1, true, true);
            }
        }

        pos.unmake_move(m);
        if (ctx.stopped) return 0;

        if (score > best_score) {
            best_score = score;
            best_move = m;
        }
        if (score > alpha) alpha = score;
    }

    if (legal_count == 0) {
        out_best_move = 0;
        return in_check ? -MATE : VALUE_DRAW;
    }

    out_best_move = best_move;
    if (ctx.tt && !ctx.stopped) {
        int flag = TT_EXACT;
        if (best_score <= original_alpha)
            flag = TT_UPPER;
        else if (best_score >= original_beta)
            flag = TT_LOWER;
        ctx.tt->store(tt_key(pos), root_depth, best_score, flag, best_move, 0);
    }
    return best_score;
}

}  // namespace

void set_use_accumulator(bool enabled) { g_use_accumulator = enabled; }

SearchResult search(Position& pos, const Limits& lim, TranspositionTable* tt) {
    SearchResult result;

    SearchContext ctx;
    ctx.pos = &pos;
    ctx.tt = tt;
    ctx.external_stop = lim.stop;
    ctx.node_limit = lim.nodes;
    ctx.movetime_ms = lim.movetime_ms;
    ctx.start = std::chrono::steady_clock::now();
    std::memset(ctx.killers, 0, sizeof(ctx.killers));
    std::memset(ctx.history, 0, sizeof(ctx.history));

    // The incremental accumulators only pay off when the network is actually in use.
    ctx.use_acc = nnue_enabled() && nnue().loaded() && g_use_accumulator;
    if (ctx.use_acc) {
        ctx.acc.resize(MAX_PLY + 8);
        nnue().refresh(pos, ctx.acc[0]);
    }

    if (tt) tt->new_search();

    // Ensure we always return a legal move when one exists.
    std::vector<Move> legal;
    generate_legal_moves(pos, legal);
    if (legal.empty()) {
        result.move = 0;
        result.score = pos.in_check() ? -MATE : VALUE_DRAW;
        result.nodes = 0;
        result.depth = 0;
        result.time_ms = 0;
        return result;
    }
    result.move = legal[0];
    result.score = ctx.use_acc ? evaluate_with(pos, ctx.acc[0]) : evaluate(pos);

    int max_depth = lim.depth;
    if (max_depth < 1) max_depth = 1;
    if (max_depth > MAX_PLY - 1) max_depth = MAX_PLY - 1;

    Move best_move = 0;
    int best_score = 0;
    int completed_depth = 0;
    int prev_score = 0;

    for (int depth = 1; depth <= max_depth; ++depth) {
        Move iteration_best = 0;
        int score = 0;

        if (depth <= 1) {
            score = search_root(ctx, depth, best_move, -INF, INF, iteration_best);
        } else {
            // Aspiration window around the previous iteration's score.
            int delta = 25;
            int alpha = std::max(-INF, prev_score - delta);
            int beta = std::min(INF, prev_score + delta);
            while (true) {
                score = search_root(ctx, depth, best_move, alpha, beta, iteration_best);
                if (ctx.stopped) break;
                if (score <= alpha) {
                    delta *= 2;
                    alpha = std::max(-INF, prev_score - delta);
                    beta = std::min(INF, prev_score + delta);
                } else if (score >= beta) {
                    delta *= 2;
                    alpha = std::max(-INF, prev_score - delta);
                    beta = std::min(INF, prev_score + delta);
                } else {
                    break;
                }
            }
        }

        if (ctx.stopped) break;
        if (iteration_best == 0) break;

        best_move = iteration_best;
        best_score = score;
        prev_score = score;
        completed_depth = depth;
        result.move = best_move;
        result.score = best_score;
        result.depth = completed_depth;

        // If we found a forced mate, no need to go deeper.
        if (best_score > MATE_IN_MAX || best_score < -MATE_IN_MAX) break;
    }

    // If nothing completed (e.g. stopped immediately), keep a legal fallback.
    if (best_move == 0) {
        best_move = result.move;
        // Try a quick 1-ply to get a better fallback if possible.
        if (completed_depth == 0) {
            Move m = 0;
            const int s = search_root(ctx, 1, 0, -INF, INF, m);
            if (!ctx.stopped && m != 0) {
                best_move = m;
                best_score = s;
                completed_depth = 1;
            } else {
                best_score = result.score;
            }
        }
    }

    result.move = best_move;
    result.score = (completed_depth == 0) ? (ctx.use_acc ? evaluate_with(pos, ctx.acc[0]) : evaluate(pos))
                                          : best_score;
    result.nodes = ctx.nodes;
    result.depth = completed_depth;
    const auto now = std::chrono::steady_clock::now();
    result.time_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now - ctx.start).count());
    return result;
}

}  // namespace shahmat
