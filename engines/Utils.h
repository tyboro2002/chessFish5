#pragma once
// Simple material values
#include <cstdint>
#include "../Board.h"

static inline int EvaluateMaterial(const GameState &st) {
    const Bitboards &bb = st.bitboards;
    int score = 0;
    auto popcount = [](uint64_t x){ return __builtin_popcountll(x); };

    // Material evaluation
    score += 100 * (int)popcount(bb.whitePawns);
    score += 320 * (int)popcount(bb.whiteKnights);
    score += 330 * (int)popcount(bb.whiteBishops);
    score += 500 * (int)popcount(bb.whiteRooks);
    score += 900 * (int)popcount(bb.whiteQueens);

    score -= 100 * (int)popcount(bb.blackPawns);
    score -= 320 * (int)popcount(bb.blackKnights);
    score -= 330 * (int)popcount(bb.blackBishops);
    score -= 500 * (int)popcount(bb.blackRooks);
    score -= 900 * (int)popcount(bb.blackQueens);

    // Positional evaluation
    auto countIsolatedPawns = [](uint64_t pawns) -> int {
        uint64_t files = 0x0101010101010101ULL; // mask for each file
        int isolated = 0;
        for (int i = 0; i < 8; ++i) {
            uint64_t fileMask = files << i;
            uint64_t filePawns = pawns & fileMask;
            if (filePawns && !(pawns & (fileMask << 1)) && !(pawns & (fileMask >> 1))) {
                isolated += __builtin_popcountll(filePawns);
            }
        }
        return isolated;
    };

    // Penalize isolated pawns
    score -= 10 * countIsolatedPawns(bb.whitePawns);
    score += 10 * countIsolatedPawns(bb.blackPawns);

    // Bonus for piece activity (central control)
    auto countCentralControl = [](uint64_t pieces) -> int {
        uint64_t centerMask = 0x0000001818000000ULL; // d4, e4, d5, e5
        return __builtin_popcountll(pieces & centerMask);
    };

    score += 5 * countCentralControl(bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens);
    score -= 5 * countCentralControl(bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens);

    // King safety (penalize exposed kings)
    auto countKingExposure = [](uint64_t king, uint64_t pawns) -> int {
        uint64_t kingZone = king | (king << 8) | (king >> 8) | (king << 1) | (king >> 1);
        return __builtin_popcountll(kingZone & ~pawns);
    };

    score -= 20 * countKingExposure(bb.whiteKing, bb.whitePawns);
    score += 20 * countKingExposure(bb.blackKing, bb.blackPawns);

    // Return the total score
    return score;
}

// Return approximate value of the piece occupying square `sq` in position `st`.
// Values are the same scale as EvaluateMaterial (centipawns).
static inline int PieceValueAt(const GameState &st, uint8_t sq) {
    const Bitboards &bb = st.bitboards;
    uint64_t mask = (1ULL << sq);
    if (bb.whitePawns & mask) return 100;
    if (bb.whiteKnights & mask) return 320;
    if (bb.whiteBishops & mask) return 330;
    if (bb.whiteRooks & mask) return 500;
    if (bb.whiteQueens & mask) return 900;
    if (bb.whiteKing & mask) return 10000;

    if (bb.blackPawns & mask) return 100;
    if (bb.blackKnights & mask) return 320;
    if (bb.blackBishops & mask) return 330;
    if (bb.blackRooks & mask) return 500;
    if (bb.blackQueens & mask) return 900;
    if (bb.blackKing & mask) return 10000;
    return 0;
}

// Killer move table: stores moves that caused beta cutoffs in previous searches
static int killerMoves[2][64][64] = {}; // [color][from][to]

// History heuristic table: stores scores for moves based on their effectiveness in previous searches
static int historyScores[64][64] = {}; // [from][to]

// Check if a move is a killer move
static inline bool IsKillerMove(int from, int to) {
    return killerMoves[0][from][to] > 0 || killerMoves[1][from][to] > 0;
}

// Update the killer move table
static inline void UpdateKillerMove(int from, int to) {
    int color = 0; // Assume white to move; adjust based on game state if needed
    killerMoves[color][from][to]++;
}

// Get the history score for a move
static inline int GetHistoryScore(int from, int to) {
    return historyScores[from][to];
}

// Update the history heuristic table
static inline void UpdateHistoryScore(int from, int to, int depth) {
    historyScores[from][to] += depth * depth; // Quadratic depth bonus
}