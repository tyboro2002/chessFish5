#pragma once
// ...new file...
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <cctype>
#include <thread>
#include <mutex>
#include <atomic>
#include <algorithm>

#include "../engines/General.h"
#include "../engines/TranspositionTable.h"
#include "../move_generation/General.h"
#include "../moving/General.h"

// Minimal UCI loop. Call from main() when compiled with -DUCI.
static int RunUCI() {
    // Engine configuration (adjustable via setoption)
    EngineType uciEngine = EngineType::MinimaxIterative;
    int uciDepth = 10;               // default depth limit
    // uciTimeMs is the per-move time budget in milliseconds (ms).
    int uciTimeMs = 3000;            // default 3000 ms (3 seconds)
    bool uciUseBook = false;
    bool uciUseTT = true;

    auto makeStartPosition = [&]() {
        GameState s = {};
        s.bitboards.whitePawns = 0x000000000000FF00ULL;
        s.bitboards.whiteRooks = 0x0000000000000081ULL;
        s.bitboards.whiteKnights = 0x0000000000000042ULL;
        s.bitboards.whiteBishops = 0x0000000000000024ULL;
        s.bitboards.whiteQueens = 0x0000000000000008ULL;
        s.bitboards.whiteKing = 0x0000000000000010ULL;
        s.bitboards.blackPawns = 0x00FF000000000000ULL;
        s.bitboards.blackRooks = 0x8100000000000000ULL;
        s.bitboards.blackKnights = 0x4200000000000000ULL;
        s.bitboards.blackBishops = 0x2400000000000000ULL;
        s.bitboards.blackQueens = 0x0800000000000000ULL;
        s.bitboards.blackKing = 0x1000000000000000ULL;
        s.whiteToMove = true;
        s.castlingRights = 0x0F;
        s.enPassantSquare = 0;
        s.halfmoveClock = 0;
        s.fullmoveNumber = 1;
        s.zobristHash = 0;
        return s;
    };

    auto algToSq = [](const std::string &mv, int idx)->int {
        int file = mv[idx] - 'a';
        int rank = mv[idx+1] - '1';
        return rank * 8 + file;
    };

    auto applyMoveString = [&](GameState &s, const std::string &mstr) {
        if (mstr.size() < 4) return;
        int from = algToSq(mstr, 0);
        int to = algToSq(mstr, 2);
        // UCI promotion letters are always lowercase (e7e8q); MovePiece picks the colour itself
        char promo = (mstr.size() >= 5) ? mstr[4] : 'q';
        MovePiece(s, from, to, promo);
    };

    // Build a GameState from a FEN string (board, side, castling, en passant, clocks)
    auto parseFen = [&](const std::vector<std::string> &parts) {
        GameState s = {};
        if (parts.empty()) return makeStartPosition();
        auto &bb = s.bitboards;
        int rank = 7, file = 0;
        for (char c : parts[0]) {
            if (c == '/') { --rank; file = 0; continue; }
            if (c >= '1' && c <= '8') { file += c - '0'; continue; }
            if (rank < 0 || file > 7) break;
            uint64_t m = 1ULL << (rank * 8 + file);
            switch (c) {
                case 'P': bb.whitePawns |= m; break;   case 'p': bb.blackPawns |= m; break;
                case 'N': bb.whiteKnights |= m; break; case 'n': bb.blackKnights |= m; break;
                case 'B': bb.whiteBishops |= m; break; case 'b': bb.blackBishops |= m; break;
                case 'R': bb.whiteRooks |= m; break;   case 'r': bb.blackRooks |= m; break;
                case 'Q': bb.whiteQueens |= m; break;  case 'q': bb.blackQueens |= m; break;
                case 'K': bb.whiteKing |= m; break;    case 'k': bb.blackKing |= m; break;
            }
            ++file;
        }
        s.whiteToMove = (parts.size() < 2 || parts[1] != "b");
        if (parts.size() >= 3) {
            for (char c : parts[2]) {
                if (c == 'K') s.castlingRights |= CASTLE_WHITE_K;
                if (c == 'Q') s.castlingRights |= CASTLE_WHITE_Q;
                if (c == 'k') s.castlingRights |= CASTLE_BLACK_K;
                if (c == 'q') s.castlingRights |= CASTLE_BLACK_Q;
            }
        }
        if (parts.size() >= 4 && parts[3].size() == 2 && parts[3] != "-")
            s.enPassantSquare = (uint8_t)(algToSq(parts[3], 0) + 1); // 1-based, 0 = none
        try { if (parts.size() >= 5) s.halfmoveClock = (uint8_t)std::stoi(parts[4]); } catch (...) {}
        try { s.fullmoveNumber = (parts.size() >= 6) ? (uint16_t)std::stoi(parts[5]) : 1; } catch (...) { s.fullmoveNumber = 1; }
        return s;
    };

    GameState currentPos = makeStartPosition();

    // The search runs on its own thread so "stop", "isready" and "quit" are answered while it
    // thinks. Output from both threads goes through out() so lines never get mixed up.
    static std::mutex outMutex;
    auto out = [](const std::string &text) {
        std::lock_guard<std::mutex> lock(outMutex);
        std::cout << text << std::endl;
    };
    std::thread searchThread;
    std::atomic<bool> infiniteSearch{false};
    auto waitForSearch = [&]() { if (searchThread.joinable()) searchThread.join(); };
    auto stopSearch = [&]() {
        if (searchThread.joinable()) {
            g_stopRequested = true;
            infiniteSearch = false;
            searchThread.join();
        }
        g_stopRequested = false;
    };

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        std::istringstream iss(line);
        std::string token;
        iss >> token;
        // Commands that change engine state wait for a running search to finish first
        if (token == "ucinewgame" || token == "position" || token == "go" || token == "setoption") waitForSearch();

        if (token == "uci") {
            std::cout << "id name ChessFish5\n";
            std::cout << "id author Tybo Verslype\n";
            std::cout << "option name Hash type spin default " << TT_DEFAULT_MB << " min 1 max 4096\n";
            std::cout << "option name Threads type spin default 1 min 1 max 1\n";   // the search is single-threaded
            std::cout << "option name UseTT type check default true\n";
            std::cout << "option name Engine type string default MinimaxIterative\n";
            std::cout << "option name Depth type spin default 10 min 1 max 20\n";
            std::cout << "uciok\n";
        } else if (token == "isready") {
            out("readyok");
        } else if (token == "ucinewgame") {
            ClearTranspositionTable();
            currentPos = makeStartPosition();
        } else if (token == "setoption") {
            std::string rest;
            std::getline(iss, rest);
            auto findToken = [&](const std::string &what)->std::string {
                size_t pos = rest.find(what);
                if (pos == std::string::npos) return "";
                size_t start = pos + what.size();
                while (start < rest.size() && rest[start] == ' ') ++start;
                size_t end = rest.find(" value ", start);
                if (end == std::string::npos) end = rest.size();
                std::string out = rest.substr(start, end - start);
                while (!out.empty() && out.back() == ' ') out.pop_back();
                while (!out.empty() && out.front() == ' ') out.erase(out.begin());
                return out;
            };
            std::string optName = findToken("name");
            std::string optValue = "";
            size_t vpos = rest.find("value");
            if (vpos != std::string::npos) {
                size_t start = vpos + 5;
                while (start < rest.size() && rest[start] == ' ') ++start;
                optValue = rest.substr(start);
                while (!optValue.empty() && optValue.front() == ' ') optValue.erase(optValue.begin());
                while (!optValue.empty() && optValue.back() == ' ') optValue.pop_back();
            }
            if (!optName.empty()) {
                if (optName == "Hash") {
                    try {
                        double mb = SetHashMB(std::stoi(optValue));
                        char buf[64];
                        std::snprintf(buf, sizeof buf, "info string hash %.1f MB", mb);
                        out(buf);
                    } catch (...) {}
                } else if (optName == "Threads") {
                    // only 1 is supported; nothing to do
                } else if (optName == "UseTT" || optName == "useTT") {
                    if (optValue == "true" || optValue == "1") { UseTranspositionTable(true); uciUseTT = true; }
                    else { UseTranspositionTable(false); uciUseTT = false; }
                } else if (optName == "Engine") {
                    if (optValue == "Minimax") uciEngine = EngineType::Minimax;
                    else uciEngine = EngineType::MinimaxIterative;
                } else if (optName == "Depth") {
                    try { uciDepth = std::stoi(optValue); } catch(...) {}
                }
            }
        } else if (token == "position") {
            std::string type;
            iss >> type;
            if (type == "startpos") {
                currentPos = makeStartPosition();
                std::string rest;
                if (iss >> rest) {
                    if (rest == "moves") {
                        std::string mv;
                        while (iss >> mv) applyMoveString(currentPos, mv);
                    }
                }
            } else if (type == "fen") {
                std::string toks;
                std::vector<std::string> fenParts;
                for (int i = 0; i < 6 && (iss >> toks); ++i) fenParts.push_back(toks);
                currentPos = parseFen(fenParts);
                std::string next;
                if (iss >> next && next == "moves") {
                    std::string mv;
                    while (iss >> mv) applyMoveString(currentPos, mv);
                }
            }
        } else if (token == "go") {
            int searchDepth = -1;
            long long wtime = -1, btime = -1, winc = 0, binc = 0, movetime = -1;
            int movestogo = 0;
            bool infinite = false;
            std::string arg;
            while (iss >> arg) {
                if (arg == "depth") iss >> searchDepth;
                else if (arg == "wtime") iss >> wtime;
                else if (arg == "btime") iss >> btime;
                else if (arg == "winc") iss >> winc;
                else if (arg == "binc") iss >> binc;
                else if (arg == "movetime") iss >> movetime;
                else if (arg == "movestogo") iss >> movestogo;
                else if (arg == "infinite") infinite = true;
            }
            int useDepth = (searchDepth > 0) ? searchDepth : uciDepth;

            // Time budget for this move:
            // - movetime given: use (almost) exactly that
            // - clock given: a slice of our remaining time plus most of the increment,
            //   never more than a third of what's left
            // - nothing given: the fixed default (uciTimeMs)
            long long budget = uciTimeMs;
            long long myTime = currentPos.whiteToMove ? wtime : btime;
            long long myInc = currentPos.whiteToMove ? winc : binc;
            if (movetime > 0) {
                budget = std::max<long long>(10, movetime - 30);
            } else if (myTime >= 0) {
                long long movesLeft = (movestogo > 0) ? movestogo + 1 : 30;
                budget = myTime / movesLeft + myInc * 3 / 4;
                budget = std::min(budget, myTime / 3);
                budget = std::max<long long>(10, budget - 50); // keep a margin for overhead/network
            }
            if (infinite) { budget = 1LL << 30; if (searchDepth <= 0) useDepth = 64; }
            out("info string time budget " + (infinite ? std::string("infinite") : std::to_string(budget) + " ms") +
                ", max depth " + std::to_string(useDepth));

            // Report each finished depth as a UCI info line ("score mate N" for forced mates)
            g_searchInfoCallback = [](int d, int score, std::pair<int,int>) {
                std::string sc;
                if (score > MATE_THRESHOLD || score < -MATE_THRESHOLD) {
                    int plies = d - ((score > 0 ? score : -score) - MATE_SCORE); // plies from the root to mate
                    int moves = (plies + 1) / 2;
                    sc = "mate " + std::to_string(score > 0 ? moves : -moves);
                } else {
                    sc = "cp " + std::to_string(score);
                }
                std::lock_guard<std::mutex> lock(outMutex);
                std::cout << "info depth " << d << " score " << sc << std::endl;
            };

            UseTranspositionTable(uciUseTT);
            g_stopRequested = false;
            infiniteSearch = infinite;
            GameState searchPos = currentPos; // the search thread gets its own copy
            int timeLimit = (int)std::min<long long>(budget, 1LL << 30);
            EngineType engine = uciEngine;
            bool useBook = uciUseBook;
            searchThread = std::thread([=, &infiniteSearch]() {
                GameState pos = searchPos;
                auto mv = RunEngine(engine, pos, useDepth, timeLimit, useBook);
                // In "go infinite" mode the bestmove may only be sent after "stop"
                while (infiniteSearch && !g_stopRequested) std::this_thread::sleep_for(std::chrono::milliseconds(5));
                if (mv.first == -1) { out("bestmove 0000"); return; }
                auto sqToAlg = [](int sq) {
                    std::string s;
                    s.push_back(char('a' + sq % 8));
                    s.push_back(char('1' + sq / 8));
                    return s;
                };
                int toSq = MoveToSq(mv.second);
                std::string mm = sqToAlg(mv.first) + sqToAlg(toSq);
                // Add the promotion letter (q, r, b or n) when a pawn reaches the last rank
                uint64_t fromMask = 1ULL << mv.first;
                bool isPawn = (searchPos.bitboards.whitePawns | searchPos.bitboards.blackPawns) & fromMask;
                if (isPawn && (toSq >= 56 || toSq <= 7)) mm += MovePromoChar(mv.second);
                out("bestmove " + mm);
            });
        } else if (token == "stop") {
            stopSearch();
        } else if (token == "quit") {
            stopSearch();
            break;
        }
    } // end getline
    // Input closed: let a normal search finish (so "echo ... | engine" still prints bestmove),
    // but end an infinite one.
    if (infiniteSearch) stopSearch(); else waitForSearch();
    return 0;
}