#pragma once

#include <iostream>
#include "../engines/General.h"
#include "../move_generation/General.h"
#include <vector>
#include "../engines/TranspositionTable.h" // added for UseTranspositionTable/ClearTranspositionTable

// Configuration for one engine in the batch
struct EngineConfig {
    EngineType type;
    int depth;      // depth or maxDepth
    int timeLimitMs; // time limit in milliseconds (ms)
    bool useBook;
    bool useTT; // whether this engine should enable transposition table (default false)
};

// Runs two engines against each other and prints phase results and totals.
inline void RunCompare(int nGames, EngineType engineA, EngineType engineB, int depthA, int depthB, int timeLimitMs, bool useBookA, bool useBookB, bool useTT_A, bool useTT_B) {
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
        return s;
    };

    auto playGame = [&](EngineType whiteEngine, EngineType blackEngine, int whiteDepth, int blackDepth, bool whiteUseBook, bool blackUseBook, bool whiteUseTT, bool blackUseTT) {
        GameState s = makeStartPosition();
        while (true) {
            EndGameResult res = GetEndGameResult(s);
            if (res != EndGameResult::Ongoing) return res;
            EngineType curEngine = s.whiteToMove ? whiteEngine : blackEngine;
            int curDepth = s.whiteToMove ? whiteDepth : blackDepth;
            bool curUseBook = s.whiteToMove ? whiteUseBook : blackUseBook;
            bool curUseTT = s.whiteToMove ? whiteUseTT : blackUseTT;

            // Toggle transposition table based on the engine to move
            UseTranspositionTable(curUseTT);

            auto mv = RunEngine(curEngine, s, curDepth, timeLimitMs, curUseBook);
            if (mv.first == -1) {
                EndGameResult r2 = GetEndGameResult(s);
                return r2;
            }
            MovePiece(s, mv.first, mv.second);

            // Optionally clear table between moves if you want strict separation:
            // ClearTranspositionTable();
        }
    };

    int A_wins_phase1 = 0, B_wins_phase1 = 0, draws_phase1 = 0;
    // Phase 1: A as White
    for (int i = 0; i < nGames; ++i) {
        EndGameResult r = playGame(engineA, engineB, depthA, depthB, useBookA, useBookB, useTT_A, useTT_B);
        if (r == EndGameResult::WhiteCheckmated) B_wins_phase1++;
        else if (r == EndGameResult::BlackCheckmated) A_wins_phase1++;
        else draws_phase1++;
        // clear any leftover transposition table state between games
        ClearTranspositionTable();
    }

    int A_wins_phase2 = 0, B_wins_phase2 = 0, draws_phase2 = 0;
    // Phase 2: swap sides
    for (int i = 0; i < nGames; ++i) {
        EndGameResult r = playGame(engineB, engineA, depthB, depthA, useBookB, useBookA, useTT_B, useTT_A);
        if (r == EndGameResult::WhiteCheckmated) A_wins_phase2++;
        else if (r == EndGameResult::BlackCheckmated) B_wins_phase2++;
        else draws_phase2++;
        // clear any leftover transposition table state between games
        ClearTranspositionTable();
    }

    int totalA = A_wins_phase1 + A_wins_phase2;
    int totalB = B_wins_phase1 + B_wins_phase2;
    int totalDraws = draws_phase1 + draws_phase2;

    std::cout << "COMPARE results:\n";
    std::cout << "Phase 1 (A as White) - A wins: " << A_wins_phase1 << ", B wins: " << B_wins_phase1 << ", draws: " << draws_phase1 << "\n";
    std::cout << "Phase 2 (A as Black) - A wins: " << A_wins_phase2 << ", B wins: " << B_wins_phase2 << ", draws: " << draws_phase2 << "\n";
    std::cout << "Totals over " << (nGames*2) << " games: A wins=" << totalA << ", B wins=" << totalB << ", draws=" << totalDraws << "\n";
}

// Run a batch of engine matchups. The two vectors are paired by index; the number of
// matchups run is min(groupA.size(), groupB.size()). For each pair, RunCompare is invoked.
inline void RunCompareBatch(int nGames, const std::vector<EngineConfig>& groupA, const std::vector<EngineConfig>& groupB) {
    size_t pairs = std::min(groupA.size(), groupB.size());
    if (pairs == 0) {
        std::cout << "No engine pairs provided for comparison.\n";
        return;
    }
    for (size_t i = 0; i < pairs; ++i) {
        const auto &a = groupA[i];
        const auto &b = groupB[i];
        std::cout << "\n=== Running matchup " << i+1 << " of " << pairs << " ===\n";
        std::cout << "Engine A: type=" << EngineTypeToString(a.type) << " depth=" << a.depth << " time=" << a.timeLimitMs << "ms book=" << (a.useBook? "true": "false") << " tt=" << (a.useTT? "true": "false") << "\n";
        std::cout << "Engine B: type=" << EngineTypeToString(b.type) << " depth=" << b.depth << " time=" << b.timeLimitMs << "ms book=" << (b.useBook? "true": "false") << " tt=" << (b.useTT? "true": "false") << "\n";
        // choose a sensible time limit (max of both)
        if (a.timeLimitMs != b.timeLimitMs) {
            std::cout << "Warning: engine time limits differ (A=" << a.timeLimitMs << " ms, B=" << b.timeLimitMs << " ms); using the max.\n";
        }
        int tm = std::max(a.timeLimitMs, b.timeLimitMs);
        // pass per-engine book and TT flags to RunCompare
        RunCompare(nGames, a.type, b.type, a.depth, b.depth, tm, a.useBook, b.useBook, a.useTT, b.useTT);
    }
}
