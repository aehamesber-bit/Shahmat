// NNUE evaluation: file loading, feature indexing, and the forward pass for both supported
// Stockfish network layouts (see nnue.h).
#include "nnue.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iterator>


#if defined(__AVX2__)
#include <immintrin.h>
#elif defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace shahmat {
namespace {

// Both layouts pad the first hidden layer to 32 before the second one reads it.
constexpr int kPaddedHidden1 = 32;
// Stockfish's internal units: the network output is scaled by 16 and a pawn is worth 208.
constexpr int kOutputScale = 16;
constexpr int kPawnValueEg = 208;
// Non-pawn material values, used by the material/positional blend in the HalfKAv2 layout.
constexpr int kNonPawnValue[PIECE_TYPE_NB] = {0, 320, 333, 510, 936, 0};

constexpr uint32_t kHalfKP256Version = 0x7AF32F16u;
constexpr uint32_t kHalfKAv2512Version = 0x7AF32F20u;
constexpr uint32_t kHalfKPFeatureHash = 0x5D69D7B8u;
constexpr uint32_t kHalfKAv2FeatureHash = 0x5F2348B8u;

inline uint8_t clip_u8(int v) { return uint8_t(v < 0 ? 0 : (v > 127 ? 127 : v)); }

// The int8 weights are scaled by 64, so the shift is part of the quantisation.
inline int32_t clipped_relu(int32_t v) { return std::max(0, std::min(127, v >> 6)); }

// n is a runtime width now (256 or 512), always a multiple of 32.
void add_weights(int16_t* acc, const int16_t* weights, int n) {
#if defined(__AVX2__)
    for (int i = 0; i + 16 <= n; i += 16) {
        const __m256i a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(acc + i));
        const __m256i w = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(weights + i));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(acc + i), _mm256_add_epi16(a, w));
    }
#elif defined(__ARM_NEON)
    for (int i = 0; i + 8 <= n; i += 8) {
        const int16x8_t a = vld1q_s16(acc + i);
        const int16x8_t w = vld1q_s16(weights + i);
        vst1q_s16(acc + i, vaddq_s16(a, w));
    }
#else
    for (int i = 0; i < n; ++i) acc[i] = int16_t(acc[i] + weights[i]);
#endif
}

void sub_weights(int16_t* acc, const int16_t* weights, int n) {
#if defined(__AVX2__)
    for (int i = 0; i + 16 <= n; i += 16) {
        const __m256i a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(acc + i));
        const __m256i w = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(weights + i));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(acc + i), _mm256_sub_epi16(a, w));
    }
#elif defined(__ARM_NEON)
    for (int i = 0; i + 8 <= n; i += 8) {
        const int16x8_t a = vld1q_s16(acc + i);
        const int16x8_t w = vld1q_s16(weights + i);
        vst1q_s16(acc + i, vsubq_s16(a, w));
    }
#else
    for (int i = 0; i < n; ++i) acc[i] = int16_t(acc[i] - weights[i]);
#endif
}

// Dot product of int8 weights with 0..127 activations.
int32_t dot_i8_u8(const int8_t* w, const uint8_t* x, int n) {
    assert(n % 32 == 0 && n > 0);
#if defined(__AVX2__)
    __m256i sum = _mm256_setzero_si256();
    for (int i = 0; i < n; i += 32) {
        const __m256i wv = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(w + i));
        const __m256i xv = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x + i));
        const __m256i prod = _mm256_maddubs_epi16(xv, wv);
        sum = _mm256_add_epi32(sum, _mm256_madd_epi16(prod, _mm256_set1_epi16(1)));
    }
    __m128i lo = _mm256_castsi256_si128(sum);
    __m128i hi = _mm256_extracti128_si256(sum, 1);
    __m128i s = _mm_add_epi32(lo, hi);
    s = _mm_hadd_epi32(s, s);
    s = _mm_hadd_epi32(s, s);
    return _mm_cvtsi128_si32(s);
#elif defined(__ARM_NEON)
    int32x4_t lo = vdupq_n_s32(0);
    int32x4_t hi = vdupq_n_s32(0);
    for (int i = 0; i < n; i += 8) {
        const int8x8_t wv = vld1_s8(w + i);
        const int8x8_t xv = vreinterpret_s8_u8(vld1_u8(x + i));
        const int16x8_t prod = vmull_s8(wv, xv);
        lo = vaddw_s16(lo, vget_low_s16(prod));
        hi = vaddw_s16(hi, vget_high_s16(prod));
    }
    const int32x4_t sum = vaddq_s32(lo, hi);
    return vgetq_lane_s32(sum, 0) + vgetq_lane_s32(sum, 1) + vgetq_lane_s32(sum, 2) +
           vgetq_lane_s32(sum, 3);
