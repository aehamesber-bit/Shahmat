#include "tt.h"

#include <algorithm>

namespace shahmat {

uint64_t TranspositionTable::make_key(uint64_t zobrist_key, int halfmove_clock) {
    uint64_t rule50 = static_cast<uint64_t>(std::clamp(halfmove_clock, 0, 100));
    rule50 += 0x9E3779B97F4A7C15ULL;
    rule50 = (rule50 ^ (rule50 >> 30)) * 0xBF58476D1CE4E5B9ULL;
    rule50 = (rule50 ^ (rule50 >> 27)) * 0x94D049BB133111EBULL;
    rule50 ^= rule50 >> 31;
    return zobrist_key ^ rule50;
}

void TranspositionTable::resize(size_t megabytes) {
    size_t bytes = megabytes * 1024 * 1024;
    size_t count = bytes / sizeof(Entry);
    if (count < 1024) count = 1024;
    table_.assign(count, Entry{});
    clear();
}

void TranspositionTable::clear() {
    std::fill(table_.begin(), table_.end(), Entry{});
    generation_ = 0;
}

void TranspositionTable::new_search() { ++generation_; }

void TranspositionTable::store(uint64_t key, int depth, int score, int flag, Move move, int ply) {
    if (table_.empty()) return;

    Entry& entry = table_[key % table_.size()];
    if (entry.flag != TT_NONE && entry.generation == generation_ && entry.depth > depth) return;

    int stored = score;
    if (stored > MATE_IN_MAX)
        stored += ply;
    else if (stored < -MATE_IN_MAX)
        stored -= ply;

    entry.key = key;
    entry.score = static_cast<int16_t>(stored);
    entry.depth = static_cast<int8_t>(depth);
    entry.flag = static_cast<uint8_t>(flag);
    entry.move = move;
    entry.generation = generation_;
}

bool TranspositionTable::probe(uint64_t key, int depth, int alpha, int beta, int ply, int& score,
                               Move& move) const {
    if (table_.empty()) return false;

    const Entry& entry = table_[key % table_.size()];
    if (entry.flag == TT_NONE || entry.key != key) return false;

    move = entry.move;
    if (entry.depth < depth) return false;

    int s = entry.score;
    if (s > MATE_IN_MAX)
        s -= ply;
    else if (s < -MATE_IN_MAX)
        s += ply;

    switch (entry.flag) {
        case TT_EXACT:
            score = s;
            return true;
        case TT_LOWER:
            if (s >= beta) {
                score = s;
                return true;
            }
            return false;
        case TT_UPPER:
            if (s <= alpha) {
                score = s;
                return true;
            }
            return false;
        default:
            return false;
    }
}

int TranspositionTable::hashfull() const {
    if (table_.empty()) return 0;
    const size_t sample = std::min<size_t>(table_.size(), 1000);
    int used = 0;
    for (size_t i = 0; i < sample; ++i) {
        const Entry& e = table_[i];
        if (e.flag != TT_NONE && e.generation == generation_) ++used;
    }
    return static_cast<int>(used * 1000 / sample);
}

}  // namespace shahmat
