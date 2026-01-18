#pragma once
// ...new file...
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <cctype>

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
        MovePiece(s, from, to);
        if (mstr.size() >= 5) {
            char p = mstr[4];
            uint64_t toMask = (1ULL << to);
            auto &bb = s.bitboards;
            bb.whitePawns &= ~toMask;
            bb.blackPawns &= ~toMask;
            if (std::isupper((unsigned char)p)) {
                bb.whiteKnights &= ~toMask; bb.whiteBishops &= ~toMask; bb.whiteRooks &= ~toMask; bb.whiteQueens &= ~toMask;
                switch (p) { case 'Q': bb.whiteQueens |= toMask; break; case 'R': bb.whiteRooks |= toMask; break; case 'B': bb.whiteBishops |= toMask; break; case 'N': bb.whiteKnights |= toMask; break; default: bb.whiteQueens |= toMask; break; }
            } else {
                bb.blackKnights &= ~toMask; bb.blackBishops &= ~toMask; bb.blackRooks &= ~toMask; bb.blackQueens &= ~toMask;
                switch (p) { case 'q': bb.blackQueens |= toMask; break; case 'r': bb.blackRooks |= toMask; break; case 'b': bb.blackBishops |= toMask; break; case 'n': bb.blackKnights |= toMask; break; default: bb.blackQueens |= toMask; break; }
            }
        }
    };

    GameState currentPos = makeStartPosition();
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        std::istringstream iss(line);
        std::string token;
        iss >> token;
        if (token == "uci") {
            std::cout << "id name ChessFish5\n";
            std::cout << "id author Tybo Verslype\n";
            std::cout << "option name UseTT type check default true\n";
            std::cout << "option name Engine type string default MinimaxIterative\n";
            std::cout << "option name Depth type spin default 4 min 1 max 20\n";
            std::cout << "uciok\n";
        } else if (token == "isready") {
            std::cout << "readyok\n";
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
                if (optName == "UseTT" || optName == "useTT") {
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
                currentPos = makeStartPosition();
                std::string next;
                if (iss >> next && next == "moves") {
                    std::string mv;
                    while (iss >> mv) applyMoveString(currentPos, mv);
                }
            }
        } else if (token == "go") {
            int searchDepth = -1;
            std::string arg;
            while (iss >> arg) {
                if (arg == "depth") { iss >> searchDepth; }
            }
            int useDepth = (searchDepth > 0) ? searchDepth : uciDepth;

            // Debug print to show the fixed time limit
            std::cout << "[DEBUG] Fixed engine time limit: " << uciTimeMs << " ms\n";

            UseTranspositionTable(uciUseTT);
            // RunEngine(engine, state, depth, timeLimitMs, useBook)
            auto mv = RunEngine(uciEngine, currentPos, useDepth, uciTimeMs, uciUseBook);
            if (mv.first == -1) {
                std::cout << "bestmove 0000\n";
            } else {
                auto sqToAlg = [](uint8_t sq)->std::string {
                    int file = sq % 8;
                    int rank = sq / 8;
                    std::string s;
                    s.push_back(char('a' + file));
                    s.push_back(char('1' + rank));
                    return s;
                };
                std::cout << "bestmove " << sqToAlg(mv.first) << sqToAlg(mv.second) << "\n";
                std::string mm = sqToAlg(mv.first) + sqToAlg(mv.second);
                applyMoveString(currentPos, mm);
            }
        } else if (token == "stop") {
            // No-op for blocking search
        } else if (token == "quit") {
            break;
        }
    } // end getline
    return 0;
}