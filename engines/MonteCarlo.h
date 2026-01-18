#pragma once

#include <utility>
#include <vector>
#include <random>
#include <chrono>
#include <algorithm>
#include "../Board.h"
#include "../move_generation/General.h"
#include "../moving/General.h"
#include "Utils.h"

// Simple Monte Carlo playout engine.
// MonteCarloChooseMove(st, iterations, seed, playoutDepth)
// - iterations: total number of playouts distributed across root moves
// - seed: RNG seed (0 uses random_device)
// - playoutDepth: max moves per playout
inline std::pair<int,int> MonteCarloChooseMove(GameState &st, int iterations = 1000, uint32_t seed = 0, int playoutDepth = 200) {
    // gather root moves
    std::vector<std::pair<int,int>> rootMoves;
    for (uint8_t sq = 0; sq < 64; ++sq) {
        uint64_t m = GenerateMovesForSquare(st, sq);
        while (m) {
            int to = __builtin_ctzll(m);
            m &= m - 1ULL;
            rootMoves.emplace_back(sq, to);
        }
    }
    if (rootMoves.empty()) return {-1,-1};

    // RNG
    std::mt19937 rng;
    if (seed == 0) {
        std::random_device rd; rng.seed(rd());
    } else rng.seed(seed);

    // helper: pick random move from state using provided rng; returns {-1,-1} if none
    auto PickRandomMoveWithRng = [&](GameState &s) -> std::pair<int,int> {
        std::vector<std::pair<int,int>> moves;
        for (uint8_t sq = 0; sq < 64; ++sq) {
            uint64_t m = GenerateMovesForSquare(s, sq);
            while (m) {
                int to = __builtin_ctzll(m);
                m &= m - 1ULL;
                moves.emplace_back(sq, to);
            }
        }
        if (moves.empty()) return {-1,-1};
        std::uniform_int_distribution<size_t> dist(0, moves.size()-1);
        return moves[dist(rng)];
    };

    auto TerminalResult = [&](GameState &s, bool originalMoverIsWhite) -> double {
        // return score from original mover perspective: 1.0 win, 0.5 draw, 0.0 loss
        // If no legal moves => checkmate or stalemate
        bool sideToMoveWhite = s.whiteToMove;
        // detect legal moves
        bool hasMoves = false;
        for (uint8_t sq = 0; sq < 64; ++sq) {
            if (GenerateMovesForSquare(s, sq)) { hasMoves = true; break; }
        }
        if (!hasMoves) {
            // find king for sideToMove
            uint64_t kbb = sideToMoveWhite ? s.bitboards.whiteKing : s.bitboards.blackKing;
            int kingSq = -1;
            if (kbb) kingSq = __builtin_ctzll(kbb);
            if (kingSq >= 0 && IsSquareAttacked(s, kingSq, !sideToMoveWhite)) {
                // side to move is checkmated -> other side wins
                bool winnerIsWhite = !sideToMoveWhite;
                return (winnerIsWhite == originalMoverIsWhite) ? 1.0 : 0.0;
            } else {
                return 0.5; // stalemate
            }
        }
        // non-terminal due to depth limit: evaluate material
        int mat = EvaluateMaterial(s);
        if (mat == 0) return 0.5;
        bool whiteBetter = (mat > 0);
        return (whiteBetter == originalMoverIsWhite) ? 1.0 : 0.0;
    };

    // allocate iterations per root move roughly evenly
    size_t mcount = rootMoves.size();
    std::vector<int> wins(mcount, 0);
    std::vector<int> draws(mcount, 0);
    std::vector<int> sims(mcount, 0);

    for (int it = 0; it < iterations; ++it) {
        size_t idx = it % mcount; // round-robin distribution
        auto mv = rootMoves[idx];
        GameState s2 = st;
        MovePiece(s2, mv.first, mv.second);
        // playout
        int depth = 0;
        bool finished = false;
        double result = 0.0;
        while (!finished && depth < playoutDepth) {
            auto pm = PickRandomMoveWithRng(s2);
            if (pm.first < 0) { finished = true; break; }
            MovePiece(s2, pm.first, pm.second);
            depth++;
            // check terminal after move
            // check if no moves for side to move
            bool hasMoves = false;
            for (uint8_t sq = 0; sq < 64; ++sq) if (GenerateMovesForSquare(s2, sq)) { hasMoves = true; break; }
            if (!hasMoves) { finished = true; break; }
        }
        // determine result
        bool originalMoverWhite = st.whiteToMove;
        result = TerminalResult(s2, originalMoverWhite);
        sims[idx]++;
        if (result >= 1.0) wins[idx]++;
        else if (result == 0.5) draws[idx]++;
    }

    // choose best by win rate (wins + 0.5*draws) / sims
    double bestScore = -1.0;
    int bestIdx = 0;
    for (size_t i = 0; i < mcount; ++i) {
        if (sims[i] == 0) continue;
        double score = (double)wins[i] + 0.5 * (double)draws[i];
        score /= (double)sims[i];
        if (score > bestScore) { bestScore = score; bestIdx = (int)i; }
    }
    return rootMoves[bestIdx];
}
