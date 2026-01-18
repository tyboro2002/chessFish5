#pragma once

#include <cstdint>
#include <limits>
#include <utility>
#include <vector>
#include <algorithm>
#include <tuple>
#include <chrono>
#include "../Board.h"
#include "../move_generation/General.h"
#include "../moving/General.h"
#include "Utils.h"
#include "TranspositionTable.h" // moved TT handling to separate file

// Minimax with alpha-beta pruning: returns score from White's perspective
static int Minimax(const GameState &st, int depth, int alpha, int beta) {
    const int MATE_SCORE = 1000000; // High score for checkmate
    const int MATE_THRESHOLD = MATE_SCORE - 100; // Threshold to detect mate-in-N
    bool movingIsWhite = st.whiteToMove;

    // Transposition table probe
    int originalAlpha = alpha;
    int ttValue = 0;
    if (TTEnabled()) {
        if (TTProbe(st, depth, alpha, beta, ttValue)) return ttValue;
    }

    // Check for 3-fold repetition draw
    if (IsThreefoldRepetition(st)) {
        if (TTEnabled()) TTStore(st, depth, 0, TT_EXACT, -1, -1);
        return 0;
    }

    // Check for endgame conditions
    bool hasAny = false;
    for (uint8_t sq = 0; sq < 64; ++sq) {
        if (GenerateMovesForSquare(st, sq)) { hasAny = true; break; }
    }
    if (!hasAny) {
        int ret;
        if (IsInCheck(st, movingIsWhite)) {
            if (movingIsWhite) ret = -MATE_SCORE + depth; // Mate-in-N for Black
            else ret = MATE_SCORE - depth; // Mate-in-N for White
        } else ret = 0; // Stalemate
        if (TTEnabled()) TTStore(st, depth, ret, TT_EXACT, -1, -1);
        return ret;
    }

    // Leaf node evaluation
    if (depth == 0) {
        int leaf = EvaluateMaterial(st);
        if (TTEnabled()) TTStore(st, depth, leaf, TT_EXACT, -1, -1);
        return leaf;
    }

    // Move ordering and recursive search
    if (movingIsWhite) {
        int best = std::numeric_limits<int>::min() / 2;
        struct ScoredMove { int from; int to; int score; };
        std::vector<ScoredMove> movesList;
        movesList.reserve(64);

        // Generate and score moves
        for (uint8_t sq = 0; sq < 64; ++sq) {
            uint64_t mv = GenerateMovesForSquare(st, sq);
            uint64_t m = mv;
            while (m) {
                int to = __builtin_ctzll(m);
                m &= m - 1ULL;
                int score = 0;
                score += PieceValueAt(st, to); // Prefer captures
                int fromRank = sq / 8; int toRank = to / 8;
                if (fromRank == 6 && toRank == 7) score += 10000; // Promotion bonus
                GameState s2 = st;
                MovePiece(s2, sq, to);
                if (IsInCheck(s2, !movingIsWhite)) score += 5000; // Prioritize checks
                if (IsKillerMove(sq, to)) score += 3000; // Killer move heuristic
                score += GetHistoryScore(sq, to); // History heuristic
                movesList.push_back({sq, to, score});
            }
        }
        std::sort(movesList.begin(), movesList.end(), [](const ScoredMove &a, const ScoredMove &b){ return a.score > b.score; });

        // Search moves
        for (auto &mv : movesList) {
            GameState s2 = st;
            MovePiece(s2, mv.from, mv.to);
            int val = Minimax(s2, depth - 1, alpha, beta);
            if (val > best) best = val;
            if (best > alpha) alpha = best;
            if (alpha >= beta) {
                if (TTEnabled()) TTStore(st, depth, best, TT_LOWER, mv.from, mv.to);
                UpdateKillerMove(mv.from, mv.to);
                UpdateHistoryScore(mv.from, mv.to, depth);
                return best; // Beta cutoff
            }
        }
        if (TTEnabled()) {
            int flag = TT_EXACT;
            if (best <= originalAlpha) flag = TT_UPPER;
            else if (best >= beta) flag = TT_LOWER;
            TTStore(st, depth, best, flag, -1, -1);
        }
        return best;
    } else {
        int best = std::numeric_limits<int>::max() / 2;
        struct ScoredMove { int from; int to; int score; };
        std::vector<ScoredMove> movesList;
        movesList.reserve(64);

        // Generate and score moves
        for (uint8_t sq = 0; sq < 64; ++sq) {
            uint64_t mv = GenerateMovesForSquare(st, sq);
            uint64_t m = mv;
            while (m) {
                int to = __builtin_ctzll(m);
                m &= m - 1ULL;
                int score = 0;
                score += PieceValueAt(st, to);
                int fromRank = sq / 8; int toRank = to / 8;
                if (fromRank == 1 && toRank == 0) score += 10000; // Promotion bonus
                GameState s2 = st;
                MovePiece(s2, sq, to);
                if (IsInCheck(s2, !movingIsWhite)) score += 5000; // Prioritize checks
                if (IsKillerMove(sq, to)) score += 3000; // Killer move heuristic
                score += GetHistoryScore(sq, to); // History heuristic
                movesList.push_back({sq, to, score});
            }
        }
        std::sort(movesList.begin(), movesList.end(), [](const ScoredMove &a, const ScoredMove &b){ return a.score > b.score; });

        // Search moves
        for (auto &mv : movesList) {
            GameState s2 = st;
            MovePiece(s2, mv.from, mv.to);
            int val = Minimax(s2, depth - 1, alpha, beta);
            if (val < best) best = val;
            if (best < beta) beta = best;
            if (alpha >= beta) {
                if (TTEnabled()) TTStore(st, depth, best, TT_UPPER, mv.from, mv.to);
                UpdateKillerMove(mv.from, mv.to);
                UpdateHistoryScore(mv.from, mv.to, depth);
                return best; // Alpha cutoff
            }
        }
        if (TTEnabled()) {
            int flag = TT_EXACT;
            if (best <= originalAlpha) flag = TT_UPPER;
            else if (best >= beta) flag = TT_LOWER;
            TTStore(st, depth, best, flag, -1, -1);
        }
        return best;
    }
}


