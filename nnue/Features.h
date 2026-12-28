#pragma once
// NNUE input features: which of the 768 inputs are "on" for a position, from one side's view.
// Piece order: ZobristPiece (Zobrist.h): 0-5 = white pawn..king, 6-11 = black pawn..king.
// Squares: a1 = 0 ... h8 = 63.
#include <cstdint>
#include "../Board.h"     // GameState, Bitboards
#include "../Zobrist.h"   // ZOBRIST_BITBOARD: piece number -> bitboard

namespace nnue {

    constexpr int NUM_FEATURES = 768;   // 2 colours x 6 piece types x 64 squares
    constexpr int MAX_ACTIVE = 32;      // at most 32 pieces on the board
    constexpr int WHITE = 0, BLACK = 1;

    // Index of one input (0..767) as seen by `perspective` (WHITE or BLACK).
    //   own pieces 0..383, opponent pieces 384..767; the board is flipped (square ^ 56) for Black's view.
    inline constexpr int FeatureIndex(int perspective, int pieceColor, int pieceType, int square) {
        return ((pieceColor == perspective ? 0 : 6) + pieceType) * 64 + (perspective == WHITE ? square : square ^ 56);
    }

    // Writes the indices of all active inputs of `st` from `perspective` into `out` and returns how many.
    inline int ActiveFeatures(const GameState& st, int perspective, int out[MAX_ACTIVE]) {
        int n = 0;
        for (int p = 0; p < 12; ++p){
            const uint64_t bb = st.bitboards.*ZOBRIST_BITBOARD[p];   // squares with piece p on them
            for (int sq = 0; sq < 64; sq++) {
                if (!((bb >> sq) & 1ULL)) continue;                    // no piece p on this square
                out[n++] = FeatureIndex(perspective, p / 6, p % 6, sq);
            }
        }
        return n;
    }

} // namespace nnue