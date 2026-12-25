#pragma once

#include <cstdint>
#include <vector>
#include <utility>
#include "Knight.h"
#include "Pawn.h"
#include "Bishop.h"
#include "Rook.h"
#include "King.h"
#include "../Board.h"
#include "../moving/General.h"

// Castling rights bits in GameState::castlingRights
constexpr uint8_t CASTLE_WHITE_K = 1 << 0;
constexpr uint8_t CASTLE_WHITE_Q = 1 << 1;
constexpr uint8_t CASTLE_BLACK_K = 1 << 2;
constexpr uint8_t CASTLE_BLACK_Q = 1 << 3;

// Check if square `sq` is attacked by side `byWhite` using current occupancy in state
inline bool IsSquareAttacked(const GameState &state, uint8_t sq, bool byWhite) {
	const Bitboards &bb = state.bitboards;
	uint64_t whiteOcc = bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing;
	uint64_t blackOcc = bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing;
	uint64_t occ = whiteOcc | blackOcc;

	// Knights
	if (byWhite) {
		if (bb.whiteKnights & KnightAttacks(sq)) return true;
	} else {
		if (bb.blackKnights & KnightAttacks(sq)) return true;
	}

	// Sliding pieces: bishops/queens
	uint64_t diag = bishop_moves_magic(sq, occ);
	if (byWhite) {
		if (diag & (bb.whiteBishops | bb.whiteQueens)) return true;
	} else {
		if (diag & (bb.blackBishops | bb.blackQueens)) return true;
	}

	// Sliding pieces: rooks/queens
	uint64_t orth = rook_moves_magic(sq, occ);
	if (byWhite) {
		if (orth & (bb.whiteRooks | bb.whiteQueens)) return true;
	} else {
		if (orth & (bb.blackRooks | bb.blackQueens)) return true;
	}

	// Pawns (attacks to sq)
	int f = sq & 7;
	if (byWhite) {
		// White pawns attack from sq-9 and sq-7
		if (f != 0 && sq >= 9 && (bb.whitePawns & (1ULL << (sq - 9)))) return true;
		if (f != 7 && sq >= 7 && (bb.whitePawns & (1ULL << (sq - 7)))) return true;
	} else {
		// Black pawns attack from sq+7 and sq+9
		if (f != 0 && sq <= 55 && (bb.blackPawns & (1ULL << (sq + 7)))) return true;
		if (f != 7 && sq <= 55 && (bb.blackPawns & (1ULL << (sq + 9)))) return true;
	}

	// King
	if (byWhite) {
		if (bb.whiteKing & KingAttacks(sq)) return true;
	} else {
		if (bb.blackKing & KingAttacks(sq)) return true;
	}

	return false;
}

// Endgame detection helpers
enum class EndGameResult {
	Ongoing = 0,
	WhiteCheckmated,
	BlackCheckmated,
	Stalemate,
    FiftyMoveRule,
	InsufficientMaterial,
	ThreefoldRepetition
};

// Return true if the specified side's king is in check
inline bool IsInCheck(const GameState &state, bool white) {
	const Bitboards &bb = state.bitboards;
	uint64_t kbb = white ? bb.whiteKing : bb.blackKing;
    if (!kbb) return false; // defensive: no king
	return IsSquareAttacked(
        state, 
        (uint8_t)__builtin_ctzll(kbb), // this is the square the king is on 
        !white
    );
}

// ---- Facts about a position that every piece needs: computed once per position ----
// GenerateAllMoves, CountLegalMoves and HasAnyLegalMove make one MoveGenContext and pass it to
// GenerateMovesForSquare for every piece, instead of recomputing all of it per piece.
struct MoveGenContext {
    bool white;                  // side to move
    uint64_t whiteOcc, blackOcc, occ, ownOcc;
    int kingSq;                  // own king, -1 if there is none
    bool inCheck;                // own king attacked now
    uint64_t pinned;             // own pieces that stand between our king and an enemy rook/bishop/queen
    uint64_t eKnights, eDiag, eOrth, ePawns, eKing;   // enemy pieces, for the per-move check
};

