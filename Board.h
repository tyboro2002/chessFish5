#pragma once
#include <cstdint>
#include <vector>
#include <unordered_map>
struct Bitboards {
    uint64_t whitePawns;
    uint64_t whiteKnights;
    uint64_t whiteBishops;
    uint64_t whiteRooks;
    uint64_t whiteQueens;
    uint64_t whiteKing;
    uint64_t blackPawns;
    uint64_t blackKnights;
    uint64_t blackBishops;
    uint64_t blackRooks;
    uint64_t blackQueens;
    uint64_t blackKing;
};

struct GameState {
    Bitboards bitboards; // Your piece bitboards
    bool whiteToMove;
    uint8_t castlingRights; // 4 bits: KQkq
    uint8_t enPassantSquare; // 0 = none, 1-64 = valid square
    uint8_t halfmoveClock;
    uint16_t fullmoveNumber;
    uint64_t zobristHash;   // Optional, for transposition table
    
    // 3-fold repetition tracking
    // Zobrist keys of the positions since the last pawn move or capture (the only ones that can
    // repeat). The last entry is the current position. Used for 3-fold repetition.
    std::vector<uint64_t> positionHistory;
};