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
    // All legal moves for the side to move, including every promotion choice
    std::vector<std::pair<int,int>> moves = GenerateAllMoves(st);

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