inline MoveGenContext MakeMoveGenContext(const GameState& state) {
    const Bitboards& bb = state.bitboards;
    MoveGenContext c;
    c.white = state.whiteToMove;
    c.whiteOcc = bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing;
    c.blackOcc = bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing;
    c.occ = c.whiteOcc | c.blackOcc;

    uint64_t ownKing;
    if (c.white) {
        // White to move: Black is the enemy
        c.ownOcc = c.whiteOcc;
        ownKing = bb.whiteKing;
        c.eKnights = bb.blackKnights;
        c.eDiag = bb.blackBishops | bb.blackQueens;
        c.eOrth = bb.blackRooks | bb.blackQueens;
        c.ePawns = bb.blackPawns;
        c.eKing = bb.blackKing;
    }
    else {
        // Black to move: White is the enemy
        c.ownOcc = c.blackOcc;
        ownKing = bb.blackKing;
        c.eKnights = bb.whiteKnights;
        c.eDiag = bb.whiteBishops | bb.whiteQueens;
        c.eOrth = bb.whiteRooks | bb.whiteQueens;
        c.ePawns = bb.whitePawns;
        c.eKing = bb.whiteKing;
    }

    c.kingSq = ownKing ? __builtin_ctzll(ownKing) : -1;
    c.inCheck = c.kingSq >= 0 && IsSquareAttacked(state, (uint8_t)c.kingSq, !c.white);
    c.pinned = 0;
    // Only needed when not in check: in check, every move is checked separately anyway
    if (c.kingSq >= 0 && !c.inCheck) {
        const uint8_t k = (uint8_t)c.kingSq;

        // a) enemy sliders that could pin: rooks/queens on the king's file or rank, bishops/queens
        //    on its diagonals, looking along an EMPTY board (so straight through all pieces)
        uint64_t snipers = (rook_moves_magic(k, 0) & c.eOrth) | (bishop_moves_magic(k, 0) & c.eDiag);

        while (snipers) {
            const int s = __builtin_ctzll(snipers); // the square of the lowest sniper
            snipers &= snipers - 1;   // remove that sniper from the set

            // c) is it on the same file or rank as the king (straight), or on a diagonal?
            const bool straight = (s & 7) == (k & 7) || (s >> 3) == (k >> 3);

            // d) the squares strictly between king and sniper
            const uint64_t between = straight ? rook_moves_magic(k, 1ULL << s) & rook_moves_magic((uint8_t)s, 1ULL << k) : bishop_moves_magic(k, 1ULL << s) & bishop_moves_magic((uint8_t)s, 1ULL << k);

            // e) the pieces standing on those squares (any colour)
            const uint64_t blockers = c.occ & between;

            // f) exactly one blocker, and it is ours: pinned
            if (blockers && !(blockers & (blockers - 1)) && (blockers & c.ownOcc)) c.pinned |= blockers;
        }
    }
    return c;
}

