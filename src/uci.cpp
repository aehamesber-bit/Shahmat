#include <iostream>
#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

#include "search.h"
#include "tt.h"
#include "uci.h"

namespace shahmat {

namespace {

const char* START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

void print_board(const Position& pos) {
    std::cout << "\n  +---+---+---+---+---+---+---+---+\n";
    for (int r = 7; r >= 0; --r) {
        std::cout << (r + 1) << " |";
        for (int f = 0; f < 8; ++f) {
            Piece p = pos.piece_on(make_square(f, r));
            char c = '.';
            if (p != EMPTY) c = "PNBRQKpnbrqk"[int(p)];
            std::cout << ' ' << c << " |";
        }
        std::cout << "\n  +---+---+---+---+---+---+---+---+\n";
    }
    std::cout << "    a   b   c   d   e   f   g   h\n";
    std::cout << "Fen: " << pos.fen() << "\n";
    std::cout << "Key: " << std::hex << pos.key() << std::dec << "\n\n";
}

void set_position(Position& pos, std::istringstream& ss) {
    // Load the default net once; an explicit EvalFile option must not be overridden.
    if (!nnue_loaded() && !load_nnue("nets/nn-3475407dc199.nnue"))
        load_nnue("nets/nn-halfkp.nnue");
    std::string token;
    ss >> token;
    if (token == "startpos") {
        pos.set_fen(START_FEN);
        ss >> token;  // consume "moves" if present
    } else if (token == "fen") {
        std::string fen, part;
        for (int i = 0; i < 6 && (ss >> part); ++i) {
            if (part == "moves") {
                --i;
                break;
            }
            fen += part + " ";
        }
        pos.set_fen(fen);
        ss >> token;
    }
    if (token != "moves") return;
    std::string mv;
    while (ss >> mv) {
        std::vector<Move> legal;
        generate_legal_moves(pos, legal);
        Move m = parse_move(mv, legal);
        if (!m) break;
        pos.make_move(m);
    }
}

}  // namespace

void uci_loop() {
    Position pos;
    TranspositionTable tt;
    tt.resize(64);
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream ss(line);
        std::string token;
        ss >> token;

        if (token == "uci") {
            std::cout << "id name Shahmat 0.1\n";
            std::cout << "id author Shahmat project\n";
            std::cout << "option name Hash type spin default 64 min 1 max 4096\n";
            std::cout << "option name Threads type spin default 1 min 1 max 1\n";
            std::cout << "option name EvalFile type string default nets/nn-halfkp.nnue\n";
            std::cout << "option name UseNNUE type check default true\n";
            std::cout << "option name UseAccumulator type check default true\n";
            std::cout << "uciok" << std::endl;
        } else if (token == "isready") {
            std::cout << "readyok" << std::endl;
        } else if (token == "ucinewgame") {
            pos.set_fen(START_FEN);
        } else if (token == "position") {
            set_position(pos, ss);
        } else if (token == "go") {
            Limits lim;
            long long wtime = 0, btime = 0, winc = 0, binc = 0;
            bool depth_given = false;
            std::string t;
            while (ss >> t) {
                if (t == "depth") {
                    ss >> lim.depth;
                    depth_given = true;
                }
                else if (t == "movetime") ss >> lim.movetime_ms;
                else if (t == "nodes") ss >> lim.nodes;
                else if (t == "wtime") ss >> wtime;
                else if (t == "btime") ss >> btime;
                else if (t == "winc") ss >> winc;
                else if (t == "binc") ss >> binc;
            }
            // Without an explicit movetime, spend a slice of the clock: a 25th of the remaining
            // time plus half the increment, never less than 10 ms nor more than half the clock.
            if (lim.movetime_ms == 0 && lim.nodes == 0 && !depth_given) {
                const bool white = pos.side_to_move() == WHITE;
                const long long clock = white ? wtime : btime;
                const long long inc = white ? winc : binc;
                if (clock > 0) {
                    long long budget = clock / 25 + inc / 2;
                    const long long ceiling = clock / 2;
                    if (budget > ceiling) budget = ceiling;
                    if (budget < 10) budget = 10;
                    lim.movetime_ms = budget;
                }
            }
            SearchResult r = search(pos, lim, &tt);
            const long long ms = r.time_ms > 0 ? r.time_ms : 1;
            std::cout << "info depth " << r.depth << " score cp " << r.score << " nodes " << r.nodes
                      << " time " << r.time_ms << " nps " << (r.nodes * 1000 / ms) << std::endl;
            if (r.move)
                std::cout << "bestmove " << move_to_uci(r.move) << std::endl;
            else
                std::cout << "bestmove 0000" << std::endl;
        } else if (token == "setoption") {
            std::string name, value, word;
            ss >> word;  // "name"
            while (ss >> word && word != "value") name += word + " ";
            std::getline(ss, value);
            while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.erase(0, 1);
            while (!value.empty() && (value.back() == ' ' || value.back() == '\r')) value.pop_back();
            if (name.find("Hash") != std::string::npos && !value.empty()) {
                tt.resize(std::stoul(value));
            } else if (name.find("EvalFile") != std::string::npos && !value.empty()) {
                std::cout << "info string " << (load_nnue(value) ? "NNUE loaded" : "NNUE load failed")
                          << ": " << value << std::endl;
            } else if (name.find("UseNNUE") != std::string::npos) {
                set_use_nnue(value != "false");
            } else if (name.find("UseAccumulator") != std::string::npos) {
                set_use_accumulator(value != "false");
            }
        } else if (token == "eval") {
            std::cout << "info string eval " << evaluate(pos) << " nnue " << (nnue_loaded() ? 1 : 0)
                      << std::endl;
        } else if (token == "d" || token == "print") {
            print_board(pos);
        } else if (token == "quit") {
            break;
        }
    }
}

}  // namespace shahmat
