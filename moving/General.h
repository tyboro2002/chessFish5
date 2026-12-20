#pragma once

#include "../Board.h"
#include "../Zobrist.h"
#include <cctype>

// Fast, unconditional move application.
// - Does NOT check move legality.
// - Updates the appropriate piece bitboard, clears destination if capture, toggles side to move,
//   updates halfmove clock and fullmove number.
// - Designed to be very fast (bit operations). Caller must ensure move is legal when needed.
// Move encoding used by the engines: bits 0-5 = destination square, bits 6-7 = promotion piece
// (0 = queen, 1 = rook, 2 = bishop, 3 = knight). A queen promotion is therefore just the plain
// square number, so a normal (from,to) pair still works everywhere.
constexpr int MOVE_SQ_MASK = 63;
inline int  MoveToSq(int encodedTo)            { return encodedTo & MOVE_SQ_MASK; }
inline char MovePromoChar(int encodedTo)       { return "qrbn"[(encodedTo >> 6) & 3]; }
inline int  EncodePromotion(int toSq, int idx) { return toSq | ((idx & 3) << 6); }

// promo: piece to promote to when a pawn reaches the last rank ('q','r','b','n', either case).
// If omitted, the piece encoded in toSq is used (queen for a plain square number).
inline void MovePiece(GameState &state, int fromSq, int toSq, char promo = 0) {
    if ((unsigned)fromSq >= 64u || (unsigned)toSq >= 256u) return;
    if (promo == 0) promo = MovePromoChar(toSq);
    toSq = MoveToSq(toSq);

    // Make sure the position before this move is recorded (start of game / FEN / after reset)
    if (state.positionHistory.empty()) {
        uint64_t start = ComputeZobrist(state);
        state.zobristHash = start;
        state.positionHistory.push_back(start);
    }

    // Incremental Zobrist: start from the hash of the position before the move ...
    uint64_t h = state.zobristHash;
    // ... and take off the parts that may change: castling rights and en passant
    h ^= ZOBRIST_KEYS.castling[state.castlingRights & 15];
    h ^= EpKey(state);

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
    // i is the Zobrist piece number (Z_WHITE_PAWN ... Z_BLACK_KING); ZOBRIST_BITBOARD in Zobrist.h
    // gives its bitboard, so this loop always uses the same order as ComputeZobrist.
    for (int i = 0; i < 12; ++i) {
        uint64_t* p = &(bb.*ZOBRIST_BITBOARD[i]);
        if (p == movedBB) {
            // the piece that moves: sticker off fromSq, sticker on toSq
            h ^= ZOBRIST_KEYS.piece[i][fromSq];
            h ^= ZOBRIST_KEYS.piece[i][toSq];
            continue;   // it is the piece that just moved here: not captured, don't clear it
        }
        if (*p & toMask) {            // a piece of this type is still on toSq -> it is being captured
            h ^= ZOBRIST_KEYS.piece[i][toSq];
        }
        *p &= clearMask;              // remove it from the board (what the old loop did)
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
                h ^= ZOBRIST_KEYS.piece[Z_BLACK_PAWN][capturedSq];
            } else {
                int capturedSq = toSq + 8;
                uint64_t capMask = 1ULL << capturedSq;
                bb.whitePawns &= ~capMask;
                capture = true;
                h ^= ZOBRIST_KEYS.piece[Z_WHITE_PAWN][capturedSq];
            }
        }
    }

    // Promotion: replace a pawn that reached the last rank with the chosen piece
    if (wasPawn && (toSq >= 56 || toSq <= 7)) {
        bool white = (bb.whitePawns & toMask) != 0;
        uint64_t &pawns = white ? bb.whitePawns : bb.blackPawns;
        pawns &= ~toMask;
        h ^= ZOBRIST_KEYS.piece[white ? Z_WHITE_PAWN : Z_BLACK_PAWN ][toSq];
        switch (std::tolower((unsigned char)promo)) {
            case 'r': 
                (white ? bb.whiteRooks   : bb.blackRooks)   |= toMask;
                h ^= ZOBRIST_KEYS.piece[white ? Z_WHITE_ROOK : Z_BLACK_ROOK][toSq];
                break;
            case 'b': 
                (white ? bb.whiteBishops : bb.blackBishops) |= toMask; 
                h ^= ZOBRIST_KEYS.piece[white ? Z_WHITE_BISHOP : Z_BLACK_BISHOP][toSq];
                break;
            case 'n': 
                (white ? bb.whiteKnights : bb.blackKnights) |= toMask; 
                h ^= ZOBRIST_KEYS.piece[white ? Z_WHITE_KNIGHT : Z_BLACK_KNIGHT][toSq];
                break;
            default:  
                (white ? bb.whiteQueens  : bb.blackQueens)  |= toMask; 
                h ^= ZOBRIST_KEYS.piece[white ? Z_WHITE_QUEEN : Z_BLACK_QUEEN][toSq];
                break;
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
            h ^= ZOBRIST_KEYS.piece[Z_WHITE_ROOK][7];
            h ^= ZOBRIST_KEYS.piece[Z_WHITE_ROOK][5];
        } else if (fromSq == 4 && toSq == 2) {
            // white queenside: move rook a1 (0) to d1 (3)
            bb.whiteRooks &= ~(1ULL << 0);
            bb.whiteRooks |= (1ULL << 3);
            h ^= ZOBRIST_KEYS.piece[Z_WHITE_ROOK][0];
            h ^= ZOBRIST_KEYS.piece[Z_WHITE_ROOK][3];
        }
    }
    if (fromWasBlackKing) {
        state.castlingRights &= (uint8_t)~(CASTLE_BLACK_K | CASTLE_BLACK_Q);
        if (fromSq == 60 && toSq == 62) {
            // black kingside: h8 (63) -> f8 (61)
            bb.blackRooks &= ~(1ULL << 63);
            bb.blackRooks |= (1ULL << 61);
            h ^= ZOBRIST_KEYS.piece[Z_BLACK_ROOK][63];
            h ^= ZOBRIST_KEYS.piece[Z_BLACK_ROOK][61];
        } else if (fromSq == 60 && toSq == 58) {
            // black queenside: a8 (56) -> d8 (59)
            bb.blackRooks &= ~(1ULL << 56);
            bb.blackRooks |= (1ULL << 59);
            h ^= ZOBRIST_KEYS.piece[Z_BLACK_ROOK][56];
            h ^= ZOBRIST_KEYS.piece[Z_BLACK_ROOK][59];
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
    // Incremental Zobrist: put back the parts we took off at the start, now with the new values
    h ^= ZOBRIST_KEYS.sideToMove;                            // the other side is to move now
    h ^= ZOBRIST_KEYS.castling[state.castlingRights & 15];   // put back the new castling rights
    h ^= EpKey(state);                                       // put back the new en passant square (0 if none)
    
    // Track positions for 3-fold repetition. A pawn move or capture can never be undone, so
    // positions before it can't repeat: start a fresh history there.
    state.zobristHash = h;
    if (wasPawn || capture) state.positionHistory.clear();
    state.positionHistory.push_back(h);
}
