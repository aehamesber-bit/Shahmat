#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "shahmat.h"

namespace shahmat {

enum TTFlag : uint8_t { TT_NONE = 0, TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

// Fixed-size, always-replace-by-depth transposition table.
class TranspositionTable {
   public:
    // Mix the fifty-move counter into the board hash so positions with different draw
    // horizons cannot share a search score. Values at/above 100 are already terminal draws.
    static uint64_t make_key(uint64_t zobrist_key, int halfmove_clock);

    void resize(size_t megabytes);
    void clear();
    void new_search();  // bump the generation counter (keeps entries, marks them old)

    // Returns true on a usable hit. `score` is already adjusted for `ply`.
    bool probe(uint64_t key, int depth, int alpha, int beta, int ply, int& score, Move& move) const;

    void store(uint64_t key, int depth, int score, int flag, Move move, int ply);

    int hashfull() const;  // permille of the table that is in use
    size_t entries() const { return table_.size(); }

   private:
    struct Entry {
        uint64_t key = 0;
        int16_t score = 0;
        int8_t depth = -1;
        uint8_t flag = TT_NONE;
        uint16_t move = 0;
        uint16_t generation = 0;
    };
    std::vector<Entry> table_;
    uint16_t generation_ = 0;
};

}  // namespace shahmat
