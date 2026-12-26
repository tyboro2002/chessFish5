#pragma once

#include <utility>
#include <vector>
#include <string>
#include <unordered_map>
#include <random>
#include "Minimax.h"
#include "Random.h"
#include "MonteCarlo.h"
#include "OpeningBook.h"

enum class EngineType { 
	Empty = 0,
	Human = 1,
	Minimax,
	MinimaxIterative,
	Random,
	MonteCarlo
};

// Convert EngineType to human-readable string
inline const char* EngineTypeToString(EngineType t) {
    switch (t) {
        case EngineType::Empty: return "Empty";
        case EngineType::Human: return "Human";
        case EngineType::Minimax: return "Minimax";
        case EngineType::MinimaxIterative: return "MinimaxIterative";
        case EngineType::Random: return "Random";
        case EngineType::MonteCarlo: return "MonteCarlo";
        default: return "Unknown";
    }
}

// Parse string into EngineType (case-sensitive). Returns EngineType::Empty on unknown.
inline EngineType EngineTypeFromString(const std::string &s) {
    if (s == "Empty") return EngineType::Empty;
    if (s == "Human") return EngineType::Human;
    if (s == "Minimax") return EngineType::Minimax;
    if (s == "MinimaxIterative") return EngineType::MinimaxIterative;
    if (s == "Random") return EngineType::Random;
    if (s == "MonteCarlo") return EngineType::MonteCarlo;
    return EngineType::Empty;
}

// Search opening book for a move
inline std::pair<int,int> SearchOpeningBook(const GameState &st) {
    auto& book = GetOpeningBook();
    uint64_t posHash = CreatePositionHash(st);
    
    auto it = book.find(posHash);
    if (it == book.end()) {
        return {-1, -1}; // no book move found
    }
    
    const auto& moves = it->second;
    if (moves.empty()) {
        return {-1, -1};
    }
    
    // Calculate total weight
    int totalWeight = 0;
    for (const auto& move : moves) {
        totalWeight += move.weight;
    }
    
    // Choose random move based on weights
    static std::random_device rd;
    static std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(1, totalWeight);
    int chosen = dis(gen);
    
    int currentWeight = 0;
    for (const auto& move : moves) {
        currentWeight += move.weight;
        if (chosen <= currentWeight) {
            // Verify move is legal before returning
            uint64_t legalMoves = GenerateMovesForSquare(st, move.from);
            if (legalMoves & (1ULL << move.to)) {
                return {move.from, move.to};
            }
        }
    }
    
    return {-1, -1}; // fallback if no legal move found
}

// Dispatch function: run selected engine and return chosen move (from,to) or (-1,-1)
// Parameters:
// - type: which engine to run
// - st: current game state
// - searchDepth: for plain minimax this is depth; for iterative deepening this is maxDepth
// - timeLimitMs: time limit in milliseconds for iterative deepening (ignored for plain Minimax)
// - useOpeningBook: if true, search opening book first before falling back to engine
// - mcIterations: number of playouts for the Monte Carlo engine
inline std::pair<int,int> RunEngine(EngineType type, GameState &st, int searchDepth, int timeLimitMs = 3000, bool useOpeningBook = false, int mcIterations = 200) {
	g_lastMoveFromBook = false;
	g_lastCompletedDepth = 0;
	// Try opening book first if enabled
	if (useOpeningBook) {
		std::pair<int,int> bookMove = SearchOpeningBook(st);
		if (bookMove.first != -1) {
			g_lastMoveFromBook = true;
			return bookMove; // Found move in opening book
		}
		// No book move found, fall through to engine
	}
	
	// Run the specified engine
	switch (type) {
		case EngineType::Human: return {-1,-1}; // calling code should avoid invoking engines for human players
		case EngineType::Minimax: {
			ResetSearchHeuristics();
			auto mv = MinimaxChooseMove(st, searchDepth);
			g_lastCompletedDepth = searchDepth;
			return mv;
		}
		case EngineType::MinimaxIterative: return MinimaxChooseMoveIterative(st, searchDepth, timeLimitMs, g_softLimitMs);
	    case EngineType::Random: return RandomChooseMove(st);
	    case EngineType::MonteCarlo: return MonteCarloChooseMove(st, mcIterations, /*seed*/0, /*playoutDepth*/200);
		default: return {-1,-1};
	}
}