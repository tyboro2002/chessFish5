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

inline uint64_t ComputeZobrist(const GameState &st) {
    const Bitboards &bb = st.bitboards;
    const uint64_t pieces[12] = {
        bb.whitePawns, bb.whiteKnights, bb.whiteBishops, bb.whiteRooks, bb.whiteQueens, bb.whiteKing,
        bb.blackPawns, bb.blackKnights, bb.blackBishops, bb.blackRooks, bb.blackQueens, bb.blackKing };
    uint64_t h = 0;
    for (int p = 0; p < 12; ++p) {
        uint64_t b = pieces[p];
        while (b) {
            int sq = __builtin_ctzll(b);
            b &= b - 1ULL;
            h ^= ZOBRIST_KEYS.piece[p][sq];
        }
    }
    if (st.whiteToMove) h ^= ZOBRIST_KEYS.sideToMove;
    h ^= ZOBRIST_KEYS.castling[st.castlingRights & 15];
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
        } else {
            if (file > 0 && ep <= 56) capturers |= 1ULL << (ep + 7);
            if (file < 7 && ep <= 54) capturers |= 1ULL << (ep + 9);
            capturers &= bb.blackPawns;
        }
        if (capturers) h ^= ZOBRIST_KEYS.epFile[file];
    }
    return h;
}
