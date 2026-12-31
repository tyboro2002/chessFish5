#pragma once
#include <cstdint>
#include "BoardConstants.h"   // FILE_A..H, RANK_1..8, SQ_A1..SQ_H8
#include <cstring>
#include <vector>
#include <unordered_map>
#include "nnue/NetSize.h"   // nnue::H: the size of the NNUE accumulator below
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

// Zobrist keys of the positions since the last pawn move or capture (the only ones that can
// repeat), used for 3-fold repetition. The last entry is the current position.
//
// Works like a std::vector<uint64_t> for everything the engine uses (push_back, back, clear,
// empty, size, [] and range-for), but the keys live inside GameState itself: copying a GameState
// copies only the keys in use and never allocates memory. That matters because the search and
// the move generator copy the position for every move they try.
struct PositionHistory {
    // A game can have at most 101 positions since the last pawn move or capture (after 100
    // half-moves the 50-move rule ends it), so 128 is always enough.
    static constexpr int CAPACITY = 128;

    PositionHistory() = default;
    PositionHistory(const PositionHistory &other) : count(other.count) {
        std::memcpy(keys, other.keys, count * sizeof(uint64_t));
    }
    PositionHistory &operator=(const PositionHistory &other) {
        if (this != &other) {
            count = other.count;
            std::memcpy(keys, other.keys, count * sizeof(uint64_t));
        }
        return *this;
    }

    bool empty() const { return count == 0; }
    int size() const { return count; }
    void clear() { count = 0; }
    uint64_t back() const { return keys[count - 1]; }
    uint64_t operator[](int i) const { return keys[i]; }
    void push_back(uint64_t key) {
        if (count == CAPACITY) { // can't happen in a legal game; just keep the newest half
            std::memmove(keys, keys + CAPACITY / 2, (CAPACITY - CAPACITY / 2) * sizeof(uint64_t));
            count = CAPACITY - CAPACITY / 2;
        }
        keys[count++] = key;
    }
    const uint64_t *begin() const { return keys; }
    const uint64_t *end() const { return keys + count; }

private:
    int count = 0;
    uint64_t keys[CAPACITY]; // only the first `count` entries are used (and copied)
};

struct GameState {
    Bitboards bitboards; // Your piece bitboards
    bool whiteToMove;
    uint8_t castlingRights; // 4 bits: KQkq
    uint8_t enPassantSquare; // 0 = none, 1-64 = valid square
    uint8_t halfmoveClock;
    uint16_t fullmoveNumber;
    uint64_t zobristHash;   // Optional, for transposition table

    // 3-fold repetition tracking (see PositionHistory above)
    PositionHistory positionHistory;

    // NNUE accumulator cache (phase 7): the first layer for both views (White's, Black's) as int16,
    // valid for the pieces in nnueBoards. A child position is a copy of its parent, so it inherits this.
    mutable int16_t nnueAcc[2][nnue::H];
    mutable Bitboards nnueBoards;
    mutable bool nnueValid = false;
};
