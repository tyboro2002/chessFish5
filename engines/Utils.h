#pragma once
// Simple material values
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include "../Board.h"

//static int g_isolatedPawnPenalty = 10;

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
        constexpr uint64_t FILE_A = 0x0101010101010101ULL, FILE_H = 0x8080808080808080ULL;
        // squares next to the king; masks stop the sideways shifts wrapping to the other edge
        uint64_t kingZone = king | (king << 8) | (king >> 8) | ((king << 1) & ~FILE_A) | ((king >> 1) & ~FILE_H);
        return __builtin_popcountll(kingZone & ~pawns);
    };

    score -= 20 * countKingExposure(bb.whiteKing, bb.whitePawns);
    score += 20 * countKingExposure(bb.blackKing, bb.blackPawns);

    // Endgame "mop-up": when one side is clearly ahead and the other has no pawns, reward driving
    // the losing king to the edge and bringing the winning king closer. Without this the engine
    // can't find mates (like K+Q vs K) that are deeper than its search.
    auto mopUp = [&](uint64_t winKing, uint64_t loseKing) -> int {
        if (!winKing || !loseKing) return 0;
        int w = __builtin_ctzll(winKing), l = __builtin_ctzll(loseKing);
        int lf = l & 7, lr = l >> 3;
        int centerDist = std::max(3 - lf, lf - 4) + std::max(3 - lr, lr - 4); // 0 (center) .. 6 (corner)
        int kingDist = std::abs((w & 7) - lf) + std::abs((w >> 3) - lr);
        return 10 * centerDist + 4 * (14 - kingDist);
    };
    int material = 0;
    material += 320 * popcount(bb.whiteKnights) + 330 * popcount(bb.whiteBishops) + 500 * popcount(bb.whiteRooks) + 900 * popcount(bb.whiteQueens);
    material -= 320 * popcount(bb.blackKnights) + 330 * popcount(bb.blackBishops) + 500 * popcount(bb.blackRooks) + 900 * popcount(bb.blackQueens);
    if (material >= 400 && !bb.blackPawns) score += mopUp(bb.whiteKing, bb.blackKing);
    if (material <= -400 && !bb.whitePawns) score -= mopUp(bb.blackKing, bb.whiteKing);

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

// Killer moves: per remaining depth, the two most recent quiet moves that caused a cutoff.
// Stored as from*256+to+1 (0 = empty).
static constexpr int MAX_KILLER_DEPTH = 64;
static int killerMoves[MAX_KILLER_DEPTH][2] = {};

// History heuristic: how often a quiet move caused a cutoff, weighted by depth
static int historyScores[64][64] = {}; // [from][to]

static inline void ResetSearchHeuristics() {
    std::memset(killerMoves, 0, sizeof(killerMoves));
    std::memset(historyScores, 0, sizeof(historyScores));
}

static inline int KillerCode(int from, int to) { return from * 256 + to + 1; }

static inline bool IsKillerMove(int depth, int from, int to) {
    if (depth < 0 || depth >= MAX_KILLER_DEPTH) return false;
    int c = KillerCode(from, to);
    return killerMoves[depth][0] == c || killerMoves[depth][1] == c;
}

static inline void UpdateKillerMove(int depth, int from, int to) {
    if (depth < 0 || depth >= MAX_KILLER_DEPTH) return;
    int c = KillerCode(from, to);
    if (killerMoves[depth][0] != c) {
        killerMoves[depth][1] = killerMoves[depth][0];
        killerMoves[depth][0] = c;
    }
}

static inline int GetHistoryScore(int from, int to) {
    return historyScores[from][to];
}

static inline void UpdateHistoryScore(int from, int to, int depth) {
    historyScores[from][to] += depth * depth; // Quadratic depth bonus
    if (historyScores[from][to] > (1 << 20)) {
        // keep values bounded: halve the whole table
        for (auto &row : historyScores) for (int &h : row) h /= 2;
    }
}
