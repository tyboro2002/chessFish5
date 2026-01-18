#pragma once

#include "../Board.h"

// Fast, unconditional move application.
// - Does NOT check move legality.
// - Updates the appropriate piece bitboard, clears destination if capture, toggles side to move,
//   updates halfmove clock and fullmove number.
// - Designed to be very fast (bit operations). Caller must ensure move is legal when needed.
inline void MovePiece(GameState &state, int fromSq, int toSq) {
    if ((unsigned)fromSq >= 64u || (unsigned)toSq >= 64u) return;
    uint64_t fromMask = 1ULL << fromSq;
    uint64_t toMask = 1ULL << toSq;

    Bitboards &bb = state.bitboards;

    // Local castling bits (match GameState::castlingRights encoding)
    constexpr uint8_t CASTLE_WHITE_K = 1 << 0;
    constexpr uint8_t CASTLE_WHITE_Q = 1 << 1;
    constexpr uint8_t CASTLE_BLACK_K = 1 << 2;
    constexpr uint8_t CASTLE_BLACK_Q = 1 << 3;

    // Precompute occupancy to detect captures and moving piece type
    uint64_t preOcc = bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing
                    | bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing;

    bool wasPawn = (bb.whitePawns & fromMask) || (bb.blackPawns & fromMask);
    bool capture = (preOcc & toMask) && ((fromMask & toMask) == 0);

    // Remember piece identities at source to handle castling and rights
    bool fromWasWhiteKing = (bb.whiteKing & fromMask);
    bool fromWasBlackKing = (bb.blackKing & fromMask);
    bool fromWasWhiteRook = (bb.whiteRooks & fromMask);
    bool fromWasBlackRook = (bb.blackRooks & fromMask);

    // Preserve old en-passant target and moving color before mutating bitboards
    uint8_t oldEnPassant = state.enPassantSquare;
    bool movingIsWhite = (bb.whitePawns & fromMask) != 0;

    uint64_t *movedBB = nullptr;
    auto tryMove = [&](uint64_t &pieceBB) -> bool {
        if (pieceBB & fromMask) {
            pieceBB &= ~fromMask;
            pieceBB |= toMask;
            movedBB = &pieceBB;
            return true;
        }
        return false;
    };

    // Try white pieces
    if (tryMove(bb.whitePawns)) goto moved;
    if (tryMove(bb.whiteKnights)) goto moved;
    if (tryMove(bb.whiteBishops)) goto moved;
    if (tryMove(bb.whiteRooks)) goto moved;
    if (tryMove(bb.whiteQueens)) goto moved;
    if (tryMove(bb.whiteKing)) goto moved;

    // Try black pieces
    if (tryMove(bb.blackPawns)) goto moved;
    if (tryMove(bb.blackKnights)) goto moved;
    if (tryMove(bb.blackBishops)) goto moved;
    if (tryMove(bb.blackRooks)) goto moved;
    if (tryMove(bb.blackQueens)) goto moved;
    if (tryMove(bb.blackKing)) goto moved;

    // No piece found on fromSq
    return;

moved:
    // Clear destination bit from all other bitboards except the moved one
    uint64_t clearMask = ~toMask;
    uint64_t *allBBs[] = { &bb.whitePawns, &bb.whiteKnights, &bb.whiteBishops, &bb.whiteRooks, &bb.whiteQueens, &bb.whiteKing,
                           &bb.blackPawns, &bb.blackKnights, &bb.blackBishops, &bb.blackRooks, &bb.blackQueens, &bb.blackKing };
    for (auto p : allBBs) {
        if (p != movedBB) *p &= clearMask;
    }

    // Handle en-passant capture: if a pawn moved to the old en-passant target square
    if (wasPawn && oldEnPassant != 0) {
        int epDest = (int)oldEnPassant - 1;
        if (toSq == epDest) {
            if (movingIsWhite) {
                int capturedSq = toSq - 8;
                uint64_t capMask = 1ULL << capturedSq;
                bb.blackPawns &= ~capMask;
                capture = true;
            } else {
                int capturedSq = toSq + 8;
                uint64_t capMask = 1ULL << capturedSq;
                bb.whitePawns &= ~capMask;
                capture = true;
            }
        }
    }

    // Clear en-passant by default; may be set below for a double pawn push
    state.enPassantSquare = 0;

    // If a pawn double-pushed, set en-passant target square (1-based in GameState)
    if (wasPawn) {
        // detect double push: difference of 16 squares
        int diff = toSq - fromSq;
        if (diff == 16) {
            // white double push; en-passant target is square the pawn passed over
            int ep = fromSq + 8;
            state.enPassantSquare = (uint8_t)(ep + 1);
        } else if (diff == -16) {
            // black double push
            int ep = fromSq - 8;
            state.enPassantSquare = (uint8_t)(ep + 1);
        }
    }

    // Update halfmove clock: reset on pawn move or capture
    if (wasPawn || capture) state.halfmoveClock = 0;
    else state.halfmoveClock++;

    // Castling and castling-rights updates
    // If king moved, clear that side's castling rights and handle rook move for castling
    if (fromWasWhiteKing) {
        // clear white castling rights
        state.castlingRights &= (uint8_t)~(CASTLE_WHITE_K | CASTLE_WHITE_Q);
        // If this was a castle move, move rook accordingly
        if (fromSq == 4 && toSq == 6) {
            // white kingside: move rook h1 (7) to f1 (5)
            bb.whiteRooks &= ~(1ULL << 7);
            bb.whiteRooks |= (1ULL << 5);
        } else if (fromSq == 4 && toSq == 2) {
            // white queenside: move rook a1 (0) to d1 (3)
            bb.whiteRooks &= ~(1ULL << 0);
            bb.whiteRooks |= (1ULL << 3);
        }
    }
    if (fromWasBlackKing) {
        state.castlingRights &= (uint8_t)~(CASTLE_BLACK_K | CASTLE_BLACK_Q);
        if (fromSq == 60 && toSq == 62) {
            // black kingside: h8 (63) -> f8 (61)
            bb.blackRooks &= ~(1ULL << 63);
            bb.blackRooks |= (1ULL << 61);
        } else if (fromSq == 60 && toSq == 58) {
            // black queenside: a8 (56) -> d8 (59)
            bb.blackRooks &= ~(1ULL << 56);
            bb.blackRooks |= (1ULL << 59);
        }
    }

    // If a rook moved from its original square, clear corresponding castling right
    if (fromWasWhiteRook) {
        if (fromSq == 7) state.castlingRights &= (uint8_t)~CASTLE_WHITE_K; // h1 moved
        if (fromSq == 0) state.castlingRights &= (uint8_t)~CASTLE_WHITE_Q; // a1 moved
    }
    if (fromWasBlackRook) {
        if (fromSq == 63) state.castlingRights &= (uint8_t)~CASTLE_BLACK_K; // h8 moved
        if (fromSq == 56) state.castlingRights &= (uint8_t)~CASTLE_BLACK_Q; // a8 moved
    }

    // If capture happened on a rook starting square, clear opponent's castling rights
    if (capture) {
        if (toSq == 7) state.castlingRights &= (uint8_t)~CASTLE_WHITE_K;
        if (toSq == 0) state.castlingRights &= (uint8_t)~CASTLE_WHITE_Q;
        if (toSq == 63) state.castlingRights &= (uint8_t)~CASTLE_BLACK_K;
        if (toSq == 56) state.castlingRights &= (uint8_t)~CASTLE_BLACK_Q;
    }

    // Toggle side to move; increment fullmove after black just moved (i.e., when it becomes white to move)
    state.whiteToMove = !state.whiteToMove;
    if (state.whiteToMove) state.fullmoveNumber += 1;
    
    // Track position for 3-fold repetition (using a simple hash of the position)
    // Reset history on pawn move or capture (irreversible moves)
    if (wasPawn || capture) {
        state.positionHistory.clear();
        state.positionCounts.clear();
    } else {
        // Create a simple hash from the essential position data
        uint64_t posHash = 0;
        // Hash all piece positions
        posHash ^= bb.whitePawns; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.whiteKnights; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.whiteBishops; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.whiteRooks; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.whiteQueens; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.whiteKing; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.blackPawns; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.blackKnights; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.blackBishops; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.blackRooks; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.blackQueens; posHash = (posHash << 1) | (posHash >> 63);
        posHash ^= bb.blackKing; posHash = (posHash << 1) | (posHash >> 63);
        // Include side to move
        if (state.whiteToMove) posHash ^= 0x123456789ABCDEFULL;
        // Include castling rights
        posHash ^= (uint64_t)state.castlingRights << 32;
        // Include en passant square
        posHash ^= (uint64_t)state.enPassantSquare << 40;
        
        state.positionHistory.push_back(posHash);
        state.positionCounts[posHash]++;
    }
    
    // Note: zobristHash not updated here.
}