// Inspect the piece on `sq` in `state` and return its legal moves, using the facts about the
// position in `c` (made once per position by MakeMoveGenContext).
// Return a single bitboard of legal destination squares for the piece on `sq`.
// Returns 0 for an empty square or a piece of the side not to move.
// A piece that is not pinned, while not in check (and no en passant), needs no per-move check:
// all its moves are legal. Only the king, pinned pieces, positions in check and en passant
// test every move separately.
inline uint64_t GenerateMovesForSquare(const GameState& state, uint8_t sq, const MoveGenContext& c, uint64_t targets = ~0ULL) {
    if ((unsigned)sq >= 64u) return 0ULL;
    uint64_t mask = 1ULL << sq;
    const Bitboards& bb = state.bitboards;

    // Helper: simulate each candidate move and remove those that leave our king in check
    auto FilterMovesNotLeavingKingInCheck = [&](const GameState& st, int fromSq, uint64_t moves) -> uint64_t {
        moves &= targets;                       // only the wanted destinations (e.g. captures): test only those
        if (moves == 0) return (uint64_t)0;

        if (c.kingSq < 0) return moves;  // no king: nothing to check
        const int kingSq = c.kingSq;     // our king (from the context)
        const uint64_t fromMask = 1ULL << fromSq;
        const bool isKing = (fromSq == kingSq);                 // the moving piece is our king
        const bool isPawn = ((c.white ? st.bitboards.whitePawns : st.bitboards.blackPawns) & fromMask) != 0;   // the moving piece is one of our pawns

        // ---- shortcut ----
        // A move can only expose our king if: the king moves, the piece is pinned, we are in check
        // now, or it is en passant. Otherwise all moves are legal.
        if (!isKing                                   // not the king itself
            && !(c.pinned & fromMask)                  // not pinned (see MakeMoveGenContext)
            && !c.inCheck                              // we are not in check
            && !(isPawn && st.enPassantSquare))        // not a pawn while en passant is possible
            return moves;                              // then every move of this piece is legal

        // ---- test each remaining move on bitboards only (no copy, no MovePiece) ----
        uint64_t out = (uint64_t)0;
        for (uint64_t m = moves; m; m &= m - 1) {
            const int to = __builtin_ctzll(m);
            const uint64_t toMask = 1ULL << to;

            // the square of a piece we capture: normally 'to', but en passant takes the pawn behind 'to'
            uint64_t capMask = toMask;
            if (isPawn && ((fromSq ^ to) & 7) != 0 && !(c.occ & toMask))   // a pawn moving diagonally onto an empty square: en passant
                capMask = 1ULL << (c.white ? to - 8 : to + 8);    // the captured pawn stands behind 'to'

            const uint64_t occAfter = (c.occ & ~fromMask & ~capMask) | toMask;   // occupancy after the move
            const uint64_t alive = ~capMask;                       // a captured enemy piece attacks nothing anymore
            const int k = isKing ? to : kingSq;                      // where our king stands after the move
            const uint64_t kMask = 1ULL << k;

            // ---- the squares from which an enemy pawn would attack square k ----
            const uint64_t pawnFrom = c.white
                ? (((kMask << 7) & ~FILE_H) | ((kMask << 9) & ~FILE_A))     // black pawns attack downwards
                : (((kMask >> 7) & ~FILE_A) | ((kMask >> 9) & ~FILE_H));    // white pawns attack upwards

            const bool attacked =
                (KnightAttacks((uint8_t)k) & c.eKnights & alive)
                || (bishop_moves_magic((uint8_t)k, occAfter) & c.eDiag & alive)
                || (rook_moves_magic((uint8_t)k, occAfter) & c.eOrth & alive)
                || (pawnFrom & c.ePawns & alive)
                || (KingAttacks((uint8_t)k) & c.eKing);
            if (!attacked) out |= toMask;
        }
        return out;
        };

    bool movingIsWhite = state.whiteToMove;
    if (movingIsWhite) {
        if (bb.whitePawns & mask) {
            uint64_t pm = PawnMoves(state, sq);
            pm &= ~c.whiteOcc; // don't capture white pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, pm);
        }

        if (bb.whiteKnights & mask) {
            uint64_t att = KnightAttacks(sq);
            att &= ~c.whiteOcc; // don't capture white pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.whiteBishops & mask) {
            uint64_t att = bishop_moves_magic(sq, c.whiteOcc | c.blackOcc);
            att &= ~c.whiteOcc; // don't capture white pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.whiteRooks & mask) {
            uint64_t att = rook_moves_magic(sq, c.whiteOcc | c.blackOcc);
            att &= ~c.whiteOcc; // don't capture white pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.whiteQueens & mask) {
            uint64_t att = bishop_moves_magic(sq, c.whiteOcc | c.blackOcc) | rook_moves_magic(sq, c.whiteOcc | c.blackOcc);
            att &= ~c.whiteOcc; // don't capture white pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.whiteKing & mask) {
            uint64_t att = KingAttacks(sq) & ~c.whiteOcc; // don't capture white pieces
            // Castling: only from e1 (sq 4)
            if (sq == 4 && (targets & ((1ULL << 6) | (1ULL << 2)))) {     // castling only if g1/c1 is wanted
                // Kingside (e1->g1): f1(5), g1(6) empty and not attacked
                if ((state.castlingRights & CASTLE_WHITE_K) && !c.inCheck) {
                    bool pathEmpty = ((c.occ & ((1ULL << 5) | (1ULL << 6))) == 0ULL);
                    if (pathEmpty && !IsSquareAttacked(state, 5, false) && !IsSquareAttacked(state, 6, false)) {
                        att |= (1ULL << 6);
                    }
                }
                // Queenside (e1->c1): d1(3), c1(2), b1(1) empty; d1 and c1 not attacked
                if ((state.castlingRights & CASTLE_WHITE_Q) && !c.inCheck) {
                    bool pathEmpty = ((c.occ & ((1ULL << 3) | (1ULL << 2) | (1ULL << 1))) == 0ULL);
                    if (pathEmpty && !IsSquareAttacked(state, 3, false) && !IsSquareAttacked(state, 2, false)) {
                        att |= (1ULL << 2);
                    }
                }
            }
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }
    }
    else {
        if (bb.blackPawns & mask) {
            uint64_t pm = PawnMoves(state, sq);
            pm &= ~c.blackOcc; // don't capture black pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, pm);
        }

        if (bb.blackKnights & mask) {
            uint64_t att = KnightAttacks(sq);
            att &= ~c.blackOcc; // don't capture black pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.blackBishops & mask) {
            uint64_t att = bishop_moves_magic(sq, c.whiteOcc | c.blackOcc);
            att &= ~c.blackOcc; // don't capture black pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.blackRooks & mask) {
            uint64_t att = rook_moves_magic(sq, c.whiteOcc | c.blackOcc);
            att &= ~c.blackOcc; // don't capture black pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.blackQueens & mask) {
            uint64_t att = bishop_moves_magic(sq, c.whiteOcc | c.blackOcc) | rook_moves_magic(sq, c.whiteOcc | c.blackOcc);
            att &= ~c.blackOcc; // don't capture black pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.blackKing & mask) {
            uint64_t att = KingAttacks(sq) & ~c.blackOcc; // don't capture black pieces
            // Castling: only from e8 (sq 60)
            if (sq == 60 && (targets & ((1ULL << 62) | (1ULL << 58)))) {  // castling only if g8/c8 is wanted
                // Kingside (e8->g8): f8(61), g8(62) empty and not attacked
                if ((state.castlingRights & CASTLE_BLACK_K) && !c.inCheck) {
                    bool pathEmpty = ((c.occ & ((1ULL << 61) | (1ULL << 62))) == 0ULL);
                    if (pathEmpty && !IsSquareAttacked(state, 61, true) && !IsSquareAttacked(state, 62, true)) {
                        att |= (1ULL << 62);
                    }
                }
                // Queenside (e8->c8): d8(59), c8(58), b8(57) empty; d8 and c8 not attacked
                if ((state.castlingRights & CASTLE_BLACK_Q) && !c.inCheck) {
                    bool pathEmpty = ((c.occ & ((1ULL << 59) | (1ULL << 58) | (1ULL << 57))) == 0ULL);
                    if (pathEmpty && !IsSquareAttacked(state, 59, true) && !IsSquareAttacked(state, 58, true)) {
                        att |= (1ULL << 58);
                    }
                }
            }
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }
    }

    // Other pieces not implemented yet
    return 0ULL;
}