#else
    int32_t sum = 0;
    for (int i = 0; i < n; ++i) sum += int32_t(w[i]) * int32_t(x[i]);
    return sum;
#endif
}

// Dot product of int8 weights with int32 activations in 0..127.
int32_t dot_i8_i32(const int8_t* w, const int32_t* x, int n) {
    int32_t sum = 0;
    for (int i = 0; i < n; ++i) sum += int32_t(w[i]) * x[i];
    return sum;
}

// Cursor over the memory-mapped network file; every read is bounds checked.
struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    bool ok = true;

    template <typename T>
    T get() {
        T v{};
        if (size_t(end - p) < sizeof(T)) {
            ok = false;
            return v;
        }
        std::memcpy(&v, p, sizeof(T));
        p += sizeof(T);
        return v;
    }

    const uint8_t* take(size_t n) {
        if (size_t(end - p) < n) {
            ok = false;
            return nullptr;
        }
        const uint8_t* r = p;
        p += n;
        return r;
    }

    template <typename T>
    bool read_into(std::vector<T>& dst, size_t count) {
        const uint8_t* raw = take(count * sizeof(T));
        if (!raw) return false;
        dst.resize(count);
        std::memcpy(dst.data(), raw, count * sizeof(T));
        return true;
    }
};

}  // namespace

// Feature index. HalfKP: 641 offsets per king square, kings are not features.
// HalfKAv2: 704 offsets per king square (10 piece slots plus one shared king slot), kings are.
int NNUE::feature_index(Color perspective, Color piece_color, PieceType pt, Square sq,
                        Square king_sq) const {
    if (variant_ == Variant::kHalfKAv2) {
        const int flip = (perspective == BLACK) ? 56 : 0;
        const int slot = (pt == KING) ? 640 : (int(piece_color) == int(perspective) ? 2 * int(pt) : 2 * int(pt) + 1) * 64;
        return (int(sq) ^ flip) + slot + 704 * (int(king_sq) ^ flip);
    }
    const int flip = (perspective == BLACK) ? 63 : 0;
    const int slot = ((perspective == piece_color) ? 1 : 65) + 128 * (int(pt) - int(PAWN));
    return (int(sq) ^ flip) + slot + 641 * (int(king_sq) ^ flip);
}

void NNUE::apply(Accumulator& acc, Color perspective, int index, int sign) const {
    int16_t* a = acc.v[perspective];
    const int16_t* w = ft_weight_.data() + size_t(index) * size_t(half_dim_);
    if (sign > 0)
        add_weights(a, w, half_dim_);
    else
        sub_weights(a, w, half_dim_);
    if (!ft_psqt_.empty()) {
        const int32_t* p = ft_psqt_.data() + size_t(index) * size_t(kMaxBuckets);
        for (int k = 0; k < kMaxBuckets; ++k)
            acc.psqt[perspective][k] = int32_t(acc.psqt[perspective][k] + int64_t(sign) * p[k]);
    }
}

void NNUE::refresh_one(const Position& pos, Color perspective, Accumulator& out) const {
    std::fill(out.v[perspective] + half_dim_, out.v[perspective] + kMaxHalfDimensions, 0);
    std::memcpy(out.v[perspective], ft_bias_.data(), size_t(half_dim_) * sizeof(int16_t));
    std::fill(out.psqt[perspective], out.psqt[perspective] + kMaxBuckets, 0);
    const Square ksq = pos.king_sq(perspective);
    if (int(ksq) >= 64) return;  // malformed FEN without a king: bias only, no features
    const int max_pt = (variant_ == Variant::kHalfKAv2) ? int(KING) : int(QUEEN);
    for (int c = 0; c < COLOR_NB; ++c) {
        for (int pt = int(PAWN); pt <= max_pt; ++pt) {
            Bitboard pieces = pos.pieces(Color(c), PieceType(pt));
            while (pieces) {
                const Square s = bb::pop_lsb(pieces);
                apply(out, perspective, feature_index(perspective, Color(c), PieceType(pt), s, ksq), 1);
            }
        }
    }
}

