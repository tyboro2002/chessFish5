#pragma once
// Zobrist hashing: a 64-bit key per position built by XOR-ing a fixed random number for every
// (piece, square), the side to move, the castling rights and a capturable en-passant file.
// Equal positions always get equal keys; different positions collide only with negligible chance.
#include <cstdint>
#include "Board.h"

namespace zobrist_detail {
    constexpr uint64_t SplitMix64(uint64_t &x) {
        uint64_t z = (x += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    struct Keys {
        uint64_t piece[12][64];
        uint64_t sideToMove;
        uint64_t castling[16];
        uint64_t epFile[8];
    };
    constexpr Keys MakeKeys() {
        Keys k{};
        uint64_t seed = 0xC0FFEE5EEDULL;
        for (int p = 0; p < 12; ++p)
            for (int sq = 0; sq < 64; ++sq) k.piece[p][sq] = SplitMix64(seed);
        k.sideToMove = SplitMix64(seed);
        for (int i = 0; i < 16; ++i) k.castling[i] = SplitMix64(seed);
        for (int i = 0; i < 8; ++i) k.epFile[i] = SplitMix64(seed);
        return k;
    }
}

inline constexpr zobrist_detail::Keys ZOBRIST_KEYS = zobrist_detail::MakeKeys();

// Piece numbers for ZOBRIST_KEYS.piece[number][square]. Use these names instead of bare numbers.
enum ZobristPiece : int {
    Z_WHITE_PAWN, Z_WHITE_KNIGHT, Z_WHITE_BISHOP, Z_WHITE_ROOK, Z_WHITE_QUEEN, Z_WHITE_KING,
    Z_BLACK_PAWN, Z_BLACK_KNIGHT, Z_BLACK_BISHOP, Z_BLACK_ROOK, Z_BLACK_QUEEN, Z_BLACK_KING
};

// The bitboard that belongs to each piece number. This is the ONE place that defines the order:
// ComputeZobrist uses it, and MovePiece can use it too (`bb.*ZOBRIST_BITBOARD[i]`), so the
// incremental hash and the full hash always agree.
inline constexpr uint64_t Bitboards::*ZOBRIST_BITBOARD[12] = {
    &Bitboards::whitePawns, &Bitboards::whiteKnights, &Bitboards::whiteBishops,
    &Bitboards::whiteRooks, &Bitboards::whiteQueens,  &Bitboards::whiteKing,
    &Bitboards::blackPawns, &Bitboards::blackKnights, &Bitboards::blackBishops,
    &Bitboards::blackRooks, &Bitboards::blackQueens,  &Bitboards::blackKing };

// Compile-time check that the names and the table agree (changing one without the other won't compile).
static_assert(ZOBRIST_BITBOARD[Z_WHITE_PAWN]   == &Bitboards::whitePawns);
static_assert(ZOBRIST_BITBOARD[Z_WHITE_KNIGHT] == &Bitboards::whiteKnights);
static_assert(ZOBRIST_BITBOARD[Z_WHITE_BISHOP] == &Bitboards::whiteBishops);
static_assert(ZOBRIST_BITBOARD[Z_WHITE_ROOK]   == &Bitboards::whiteRooks);
static_assert(ZOBRIST_BITBOARD[Z_WHITE_QUEEN]  == &Bitboards::whiteQueens);
static_assert(ZOBRIST_BITBOARD[Z_WHITE_KING]   == &Bitboards::whiteKing);
static_assert(ZOBRIST_BITBOARD[Z_BLACK_PAWN]   == &Bitboards::blackPawns);
static_assert(ZOBRIST_BITBOARD[Z_BLACK_KNIGHT] == &Bitboards::blackKnights);
static_assert(ZOBRIST_BITBOARD[Z_BLACK_BISHOP] == &Bitboards::blackBishops);
static_assert(ZOBRIST_BITBOARD[Z_BLACK_ROOK]   == &Bitboards::blackRooks);
static_assert(ZOBRIST_BITBOARD[Z_BLACK_QUEEN]  == &Bitboards::blackQueens);
static_assert(ZOBRIST_BITBOARD[Z_BLACK_KING]   == &Bitboards::blackKing);

inline uint64_t EpKey(const GameState& st) {
    const Bitboards& bb = st.bitboards;
    // En passant only counts when a pawn of the side to move can actually capture there
    // (FIDE rule for repetitions: otherwise the positions are the same).
    if (st.enPassantSquare) {
        int ep = st.enPassantSquare - 1;
        int file = ep & 7;
        uint64_t capturers = 0;
        if (st.whiteToMove) {
            if (file > 0 && ep >= 9)  capturers |= 1ULL << (ep - 9);
            if (file < 7 && ep >= 7)  capturers |= 1ULL << (ep - 7);
            capturers &= bb.whitePawns;
        }
        else {
            if (file > 0 && ep <= 56) capturers |= 1ULL << (ep + 7);
            if (file < 7 && ep <= 54) capturers |= 1ULL << (ep + 9);
            capturers &= bb.blackPawns;
        }
        if (capturers) return ZOBRIST_KEYS.epFile[file];
    }
    return 0;
}

inline uint64_t ComputeZobrist(const GameState &st) {
    const Bitboards &bb = st.bitboards;
    uint64_t h = 0;
    for (int p = 0; p < 12; ++p) {
        uint64_t b = bb.*ZOBRIST_BITBOARD[p];   // piece number p: see ZOBRIST_BITBOARD above
        while (b) {
            int sq = __builtin_ctzll(b);
            b &= b - 1ULL;
            h ^= ZOBRIST_KEYS.piece[p][sq];
        }
    }
    if (st.whiteToMove) h ^= ZOBRIST_KEYS.sideToMove;
    h ^= ZOBRIST_KEYS.castling[st.castlingRights & 15];
    h ^= EpKey(st);
    return h;
}