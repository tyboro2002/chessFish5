#pragma once

#include <cstdint>
#include "../Board.h"

// Generate pawn moves (no promotions encoded, en-passant included via GameState.enPassantSquare)
// Returns a bitboard of destination squares for the pawn on `sq` if present, otherwise 0.
inline uint64_t PawnMoves(const GameState &state, uint8_t sq) {
    const Bitboards &bb = state.bitboards;
    uint64_t mask = 1ULL << sq;

    uint64_t whiteOcc = bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing;
    uint64_t blackOcc = bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing;
    uint64_t occAll = whiteOcc | blackOcc;

    uint64_t moves = 0ULL;

    // file / rank masks
    static constexpr uint64_t FILE_A = 0x0101010101010101ULL;
    static constexpr uint64_t FILE_H = 0x8080808080808080ULL;
    static constexpr uint64_t RANK_2 = 0x000000000000FF00ULL; // white double push
    static constexpr uint64_t RANK_7 = 0x00FF000000000000ULL; // black double push

    // White pawn (forward = <<8)
    if (bb.whitePawns & mask) {
        uint64_t one = (mask << 8) & ~occAll;
        if (one) moves |= one;
        // double push only if on rank 2 and single step free
        if ((mask & RANK_2) && one) {
            uint64_t two = (mask << 16) & ~occAll;
            if (two) moves |= two;
        }
        // captures (avoid file wrap)
        uint64_t capL = ((mask & ~FILE_A) << 7) & blackOcc;
        uint64_t capR = ((mask & ~FILE_H) << 9) & blackOcc;
        moves |= (capL | capR);
        // en-passant (compare bitboards)
        if (state.enPassantSquare) {
            uint64_t ep = 1ULL << (int(state.enPassantSquare) - 1);
            if (((mask & ~FILE_A) << 7) & ep) moves |= ep;
            if (((mask & ~FILE_H) << 9) & ep) moves |= ep;
        }
        return moves;
    }

    // Black pawn (forward = >>8)
    if (bb.blackPawns & mask) {
        uint64_t one = (mask >> 8) & ~occAll;
        if (one) moves |= one;
        // double push from rank 7
        if ((mask & RANK_7) && one) {
            uint64_t two = (mask >> 16) & ~occAll;
            if (two) moves |= two;
        }
        // captures (avoid file wrap)
        uint64_t capL = ((mask & ~FILE_A) >> 9) & whiteOcc; // capture towards file-1
        uint64_t capR = ((mask & ~FILE_H) >> 7) & whiteOcc; // capture towards file+1
        moves |= (capL | capR);
        // en-passant
        if (state.enPassantSquare) {
            uint64_t ep = 1ULL << (int(state.enPassantSquare) - 1);
            if (((mask & ~FILE_A) >> 9) & ep) moves |= ep;
            if (((mask & ~FILE_H) >> 7) & ep) moves |= ep;
        }
        return moves;
    }

    return 0ULL;
}