void NNUE::refresh(const Position& pos, Accumulator& out) const {
    for (int p = 0; p < COLOR_NB; ++p) refresh_one(pos, Color(p), out);
}

int NNUE::bucket_for(const Position& pos) const {
    if (stacks_ <= 1) return 0;
    const int pieces = bb::popcount(pos.pieces(WHITE)) + bb::popcount(pos.pieces(BLACK));
    return std::min((pieces - 1) / 4, stacks_ - 1);
}

int NNUE::evaluate(const Position& pos, const Accumulator& acc) const {
    if (variant_ == Variant::kNone) return 0;
    if (int(pos.king_sq(WHITE)) >= 64 || int(pos.king_sq(BLACK)) >= 64) return 0;
    const Color us = pos.side_to_move();
    const int dim = half_dim_;

    alignas(32) uint8_t input[2 * kMaxHalfDimensions];
    for (int i = 0; i < dim; ++i) {
        input[i] = clip_u8(acc.v[us][i]);
        input[dim + i] = clip_u8(acc.v[us ^ 1][i]);
    }

    const int bucket = bucket_for(pos);
    const Stack& st = layers_[size_t(bucket)];
    alignas(32) uint8_t h1[kPaddedHidden1] = {};
    for (int o = 0; o < hidden1_; ++o) {
        h1[o] = uint8_t(clipped_relu(st.l1_bias[o] + dot_i8_u8(st.l1_w.data() + size_t(o) * 2 * dim, input, 2 * dim)));
    }
    alignas(32) int32_t h2[kPaddedHidden1];
    for (int o = 0; o < kPaddedHidden1; ++o) {
        h2[o] = clipped_relu(st.l2_bias[o] + dot_i8_u8(st.l2_w.data() + size_t(o) * kPaddedHidden1, h1, kPaddedHidden1));
    }
    const int32_t positional = st.l3_bias[0] + dot_i8_i32(st.l3_w.data(), h2, kPaddedHidden1);

    int64_t total = positional;
    if (!ft_psqt_.empty()) {
        const int32_t materialist = (acc.psqt[us][bucket] - acc.psqt[us ^ 1][bucket]) / 2;
        total = materialist + positional;
    }
    return int(total * 100 / (int64_t(kOutputScale) * kPawnValueEg));
}

int NNUE::evaluate(const Position& pos) const {
    if (variant_ == Variant::kNone) return 0;
    if (int(pos.king_sq(WHITE)) >= 64 || int(pos.king_sq(BLACK)) >= 64) return 0;
    Accumulator acc;
    refresh(pos, acc);
    return evaluate(pos, acc);
}

NnueDelta NNUE::make_delta(const Position& pos, Move m) {
    NnueDelta d{};
    d.us = pos.side_to_move();
    d.from = from_sq(m);
    d.to = to_sq(m);
    d.moved = type_of(pos.piece_on(d.from));
    d.captured = PIECE_TYPE_NB;
    d.captured_sq = d.to;
    d.promo = is_promotion(m) ? promo_piece(m) : PIECE_TYPE_NB;
    d.rook_from = 64;
    d.rook_to = 64;

    if (is_ep(m)) {
        d.captured = PAWN;
        d.captured_sq = Square(int(d.to) + (d.us == WHITE ? -8 : 8));
    } else if (is_capture(m)) {
        d.captured = type_of(pos.piece_on(d.to));
    }

    if (is_castle(m)) {
        const int base = (d.us == WHITE) ? 0 : 56;
        const bool kingside = move_flags(m) == KING_CASTLE;
        d.rook_from = Square(base + (kingside ? 7 : 0));
        d.rook_to = Square(base + (kingside ? 5 : 3));
    }
    return d;
}