// The same for one square on its own: makes the context itself, then calls the version above.
// Use the version with a MoveGenContext when you generate moves for several pieces of one
// position (GenerateAllMoves, CountLegalMoves, HasAnyLegalMove): then the context is made once.
inline uint64_t GenerateMovesForSquare(const GameState &state, uint8_t sq) {
    if ((unsigned)sq >= 64u) return 0ULL;
    return GenerateMovesForSquare(state, sq, MakeMoveGenContext(state));
}


// Generate every legal move for the side to move as (from, encodedTo) pairs.
// Pawn moves to the last rank are expanded into 4 moves: queen, rook, bishop and knight
// promotion (see EncodePromotion in moving/General.h).
inline void GenerateAllMoves(const GameState &state, std::vector<std::pair<int,int>> &out) {
    out.clear();
    const MoveGenContext ctx = MakeMoveGenContext(state);   // once per position
    const Bitboards &bb = state.bitboards;
    uint64_t own = ctx.ownOcc;                               // our pieces (from the context)
    uint64_t pawns = bb.whitePawns | bb.blackPawns;
    while (own) {
        int sq = __builtin_ctzll(own);
        own &= own - 1ULL;
        uint64_t m = GenerateMovesForSquare(state, (uint8_t)sq, ctx);
        bool isPawn = (pawns >> sq) & 1ULL;
        while (m) {
            int to = __builtin_ctzll(m);
            m &= m - 1ULL;
            if (isPawn && (to >= 56 || to <= 7)) {
                for (int p = 0; p < 4; ++p) out.emplace_back(sq, EncodePromotion(to, p));
            } else {
                out.emplace_back(sq, to);
            }
        }
    }
}

inline std::vector<std::pair<int,int>> GenerateAllMoves(const GameState &state) {
    std::vector<std::pair<int,int>> out;
    out.reserve(64);
    GenerateAllMoves(state, out);
    return out;
}

