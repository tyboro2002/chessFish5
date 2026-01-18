#pragma once

#include <utility>
#include <vector>
#include <random>
#include "../Board.h"
#include "../move_generation/General.h"
#include "../moving/General.h"

// Choose a random legal move for the side-to-move.
// If seed == 0, random device is used; otherwise the provided seed is used for deterministic choices.
inline std::pair<int,int> RandomChooseMove(GameState &st, uint32_t seed = 0) {
    std::vector<std::pair<int,int>> moves;
    // Generate moves for all squares — GenerateMovesForSquare already respects side-to-move
    for (uint8_t sq = 0; sq < 64; ++sq) {
        uint64_t m = GenerateMovesForSquare(st, sq);
        while (m) {
            int to = __builtin_ctzll(m);
            m &= m - 1ULL;
            moves.emplace_back(sq, to);
        }
    }

    if (moves.empty()) return {-1,-1};

    std::mt19937 rng;
    if (seed == 0) {
        std::random_device rd;
        rng.seed(rd());
    } else {
        rng.seed(seed);
    }
    std::uniform_int_distribution<size_t> dist(0, moves.size() - 1);
    size_t idx = dist(rng);
    return moves[idx];
}
