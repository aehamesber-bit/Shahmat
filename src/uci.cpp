#include <algorithm>
#include <atomic>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "search.h"
#include "tt.h"
#include "uci.h"

namespace shahmat {

namespace {

const char* START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
std::mutex output_mutex;
bool default_net_attempted = false;

void emit_line(const std::string& text) {
    std::lock_guard<std::mutex> lock(output_mutex);
    std::cout << text << std::endl;
}

std::filesystem::path executable_directory() {
    std::error_code ec;
    const auto executable = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::filesystem::path{} : executable.parent_path();
}

bool load_network_asset(const std::string& name) {
    const std::filesystem::path requested(name);
    std::error_code ec;
    if (requested.is_absolute() || std::filesystem::exists(requested, ec))
        return load_nnue(requested.string());

    const auto executable_dir = executable_directory();
    const auto beside_executable = executable_dir / requested;
    ec.clear();
    if (!beside_executable.empty() && std::filesystem::exists(beside_executable, ec))
        return load_nnue(beside_executable.string());

    const auto beside_project_root = executable_dir.parent_path() / requested;
    ec.clear();
    if (!executable_dir.empty() && std::filesystem::exists(beside_project_root, ec))
        return load_nnue(beside_project_root.string());

    return load_nnue(name);
}

void ensure_default_nnue() {
    if (nnue_loaded() || default_net_attempted) return;
    default_net_attempted = true;

    if (load_network_asset("nets/nn-3475407dc199.nnue")) {
        emit_line("info string NNUE loaded: nets/nn-3475407dc199.nnue");
    } else if (load_network_asset("nets/nn-halfkp.nnue")) {
        emit_line("info string NNUE loaded: nets/nn-halfkp.nnue");
    } else {
        emit_line("info string warning: NNUE files not found; using handcrafted evaluation");
    }
}

void print_board(const Position& pos) {
    std::ostringstream out;
    out << "\n  +---+---+---+---+---+---+---+---+\n";
    for (int r = 7; r >= 0; --r) {
        out << (r + 1) << " |";
        for (int f = 0; f < 8; ++f) {
            Piece p = pos.piece_on(make_square(f, r));
            char c = p == EMPTY ? '.' : "PNBRQKpnbrqk"[int(p)];
            out << ' ' << c << " |";
        }
        out << "\n  +---+---+---+---+---+---+---+---+\n";
    }
    out << "    a   b   c   d   e   f   g   h\n";
    out << "Fen: " << pos.fen() << "\n";
    out << "Key: " << std::hex << pos.key() << std::dec << "\n";
    std::lock_guard<std::mutex> lock(output_mutex);
    std::cout << out.str() << std::endl;
}

void set_position(Position& pos, std::istringstream& ss) {
    ensure_default_nnue();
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
    std::atomic<bool> stop_search{false};
    std::thread search_thread;
    std::string line;

    auto stop_and_join = [&]() {
        if (search_thread.joinable()) {
            stop_search.store(true, std::memory_order_relaxed);
            search_thread.join();
        }
    };

    while (std::getline(std::cin, line)) {
        std::istringstream ss(line);
        std::string token;
        ss >> token;

        if (token == "uci") {
            std::lock_guard<std::mutex> lock(output_mutex);
            std::cout << "id name Shahmat 0.1\n"
                      << "id author AehamEsper\n"
                      << "option name Hash type spin default 64 min 1 max 4096\n"
                      << "option name Threads type spin default 1 min 1 max 1\n"
                      << "option name EvalFile type string default nets/nn-3475407dc199.nnue\n"
                      << "option name UseNNUE type check default true\n"
                      << "option name UseAccumulator type check default true\n"
                      << "uciok" << std::endl;
        } else if (token == "isready") {
            emit_line("readyok");
        } else if (token == "stop") {
            stop_and_join();
        } else if (token == "quit") {
            stop_and_join();
            break;
        } else if (token == "ucinewgame") {
            stop_and_join();
            pos.set_fen(START_FEN);
        } else if (token == "position") {
            stop_and_join();
            set_position(pos, ss);
        } else if (token == "go") {
            stop_and_join();
            Limits lim;
            long long wtime = 0, btime = 0, winc = 0, binc = 0;
            bool depth_given = false;
            std::string t;
            while (ss >> t) {
                if (t == "depth") {
                    ss >> lim.depth;
                    depth_given = true;
                } else if (t == "movetime") {
                    ss >> lim.movetime_ms;
                } else if (t == "nodes") {
                    ss >> lim.nodes;
                } else if (t == "wtime") {
                    ss >> wtime;
                } else if (t == "btime") {
                    ss >> btime;
                } else if (t == "winc") {
                    ss >> winc;
                } else if (t == "binc") {
                    ss >> binc;
                }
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
            stop_search.store(false, std::memory_order_relaxed);
            lim.stop = &stop_search;
            Position search_pos = pos;
            search_thread = std::thread([&, lim, search_pos = std::move(search_pos)]() mutable {
                SearchResult r = search(search_pos, lim, &tt);
                const long long ms = r.time_ms > 0 ? r.time_ms : 1;
                std::lock_guard<std::mutex> lock(output_mutex);
                std::cout << "info depth " << r.depth << " score cp " << r.score << " nodes " << r.nodes
                          << " time " << r.time_ms << " nps " << (r.nodes * 1000 / ms) << '\n';
                if (r.move)
                    std::cout << "bestmove " << move_to_uci(r.move) << std::endl;
                else
                    std::cout << "bestmove 0000" << std::endl;
            });
        } else if (token == "setoption") {
            stop_and_join();
            std::string name, value, word;
            ss >> word;  // "name"
            while (ss >> word && word != "value") name += word + " ";
            std::getline(ss, value);
            while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.erase(0, 1);
            while (!value.empty() && (value.back() == ' ' || value.back() == '\r')) value.pop_back();
            if (name.find("Hash") != std::string::npos && !value.empty()) {
                tt.resize(std::stoul(value));
            } else if (name.find("EvalFile") != std::string::npos && !value.empty()) {
                const bool loaded = load_network_asset(value);
                emit_line(std::string("info string ") + (loaded ? "NNUE loaded" : "NNUE load failed") +
                          ": " + value);
            } else if (name.find("UseNNUE") != std::string::npos) {
                set_use_nnue(value != "false");
            } else if (name.find("UseAccumulator") != std::string::npos) {
                set_use_accumulator(value != "false");
            }
        } else if (token == "eval") {
            stop_and_join();
            emit_line("info string eval " + std::to_string(evaluate(pos)) + " nnue " +
                      (nnue_loaded() ? "1" : "0"));
        } else if (token == "d" || token == "print") {
            stop_and_join();
            print_board(pos);
        }
    }

    stop_and_join();
}

}  // namespace shahmat
