#pragma once
// Simple material values
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include "../Board.h"
#include "PeSTO.h"   // piece-square tables (PESTO_MG_TABLE, PESTO_EG_TABLE, ...)

//static int g_isolatedPawnPenalty = 10;

// ---- Passed pawns ----
// For each square: the squares in front of a pawn on it, on its own file and the two neighbouring
// files. The pawn is passed when no enemy pawn stands on any of those squares.
struct PassedMasks { uint64_t white[64], black[64]; };
static constexpr PassedMasks MakePassedMasks() {
    PassedMasks m{};
    for (int sq = 0; sq < 64; ++sq) {
        int f = sq & 7, r = sq >> 3;                 // file 0..7 (a..h), rank 0..7 (1..8)
        uint64_t files = FILE_A << f;                // own file
        if (f > 0) files |= FILE_A << (f - 1);       // add file on the left 
        if (f < 7) files |= FILE_A << (f + 1);       // add file on the right
        uint64_t above = (r < 7) ? (~0ULL << (8 * (r + 1))) : 0;   // all squares on ranks above r
        uint64_t below = (r > 0) ? (~0ULL >> (8 * (8 - r))) : 0;   // all squares on ranks below r
        m.white[sq] = files & above; // white pawns move up
        m.black[sq] = files & below; // black pawns move down
    }
    return m;
}
static constexpr PassedMasks PASSED_MASKS = MakePassedMasks();
// Bonus for a passed pawn, by rank counted from its own side (index 1 = start rank, 6 = one step from promotion).
// Small in the middlegame, large in the endgame: with fewer pieces left, a passed pawn is much harder to stop.
static constexpr int PASSED_MG[8] = { 0, 0,  3,  6, 12, 20, 35, 0 };
static constexpr int PASSED_EG[8] = { 0, 5, 10, 18, 32, 55, 80, 0 };


static inline int EvaluateMaterial(const GameState &st) {
    const Bitboards &bb = st.bitboards;
    int score = 0;

    // PeSTO: middlegame score, endgame score and game phase, added up over all pieces
    int mg = 0, eg = 0, phase = 0;
    auto addPieces = [&](uint64_t pieces, int piece, bool white) {
        while (pieces) {
            int sq = __builtin_ctzll(pieces);   // square of the lowest piece
            pieces &= pieces - 1;               // remove that piece
            int s = white ? sq : (sq ^ 56);     // tables are from White's side: mirror the square for Black
            int sign = white ? 1 : -1;
            mg += sign * (PESTO_MG_VALUE[piece] + PESTO_MG_TABLE[piece][s]);   // middlegame: material + square bonus
            eg += sign * (PESTO_EG_VALUE[piece] + PESTO_EG_TABLE[piece][s]);   // endgame: material + square bonus
            phase += PESTO_PHASE_INC[piece];                                    // how much "middlegame" this piece adds
        }
    };

    addPieces(bb.whitePawns, PESTO_PAWN, true);
    addPieces(bb.whiteKnights, PESTO_KNIGHT, true);
    addPieces(bb.whiteBishops, PESTO_BISHOP, true);
    addPieces(bb.whiteRooks, PESTO_ROOK, true);
    addPieces(bb.whiteQueens, PESTO_QUEEN, true);
    addPieces(bb.whiteKing, PESTO_KING, true);
    addPieces(bb.blackPawns, PESTO_PAWN, false);
    addPieces(bb.blackKnights, PESTO_KNIGHT, false);
    addPieces(bb.blackBishops, PESTO_BISHOP, false);
    addPieces(bb.blackRooks, PESTO_ROOK, false);
    addPieces(bb.blackQueens, PESTO_QUEEN, false);
    addPieces(bb.blackKing, PESTO_KING, false);

    // Passed pawns: a bonus that grows with how far the pawn has advanced
    for (uint64_t p = bb.whitePawns; p; p &= p - 1) {
        int sq = __builtin_ctzll(p);
        if (! (bb.blackPawns & PASSED_MASKS.white[sq])) {
            int r = RankOf(sq);                         // White counts from rank 1: rank 7 is r = 6
            mg += PASSED_MG[r];
            eg += PASSED_EG[r];
        }
    }
    for (uint64_t p = bb.blackPawns; p; p &= p - 1) {
        int sq = __builtin_ctzll(p);
        if (!(bb.whitePawns & PASSED_MASKS.black[sq])) {
            int r = 7 - RankOf(sq);                     // Black counts from rank 8: rank 2 is r = 6
            mg -= PASSED_MG[r];
            eg -= PASSED_EG[r];
        }
    }

    phase = std::min(phase, PESTO_PHASE_MAX);   // an extra queen after promotion must not push it above 24
    score += (mg * phase + eg * (PESTO_PHASE_MAX - phase)) / PESTO_PHASE_MAX;

    auto popcount = [](uint64_t x){ return __builtin_popcountll(x); };

    // Positional evaluation
    auto countIsolatedPawns = [](uint64_t pawns) -> int {
        uint64_t files = FILE_A; // file a, shifted to each file below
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

    // King safety (penalize exposed kings)
    auto countKingExposure = [](uint64_t king, uint64_t pawns) -> int {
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
