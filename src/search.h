#pragma once

#include <atomic>
#include <string>

#include "shahmat.h"
#include "tt.h"

namespace shahmat {

struct Limits {
    int depth = 64;
    long long movetime_ms = 0;
    long long nodes = 0;
    const std::atomic<bool>* stop = nullptr;
};

struct SearchResult {
    Move move = 0;
    int score = 0;      // from the side to move
    long long nodes = 0;
    int depth = 0;
    int time_ms = 0;
};

// Iterative deepening negamax with quiescence, TT and move ordering.
// `tt` may be null (tests); otherwise it is used and updated.
SearchResult search(Position& pos, const Limits& lim, TranspositionTable* tt = nullptr);

// Evaluation, from the side-to-move point of view.
int evaluate(const Position& pos);          // NNUE when loaded and enabled, else handcrafted
int evaluate_handcrafted(const Position& pos);

// NNUE control. The UCI layer loads the default net on the first position command
// or loads an explicit path supplied through EvalFile.
bool load_nnue(const std::string& path);
bool nnue_enabled();
void set_use_accumulator(bool enabled);
// Evaluation using a pre-updated NNUE accumulator (falls back when NNUE is off).
int evaluate_with(const Position& pos, const Accumulator& acc);
void set_use_nnue(bool enabled);
bool nnue_loaded();
const char* nnue_description();
const char* nnue_architecture();
int nnue_orientation_mask();

}  // namespace shahmat
