#pragma once
// Simple material values
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include "../Board.h"
#include "PeSTO.h"   // piece-square tables (PESTO_MG_TABLE, PESTO_EG_TABLE, ...)

//static int g_isolatedPawnPenalty = 10;

// PeSTO value + square bonus in one table per side and piece, made once at compile time:
// [white 0..5, black 6..11][square], black already mirrored and negative. Same numbers as
// adding PESTO_*_VALUE and PESTO_*_TABLE per piece: one lookup instead of four.
struct PestoCombined { int mg[12][64], eg[12][64]; };
static constexpr PestoCombined MakePestoCombined() {
    PestoCombined t{};
    for (int p = 0; p < 6; ++p)
        for (int sq = 0; sq < 64; ++sq) {
            t.mg[p][sq] = PESTO_MG_VALUE[p] + PESTO_MG_TABLE[p][sq];                 // white: as in the tables
            t.eg[p][sq] = PESTO_EG_VALUE[p] + PESTO_EG_TABLE[p][sq];
            t.mg[p + 6][sq] = -(PESTO_MG_VALUE[p] + PESTO_MG_TABLE[p][sq ^ 56]);     // black: mirrored, negative
            t.eg[p + 6][sq] = -(PESTO_EG_VALUE[p] + PESTO_EG_TABLE[p][sq ^ 56]);
        }
    return t;
}
static constexpr PestoCombined PESTO_COMBINED = MakePestoCombined();   // computed by the compiler

static inline int EvaluateMaterial(const GameState &st) {
    const Bitboards &bb = st.bitboards;
    int score = 0;

    // PeSTO: middlegame score, endgame score and game phase, added up over all pieces
    int mg = 0, eg = 0, phase = 0;
    auto addPieces = [&](uint64_t pieces, int piece, bool white) {
        const int t = white ? piece : piece + 6;                            // which combined table
        phase += PESTO_PHASE_INC[piece] * __builtin_popcountll(pieces);   // phase: once per piece type
        while (pieces) {
            int sq = __builtin_ctzll(pieces);   // square of the lowest piece
            pieces &= pieces - 1;               // remove that piece
            mg += PESTO_COMBINED.mg[t][sq];     // middlegame: material + square bonus
            eg += PESTO_COMBINED.eg[t][sq];     // endgame: material + square bonus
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

    phase = std::min(phase, PESTO_PHASE_MAX);   // an extra queen after promotion must not push it above 24
    score += (mg * phase + eg * (PESTO_PHASE_MAX - phase)) / PESTO_PHASE_MAX;

    auto popcount = [](uint64_t x){ return __builtin_popcountll(x); };

    // Positional evaluation
    auto countIsolatedPawns = [](uint64_t pawns) -> int {
        // one bit per file that has a pawn: fold the 8 ranks onto one byte
        uint64_t f = pawns | (pawns >> 32); f |= f >> 16; f |= f >> 8; f &= 0xFF;
        // no pawn on either neighbouring file (the a- and h-file each have only one neighbour)
        const uint64_t neighbours = ((f << 1) | (f >> 1)) & 0xFF;
        const uint64_t isolatedFiles = f & ~neighbours;
        // the pawns on those files: spread the byte to whole files again
        return __builtin_popcountll(pawns & (isolatedFiles * FILE_A));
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
static inline int PieceValueAt(const GameState& st, uint8_t sq) {
    // one test per piece type (both colours together): the value doesn't depend on the colour
    const Bitboards& bb = st.bitboards;
    const uint64_t mask = (1ULL << sq);
    if ((bb.whitePawns | bb.blackPawns) & mask) return 100;
    if ((bb.whiteKnights | bb.blackKnights) & mask) return 320;
    if ((bb.whiteBishops | bb.blackBishops) & mask) return 330;
    if ((bb.whiteRooks | bb.blackRooks) & mask) return 500;
    if ((bb.whiteQueens | bb.blackQueens) & mask) return 900;
    if ((bb.whiteKing | bb.blackKing) & mask) return 10000;
    return 0;
}

// Killer moves: per remaining depth, the two most recent quiet moves that caused a cutoff.
// Stored as from*256+to+1 (0 = empty).
static constexpr int MAX_KILLER_DEPTH = 64;
static int killerMoves[MAX_KILLER_DEPTH][2] = {};

// History heuristic: how often a quiet move caused a cutoff, weighted by depth
static int historyScores[64][64] = {}; // [from][to]

// Countermove: per previous move (from*64+to), the quiet move that refuted it last time (from*64+to+1, 0 = none)
static int counterMoves[64 * 64] = {};

static inline void ResetSearchHeuristics() {
    std::memset(killerMoves, 0, sizeof(killerMoves));
    std::memset(historyScores, 0, sizeof(historyScores));
    std::memset(counterMoves, 0, sizeof(counterMoves));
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

// History penalty: a quiet move that was tried before the move that caused a cutoff did not work here
static inline void PenalizeHistoryScore(int from, int to, int depth) {
    historyScores[from][to] -= depth * depth;
    if (historyScores[from][to] < -(1 << 20))
        for (auto& row : historyScores) for (int& h : row) h /= 2;
}

static inline void UpdateHistoryScore(int from, int to, int depth) {
    historyScores[from][to] += depth * depth; // Quadratic depth bonus
    if (historyScores[from][to] > (1 << 20)) {
        // keep values bounded: halve the whole table
        for (auto &row : historyScores) for (int &h : row) h /= 2;
    }
}