void NNUE::update(const Position& child, const NnueDelta& d, const Accumulator& parent,
                  Accumulator& out) const {
    const Color them = Color(d.us ^ 1);
    const PieceType arriving = (d.promo != PIECE_TYPE_NB) ? d.promo : d.moved;
    // HalfKAv2 encodes kings as features; HalfKP does not.
    const bool king_is_feature = (variant_ == Variant::kHalfKAv2);

    for (int p = 0; p < COLOR_NB; ++p) {
        const Color persp = Color(p);
        // The moving side's king square is part of every index, so that perspective is rebuilt.
        if (d.moved == KING && d.us == persp) {
            refresh_one(child, persp, out);
            continue;
        }

        std::memcpy(out.v[p], parent.v[p], sizeof(out.v[p]));
        std::memcpy(out.psqt[p], parent.psqt[p], sizeof(out.psqt[p]));
        const Square ksq = child.king_sq(persp);
        if (int(ksq) >= 64) {
            std::fill(out.v[p], out.v[p] + kMaxHalfDimensions, 0);
            std::fill(out.psqt[p], out.psqt[p] + kMaxBuckets, 0);
            continue;
        }
        const auto sub = [&](Color c, PieceType pt, Square sq) {
            apply(out, persp, feature_index(persp, c, pt, sq, ksq), -1);
        };
        const auto add = [&](Color c, PieceType pt, Square sq) {
            apply(out, persp, feature_index(persp, c, pt, sq, ksq), 1);
        };

        if (d.moved != KING || king_is_feature) {
            sub(d.us, d.moved, d.from);
            add(d.us, arriving, d.to);
        }
        if (d.captured != PIECE_TYPE_NB) sub(them, d.captured, d.captured_sq);
        if (d.rook_from < 64) {
            sub(d.us, ROOK, d.rook_from);
            add(d.us, ROOK, d.rook_to);
        }
    }
}

bool NNUE::load(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (data.size() < 64) return false;

    Reader r{data.data(), data.data() + data.size()};
    const uint32_t version = r.get<uint32_t>();
    r.get<uint32_t>();  // whole-file hash
    const uint32_t desc_len = r.get<uint32_t>();
    const uint8_t* desc = r.take(desc_len);
    if (!r.ok) return false;

    Variant variant = Variant::kNone;
    int half_dim = 0, hidden1 = 0, input_dims = 0, stacks = 0;
    uint32_t feature_hash = 0;
    if (version == kHalfKP256Version) {
        variant = Variant::kHalfKP;
        half_dim = 256;
        hidden1 = 32;
        input_dims = 41024;
        stacks = 1;
        feature_hash = kHalfKPFeatureHash;
    } else if (version == kHalfKAv2512Version) {
        variant = Variant::kHalfKAv2;
        half_dim = 512;
        hidden1 = 16;
        input_dims = 45056;
        stacks = 8;
        feature_hash = kHalfKAv2FeatureHash;
    } else {
        return false;
    }

    // Everything is read into locals so a rejected file cannot leave a half-loaded net behind.
    if (r.get<uint32_t>() != feature_hash) return false;
    std::vector<int16_t> ft_bias;
    std::vector<int16_t> ft_weight;
    std::vector<int32_t> ft_psqt;
    if (!r.read_into(ft_bias, size_t(half_dim))) return false;
    if (!r.read_into(ft_weight, size_t(half_dim) * size_t(input_dims))) return false;
    if (variant == Variant::kHalfKAv2 && !r.read_into(ft_psqt, size_t(kMaxBuckets) * size_t(input_dims))) return false;

    std::vector<Stack> layers;
    layers.resize(size_t(stacks));
    for (int s = 0; s < stacks; ++s) {
        Stack& st = layers[size_t(s)];
        r.get<uint32_t>();  // layer-stack hash
        if (!r.read_into(st.l1_bias, size_t(hidden1))) return false;
        if (!r.read_into(st.l1_w, size_t(hidden1) * size_t(2 * half_dim))) return false;
        if (!r.read_into(st.l2_bias, size_t(kPaddedHidden1))) return false;
        if (!r.read_into(st.l2_w, size_t(kPaddedHidden1) * size_t(kPaddedHidden1))) return false;
        if (!r.read_into(st.l3_bias, 1)) return false;
        if (!r.read_into(st.l3_w, size_t(kPaddedHidden1))) return false;
        if (!r.ok) return false;
    }
    if (!r.ok || r.p != r.end) return false;  // a net we do not fully understand is not usable

    variant_ = variant;
    half_dim_ = half_dim;
    hidden1_ = hidden1;
    input_dims_ = input_dims;
    stacks_ = stacks;
    description_.assign(reinterpret_cast<const char*>(desc), desc_len);
    ft_bias_ = std::move(ft_bias);
    ft_weight_ = std::move(ft_weight);
    ft_psqt_ = std::move(ft_psqt);
    layers_ = std::move(layers);
    return true;
}

NNUE& nnue() {
    static NNUE instance;
    return instance;
}

}  // namespace shahmat