// Score from side-to-move's perspective (positive means good for side-to-move)
static int ScoreFromSide(const GameState &st, int depth) {
	const int INF = std::numeric_limits<int>::max() / 4;
	int whiteScore = Minimax(st, depth, -INF, INF);
	return st.whiteToMove ? whiteScore : -whiteScore;
}

// Choose move using plain Minimax. Returns pair<fromSq,toSq>, or {-1,-1} if none.
static std::pair<int,int> MinimaxChooseMove(const GameState &st, int depth) {
	int bestFrom = -1, bestTo = -1;
	int bestScore = std::numeric_limits<int>::min() / 2;

	// collect root moves
	std::vector<std::pair<int,int>> moves; // (from,to)
	for (uint8_t sq = 0; sq < 64; ++sq) {
		uint64_t mv = GenerateMovesForSquare(st, sq);
		uint64_t m = mv;
		while (m) {
			int to = __builtin_ctzll(m);
			m &= m - 1ULL;
			moves.emplace_back(sq, to);
		}
	}
	if (moves.empty()) return {-1,-1};

	for (auto &p : moves) {
		int from = p.first;
		int to = p.second;
		GameState s2 = st;
		MovePiece(s2, from, to);
		// Evaluate move from the mover's perspective: ScoreFromSide(s2) is from opponent's
		// perspective, so negate it to get the mover's value, then maximize.
		int valForMover = -ScoreFromSide(s2, depth - 1);
		if (valForMover > bestScore) {
			bestScore = valForMover;
			bestFrom = from; bestTo = to;
		}
	}
    
	if (bestFrom == -1 && !moves.empty()) return moves[0];
	return {bestFrom, bestTo};
}

// Iterative deepening version: searches with increasing depth until time limit
static std::pair<int,int> MinimaxChooseMoveIterative(const GameState &st, int maxDepth = 10, int timeMillis = 5000) {
	auto startTime = std::chrono::steady_clock::now();
	std::pair<int,int> bestMove = {-1, -1};
	int finalDepth = 0;
	int finalScore = 0;
	
	for (int depth = 1; depth <= maxDepth; ++depth) {
		auto currentTime = std::chrono::steady_clock::now();
		auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(currentTime - startTime).count();
		
		// Stop if we're running out of time (leave some buffer for the current iteration)
		if (elapsed > timeMillis - 500 && depth > 1) {
			break;
		}
		
		std::pair<int,int> move = MinimaxChooseMove(st, depth);
		if (move.first != -1) {
			bestMove = move;
			finalDepth = depth;
			
			// Get the score for this move
			GameState s2 = st;
			MovePiece(s2, move.first, move.second);
			finalScore = -ScoreFromSide(s2, depth - 1);
		}
		
		// Check time again after search
		currentTime = std::chrono::steady_clock::now();
		elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(currentTime - startTime).count();
		if (elapsed > timeMillis) {
			break;
		}
	}
	
//	// Print final results
//	if (bestMove.first != -1) {
//		std::cout << "Iterative deepening completed: depth=" << finalDepth
//		          << " move=" << (char)('a' + bestMove.first % 8) << (1 + bestMove.first / 8)
//		          << "->" << (char)('a' + bestMove.second % 8) << (1 + bestMove.second / 8)
//		          << " score=" << finalScore << std::endl;
//	}
	
	return bestMove;
}