// Only the moves the quiescence search looks at: captures (en passant too), every promotion that
// captures, and queen promotions. Same order as GenerateAllMoves, just without the other moves.
inline void GenerateCapturesAndPromotions(const GameState& state, std::vector<std::pair<int, int>>& out) {
    out.clear();
    const Bitboards& bb = state.bitboards;
    const MoveGenContext ctx = MakeMoveGenContext(state);
    const uint64_t enemy = ctx.occ & ~ctx.ownOcc;   // all pieces minus ours = theirs
    const uint64_t ownPawns = ctx.white ? bb.whitePawns : bb.blackPawns;
    const uint64_t lastRanks = RANK_1 | RANK_8;
    const uint64_t epSquare = state.enPassantSquare ? 1ULL << (state.enPassantSquare - 1) : 0ULL;

    uint64_t own = ctx.ownOcc;
    while (own) {
        const int sq = __builtin_ctzll(own);
        own &= own - 1ULL;
        const bool isPawn = (ownPawns >> sq) & 1ULL;
        // pawns: captures, en passant and promotions; other pieces: only captures
        const uint64_t targets = isPawn ? (enemy | lastRanks | epSquare) : enemy;

        // quick look first: most pieces can't capture anything; skip those without the full call
        const uint64_t from = 1ULL << sq;
        uint64_t reach;
        if (isPawn) {
            // a pawn reaches its two diagonal squares, and straight on only matters for a promotion
            const uint64_t fwd = ctx.white ? (from << 8) : (from >> 8);
            const uint64_t diag = ctx.white ? (((from & ~FILE_A) << 7) | ((from & ~FILE_H) << 9))
                : (((from & ~FILE_A) >> 9) | ((from & ~FILE_H) >> 7));
            reach = diag | (fwd & lastRanks);
        }
        else if ((bb.whiteKnights | bb.blackKnights) & from) reach = KnightAttacks((uint8_t)sq);
        else if ((bb.whiteKing | bb.blackKing) & from) reach = KingAttacks((uint8_t)sq);
        else {
            reach = 0;   // sliders: a queen gets both
            if ((bb.whiteBishops | bb.blackBishops | bb.whiteQueens | bb.blackQueens) & from) reach |= bishop_moves_magic((uint8_t)sq, ctx.occ);
            if ((bb.whiteRooks | bb.blackRooks | bb.whiteQueens | bb.blackQueens) & from) reach |= rook_moves_magic((uint8_t)sq, ctx.occ);
        }
        if (!(reach & targets)) continue;   // nothing to capture or promote: next piece

        uint64_t m = GenerateMovesForSquare(state, (uint8_t)sq, ctx, targets);   // legality checked for these moves only

        while (m) {
            const int to = __builtin_ctzll(m);
            m &= m - 1ULL;
            if (isPawn && (to >= 56 || to <= 7)) {
                if ((sq ^ to) & 7) {
                    for (int p = 0; p < 4; ++p) out.emplace_back(sq, EncodePromotion(to, p));   // capture: all four
                }
                else {
                    out.emplace_back(sq, EncodePromotion(to, 0));                            // straight on: queen only
                }
            }
            else {
                out.emplace_back(sq, to);
            }
        }
    }
}

// Return true if the side to move has at least one legal move: stops at the first piece that
// has one. Not in check: the other pieces first (usually no per-move check needed), the king last.
inline bool HasAnyLegalMove(const GameState& state) {
    const MoveGenContext ctx = MakeMoveGenContext(state);
    const uint64_t king = ctx.kingSq >= 0 ? (1ULL << ctx.kingSq) : 0ULL;
    // in check the king is the most likely to have a move: try it first
    if (ctx.inCheck && GenerateMovesForSquare(state, (uint8_t)ctx.kingSq, ctx)) return true;
    uint64_t own = ctx.ownOcc & ~king;   // all our pieces except the king
    while (own) {
        const int sq = __builtin_ctzll(own);
        own &= own - 1ULL;
        if (GenerateMovesForSquare(state, (uint8_t)sq, ctx)) return true;
    }
    // not in check: the king last
    return !ctx.inCheck && king && GenerateMovesForSquare(state, (uint8_t)ctx.kingSq, ctx);
}

