#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "shahmat.h"

namespace shahmat {

// Two Stockfish network layouts are supported, told apart by the version field in the file:
//
//   HalfKP    41024 -> 256x2 -> 32 -> 32 -> 1        (Stockfish 12, a single layer stack)
//   HalfKAv2  45056 -> 512x2 -> 16 -> 32 -> 1, x8    (Stockfish 14, one stack per material bucket)
//
// HalfKAv2 also carries a per-bucket material ("psqt") term that is added to the positional
// output, and it treats kings as features, unlike HalfKP.
class NNUE {
   public:
    static constexpr int kMaxHalfDimensions = 512;
    static constexpr int kMaxBuckets = 8;
    static constexpr int kMaxHidden1 = 32;

    bool load(const std::string& path);
    bool loaded() const { return variant_ != Variant::kNone; }
    const std::string& description() const { return description_; }
    int half_dimensions() const { return half_dim_; }
    // Square mask that maps a square to the matching one for the other perspective.
    int orientation_mask() const { return variant_ == Variant::kHalfKAv2 ? 56 : 63; }
    const char* architecture() const { return variant_ == Variant::kHalfKAv2 ? "HalfKAv2" : "HalfKP"; }

    // Centipawns from the side to move's point of view, recomputing both accumulators.
    int evaluate(const Position& pos) const;
    // Same, using an accumulator that was updated incrementally.
    int evaluate(const Position& pos, const Accumulator& acc) const;

    // Build both perspectives' accumulators from scratch.
    void refresh(const Position& pos, Accumulator& out) const;
    // Describe the features a move changes; call before playing the move.
    static NnueDelta make_delta(const Position& pos, Move m);
    // Apply that change to the parent accumulator, producing the child's.
    void update(const Position& child, const NnueDelta& delta, const Accumulator& parent,
                Accumulator& out) const;

   private:
    enum class Variant { kNone, kHalfKP, kHalfKAv2 };

    struct Stack {
        std::vector<int32_t> l1_bias, l2_bias, l3_bias;
        std::vector<int8_t> l1_w, l2_w, l3_w;
    };

    int feature_index(Color perspective, Color piece_color, PieceType pt, Square sq,
                      Square king_sq) const;
    void apply(Accumulator& acc, Color perspective, int index, int sign) const;
    void refresh_one(const Position& pos, Color perspective, Accumulator& out) const;
    int bucket_for(const Position& pos) const;

    Variant variant_ = Variant::kNone;
    int half_dim_ = 0;
    int hidden1_ = 0;
    int input_dims_ = 0;
    int stacks_ = 0;
    std::string description_;
    std::vector<int16_t> ft_bias_;
    std::vector<int16_t> ft_weight_;
    std::vector<int32_t> ft_psqt_;
    std::vector<Stack> layers_;
};

// The single network instance used by the engine.
NNUE& nnue();

}  // namespace shahmat
