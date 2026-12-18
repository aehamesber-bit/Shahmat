// Evaluation gates: sign conventions, symmetry and the direction of every term.
#include <cstdio>
#include <string>

#include "search.h"
#include "shahmat.h"

using namespace shahmat;

namespace {

int failures = 0;
int checks = 0;

void check(bool cond, const std::string& what) {
    ++checks;
    if (!cond) {
        ++failures;
        std::printf("FAIL  %s\n", what.c_str());
    }
}

int eval_of(const char* fen) {
    Position pos;
    pos.set_fen(fen);
    return evaluate(pos);
}

void test_symmetry() {
    check(eval_of("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1") == 0,
          "startpos evaluates to 0");
    check(eval_of("rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 2") == 0,
          "1.e4 e5 evaluates to 0");
    check(eval_of("rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 2") == 0,
          "1.e4 e5 with black to move evaluates to 0");

    const int white_queen = eval_of("4k3/8/8/8/8/8/8/3QK3 w - - 0 1");
    const int black_to_move = eval_of("4k3/8/8/8/8/8/8/3QK3 b - - 0 1");
    check(white_queen > 800, "an extra queen is worth more than 800 (" + std::to_string(white_queen) + ")");
    check(black_to_move == -white_queen, "score flips with the side to move");
    check(eval_of("3qk3/8/8/8/8/8/8/4K3 w - - 0 1") < -800, "a black queen is negative for white");
}

void test_piece_squares() {
    const int centre = eval_of("4k3/8/8/8/3N4/8/8/4K3 w - - 0 1");
    const int corner = eval_of("4k3/8/8/8/8/8/8/N3K3 w - - 0 1");
    check(centre > corner, "a knight on d4 beats a knight on a1 (" + std::to_string(centre) + " vs " +
                               std::to_string(corner) + ")");

    const int advanced = eval_of("4k3/8/8/3P4/8/8/8/4K3 w - - 0 1");
    const int home = eval_of("4k3/8/8/8/8/3P4/8/4K3 w - - 0 1");
    check(advanced > home, "an advanced passed pawn beats a home pawn");

    // Rooks on the board so the middlegame (king safety) half of the score is weighted.
    const int castled = eval_of("r3k2r/8/8/8/8/8/5PPP/R5K1 w KQkq - 0 1");
    const int exposed = eval_of("r3k2r/8/8/8/8/8/5PPP/R2K4 w KQkq - 0 1");
    check(castled > exposed, "a sheltered king beats a king in the centre (" + std::to_string(castled) +
                                 " vs " + std::to_string(exposed) + ")");
}

void test_material_order() {
    const int pawn_up = eval_of("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1");
    const int knight_up = eval_of("4k3/8/8/8/8/8/4N3/4K3 w - - 0 1");
    const int rook_up = eval_of("4k3/8/8/8/8/8/4R3/4K3 w - - 0 1");
    check(pawn_up > 0 && knight_up > pawn_up && rook_up > knight_up,
          "material ordering pawn < knight < rook");
    check(knight_up > 250, "a knight is worth more than 250 (" + std::to_string(knight_up) + ")");
}

void test_bishop_pair() {
    const int pair = eval_of("4k3/8/8/8/8/8/8/2B1KB2 w - - 0 1");
    const int single = eval_of("4k3/8/8/8/8/8/8/4KB2 w - - 0 1");
    check(pair - single > 300, "two bishops beat one bishop by more than its material value");
}

}  // namespace

int main() {
    test_symmetry();
    test_piece_squares();
    test_material_order();
    test_bishop_pair();
    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