// Heuristic check for insufficient material draws. Conservative: returns true for
// K vs K, K vs K+N, K vs K+B, and no pawns/rooks/queens present and <=1 minor piece total.
inline bool IsInsufficientMaterial(const GameState &state) {
	const Bitboards &bb = state.bitboards;
	// If any pawn, rook or queen exists, material is sufficient
	uint64_t pawns_rooks_queens = bb.whitePawns | bb.blackPawns | bb.whiteRooks | bb.blackRooks | bb.whiteQueens | bb.blackQueens;
	if (pawns_rooks_queens) return false;
    // Count minor pieces (bishops + knights) and gather bishop square colors
    int minorCount = 0;
    int whiteBishops = 0, blackBishops = 0;
    uint64_t minors = bb.whiteBishops | bb.blackBishops | bb.whiteKnights | bb.blackKnights;
    for (uint8_t sq = 0; sq < 64; ++sq) {
        if (minors & (1ULL << sq)) ++minorCount;
        if (bb.whiteBishops & (1ULL << sq)) ++whiteBishops;
        if (bb.blackBishops & (1ULL << sq)) ++blackBishops;
    }
    // K vs K
    if (minorCount == 0) return true;
    // K vs K+N or K vs K+B
    if (minorCount == 1) return true;
    // K+B vs K+B where both bishops are on same color squares: no mating material
    // Determine bishop square colors (0 = light, 1 = dark)
    if (minorCount == 2 && (whiteBishops + blackBishops) == 2) {
        // find bishop squares
        int b1 = -1, b2 = -1;
        for (uint8_t sq = 0; sq < 64; ++sq) {
            if ((bb.whiteBishops | bb.blackBishops) & (1ULL << sq)) {
                if (b1 == -1) b1 = sq; else if (b2 == -1) b2 = sq;
            }
        }
        if (b1 != -1 && b2 != -1) {
            int c1 = ( (b1 / 8) + (b1 % 8) ) & 1;
            int c2 = ( (b2 / 8) + (b2 % 8) ) & 1;
            if (c1 == c2) return true;
        }
    }
    // Other cases (e.g., two knights, bishop+knight vs bishop) are generally sufficient to mate in some rare cases,
    // so conservatively return false (material sufficient)
    return false;
}

// Check if current position has occurred 3 times (3-fold repetition)
inline bool IsThreefoldRepetition(const GameState &state) {
    if (state.positionHistory.empty()) return false;
    
    // Count how often the current position (last entry) occurred since the last irreversible move
    uint64_t currentHash = state.positionHistory.back();
    int count = 0;
    for (uint64_t h : state.positionHistory)
        if (h == currentHash && ++count >= 3) return true;
    return false;
}

// Draw inside the SEARCH: this position already occurred once before (2nd time).
// The game rule needs 3 times, but in the search a position that comes back means
// the line goes in circles, so scoring it as a draw right away is better.
static inline bool IsRepetitionInSearch(const GameState& st) {
    if (st.positionHistory.empty()) return false;
    const uint64_t now = st.positionHistory.back();   // the last entry is this position
    int seen = 0;
    for (uint64_t h : st.positionHistory)
        if (h == now && ++seen >= 2) return true;      // counts this one too, so 2 = seen before
    return false;
}

inline EndGameResult GetEndGameResult(const GameState &state) {
    // Fifty-move rule draw
    // (but a checkmate given on that 100th half-move still counts as a win: FIDE 9.3)
    if (state.halfmoveClock >= 100) {
        if (!HasAnyLegalMove(state) && IsInCheck(state, state.whiteToMove))
            return state.whiteToMove ? EndGameResult::WhiteCheckmated : EndGameResult::BlackCheckmated;
        return EndGameResult::FiftyMoveRule; // treat as draw
    }
    
    // 3-fold repetition draw
    if (IsThreefoldRepetition(state)) return EndGameResult::ThreefoldRepetition;
    
    // Insufficient material is an immediate draw
    if (IsInsufficientMaterial(state)) return EndGameResult::InsufficientMaterial;
	// If side to move has any legal move, game is ongoing
	if (HasAnyLegalMove(state)) return EndGameResult::Ongoing;
	// No legal moves: check whether side to move is in check
	if (state.whiteToMove) {
		if (IsInCheck(state, true)) return EndGameResult::WhiteCheckmated;
		else return EndGameResult::Stalemate;
	} else {
		if (IsInCheck(state, false)) return EndGameResult::BlackCheckmated;
		else return EndGameResult::Stalemate;
	}
}
