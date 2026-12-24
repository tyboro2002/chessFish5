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

// Inspect the piece on `sq` in `state` and return its possible moves
// Only knights are implemented; other piece fields will be zero.
// Return a single bitboard of legal destination squares for the piece on `sq`.
// Knights are implemented; other pieces return 0.
inline uint64_t GenerateMovesForSquare(const GameState &state, uint8_t sq) {
    if ((unsigned)sq >= 64u) return 0ULL;
    uint64_t mask = 1ULL << sq;
    const Bitboards &bb = state.bitboards;

    // Combine same-side occupancy so we filter out captures of own pieces
    uint64_t whiteOcc = bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing;
    uint64_t blackOcc = bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing;

    // Helper: simulate each candidate move and remove those that leave our king in check
    auto FilterMovesNotLeavingKingInCheck = [&](const GameState &st, int fromSq, uint64_t moves) -> uint64_t {
        if (moves == 0) return (uint64_t)0;

        const bool movingIsWhite = st.whiteToMove;
        const uint64_t ownKing = movingIsWhite ? st.bitboards.whiteKing : st.bitboards.blackKing;
        if (!ownKing) return moves;  // no king: nothing to check
        const int kingSq = __builtin_ctzll(ownKing);
        const uint64_t fromMask = 1ULL << fromSq;
        const bool isKing = (fromSq == kingSq);                 // the moving piece is our king
        const bool isPawn = ((movingIsWhite ? st.bitboards.whitePawns : st.bitboards.blackPawns) & fromMask) != 0;   // the moving piece is one of our pawns

        // ---- shortcut ----
        // A move can only expose our king if: the king moves, the piece stands on a line through our
        // king (it may be pinned), we are in check now, or it is en passant. Otherwise all moves are legal.
        const uint64_t kingLines = rook_moves_magic((uint8_t)kingSq, 0) | bishop_moves_magic((uint8_t)kingSq, 0);
        const bool inCheckNow = IsSquareAttacked(st, (uint8_t)kingSq, !movingIsWhite);   // is our king attacked by the other side right now?
        if (!isKing                                   // not the king itself
            && !(kingLines & fromMask)                 // not on a line through our king (so it cannot be pinned)
            && !inCheckNow                             // we are not in check
            && !(isPawn && st.enPassantSquare))        // not a pawn while en passant is possible
            return moves;                              // then every move of this piece is legal

        // ---- the pieces that could attack our king, and the current occupancy ----
        const Bitboards& b = st.bitboards;
        const uint64_t occ = whiteOcc | blackOcc;                    // all pieces now (from GenerateMovesForSquare)
        const uint64_t eKnights = movingIsWhite ? b.blackKnights : b.whiteKnights;
        const uint64_t eDiag = movingIsWhite ? (b.blackBishops | b.blackQueens) : (b.whiteBishops | b.whiteQueens);
        const uint64_t eOrth = movingIsWhite ? (b.blackRooks | b.blackQueens) : (b.whiteRooks | b.whiteQueens);
        const uint64_t ePawns = movingIsWhite ? b.blackPawns : b.whitePawns;
        const uint64_t eKing = movingIsWhite ? b.blackKing : b.whiteKing;

        // ---- test each remaining move on bitboards only (no copy, no MovePiece) ----
        uint64_t out = (uint64_t)0;
        for (uint64_t m = moves; m; m &= m - 1) {
            const int to = __builtin_ctzll(m);
            const uint64_t toMask = 1ULL << to;

            // the square of a piece we capture: normally 'to', but en passant takes the pawn behind 'to'
            uint64_t capMask = toMask;
            if (isPawn && ((fromSq ^ to) & 7) != 0 && !(occ & toMask))   // a pawn moving diagonally onto an empty square: en passant
                capMask = 1ULL << (movingIsWhite ? to - 8 : to + 8);    // the captured pawn stands behind 'to'

            const uint64_t occAfter = (occ & ~fromMask & ~capMask) | toMask;   // occupancy after the move
            const uint64_t alive = ~capMask;                       // a captured enemy piece attacks nothing anymore
            const int k = isKing ? to : kingSq;                      // where our king stands after the move
            const uint64_t kMask = 1ULL << k;

            // ---- the squares from which an enemy pawn would attack square k ----
            const uint64_t pawnFrom = movingIsWhite
                ? (((kMask << 7) & ~FILE_H) | ((kMask << 9) & ~FILE_A))     // black pawns attack downwards
                : (((kMask >> 7) & ~FILE_A) | ((kMask >> 9) & ~FILE_H));    // white pawns attack upwards

            const bool attacked =
                (KnightAttacks((uint8_t)k) & eKnights & alive)
                || (bishop_moves_magic((uint8_t)k, occAfter) & eDiag & alive)
                || (rook_moves_magic((uint8_t)k, occAfter) & eOrth & alive)
                || (pawnFrom & ePawns & alive)
                || (KingAttacks((uint8_t)k) & eKing);
            if (!attacked) out |= toMask;
        }
        return out;
    };

    bool movingIsWhite = state.whiteToMove;
    if (movingIsWhite) {
        if (bb.whitePawns & mask) {
            uint64_t pm = PawnMoves(state, sq);
            // don't capture own pieces
            uint64_t whiteOcc = bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing;
            pm &= ~whiteOcc;
            return FilterMovesNotLeavingKingInCheck(state, sq, pm);
        }

        if (bb.whiteKnights & mask) {
            uint64_t att = KnightAttacks(sq);
            att &= ~whiteOcc; // don't capture white pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.whiteBishops & mask) {
            uint64_t att = bishop_moves_magic(sq, whiteOcc | blackOcc);
            att &= ~whiteOcc; // don't capture white pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.whiteRooks & mask) {
            uint64_t att = rook_moves_magic(sq, whiteOcc | blackOcc);
            att &= ~whiteOcc; // don't capture white pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.whiteQueens & mask) {
            uint64_t att = bishop_moves_magic(sq, whiteOcc | blackOcc) | rook_moves_magic(sq, whiteOcc | blackOcc);
            att &= ~whiteOcc; // don't capture white pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.whiteKing & mask) {
            uint64_t att = KingAttacks(sq) & ~whiteOcc; // don't capture white pieces
            // Castling: only from e1 (sq 4)
            if (sq == 4) {
                uint64_t occ = whiteOcc | blackOcc;
                bool inCheck = IsSquareAttacked(state, 4, /*byWhite=*/false);
                // Kingside (e1->g1): f1(5), g1(6) empty and not attacked
                if ((state.castlingRights & CASTLE_WHITE_K) && !inCheck) {
                    bool pathEmpty = ( (occ & ((1ULL<<5) | (1ULL<<6))) == 0ULL );
                    if (pathEmpty && !IsSquareAttacked(state, 5, false) && !IsSquareAttacked(state, 6, false)) {
                        att |= (1ULL<<6);
                    }
                }
                // Queenside (e1->c1): d1(3), c1(2), b1(1) empty; d1 and c1 not attacked
                if ((state.castlingRights & CASTLE_WHITE_Q) && !inCheck) {
                    bool pathEmpty = ( (occ & ((1ULL<<3) | (1ULL<<2) | (1ULL<<1))) == 0ULL );
                    if (pathEmpty && !IsSquareAttacked(state, 3, false) && !IsSquareAttacked(state, 2, false)) {
                        att |= (1ULL<<2);
                    }
                }
            }
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }
    } else {
        if (bb.blackPawns & mask) {
            uint64_t pm = PawnMoves(state, sq);
            uint64_t blackOcc = bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing;
            pm &= ~blackOcc;
            return FilterMovesNotLeavingKingInCheck(state, sq, pm);
        }

        if (bb.blackKnights & mask) {
            uint64_t att = KnightAttacks(sq);
            att &= ~blackOcc; // don't capture black pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.blackBishops & mask) {
            uint64_t att = bishop_moves_magic(sq, whiteOcc | blackOcc);
            att &= ~blackOcc; // don't capture black pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.blackRooks & mask) {
            uint64_t att = rook_moves_magic(sq, whiteOcc | blackOcc);
            att &= ~blackOcc; // don't capture black pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.blackQueens & mask) {
            uint64_t att = bishop_moves_magic(sq, whiteOcc | blackOcc) | rook_moves_magic(sq, whiteOcc | blackOcc);
            att &= ~blackOcc; // don't capture black pieces
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }

        if (bb.blackKing & mask) {
            uint64_t att = KingAttacks(sq) & ~blackOcc; // don't capture black pieces
            // Castling: only from e8 (sq 60)
            if (sq == 60) {
                uint64_t occ = whiteOcc | blackOcc;
                bool inCheck = IsSquareAttacked(state, 60, /*byWhite=*/true);
                // Kingside (e8->g8): f8(61), g8(62) empty and not attacked
                if ((state.castlingRights & CASTLE_BLACK_K) && !inCheck) {
                    bool pathEmpty = ( (occ & ((1ULL<<61) | (1ULL<<62))) == 0ULL );
                    if (pathEmpty && !IsSquareAttacked(state, 61, true) && !IsSquareAttacked(state, 62, true)) {
                        att |= (1ULL<<62);
                    }
                }
                // Queenside (e8->c8): d8(59), c8(58), b8(57) empty; d8 and c8 not attacked
                if ((state.castlingRights & CASTLE_BLACK_Q) && !inCheck) {
                    bool pathEmpty = ( (occ & ((1ULL<<59) | (1ULL<<58) | (1ULL<<57))) == 0ULL );
                    if (pathEmpty && !IsSquareAttacked(state, 59, true) && !IsSquareAttacked(state, 58, true)) {
                        att |= (1ULL<<58);
                    }
                }
            }
            return FilterMovesNotLeavingKingInCheck(state, sq, att);
        }
    }

    // Other pieces not implemented yet
    return 0ULL;
}


// Generate every legal move for the side to move as (from, encodedTo) pairs.
// Pawn moves to the last rank are expanded into 4 moves: queen, rook, bishop and knight
// promotion (see EncodePromotion in moving/General.h).
inline void GenerateAllMoves(const GameState &state, std::vector<std::pair<int,int>> &out) {
    out.clear();
    const Bitboards &bb = state.bitboards;
    uint64_t own = state.whiteToMove
        ? (bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing)
        : (bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing);
    uint64_t pawns = bb.whitePawns | bb.blackPawns;
    while (own) {
        int sq = __builtin_ctzll(own);
        own &= own - 1ULL;
        uint64_t m = GenerateMovesForSquare(state, (uint8_t)sq);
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

// Return true if the side to move has at least one legal move
inline bool HasAnyLegalMove(const GameState &state) {
	const Bitboards &bb = state.bitboards;
	bool movingIsWhite = state.whiteToMove;

	// Precompute occupancy masks once
	uint64_t whiteOcc = bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing;
	uint64_t blackOcc = bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing;
	uint64_t allOcc = whiteOcc | blackOcc;

	// Derive own piece masks for side-to-move
	uint64_t ownOcc = movingIsWhite ? whiteOcc : blackOcc;
	uint64_t ownPawns = movingIsWhite ? bb.whitePawns : bb.blackPawns;
	uint64_t ownKnights = movingIsWhite ? bb.whiteKnights : bb.blackKnights;
	uint64_t ownBishops = movingIsWhite ? bb.whiteBishops : bb.blackBishops;
	uint64_t ownRooks = movingIsWhite ? bb.whiteRooks : bb.blackRooks;
	uint64_t ownQueens = movingIsWhite ? bb.whiteQueens : bb.blackQueens;
	uint64_t ownKing = movingIsWhite ? bb.whiteKing : bb.blackKing;

	auto checkMovesForPiece = [&](int fromSq, uint64_t moves)->bool {
		// remove friendly captures (pseudo-legal)
		moves &= ~ownOcc;
		if (moves == 0) return false;
		uint64_t m = moves;
		while (m) {
			int to = __builtin_ctzll(m);
			m &= m - 1ULL;
			GameState s2 = state;
			MovePiece(s2, fromSq, to);
			uint64_t kbb = movingIsWhite ? s2.bitboards.whiteKing : s2.bitboards.blackKing;
			if (!kbb) continue;
			int kingSq = __builtin_ctzll(kbb);
			if (!IsSquareAttacked(s2, kingSq, !movingIsWhite)) return true;
		}
		return false;
	};

	// Pawns
	{
		uint64_t m = ownPawns;
		while (m) {
			uint8_t sq = __builtin_ctzll(m);
			m &= m - 1ULL;
			uint64_t pm = PawnMoves(state, sq);
			if (checkMovesForPiece(sq, pm)) return true;
		}
	}

	// Knights
	{
		uint64_t m = ownKnights;
		while (m) {
			uint8_t sq = __builtin_ctzll(m);
			m &= m - 1ULL;
			uint64_t att = KnightAttacks(sq);
			if (checkMovesForPiece(sq, att)) return true;
		}
	}

	// Bishops
	{
		uint64_t m = ownBishops;
		while (m) {
			uint8_t sq = __builtin_ctzll(m);
			m &= m - 1ULL;
			uint64_t att = bishop_moves_magic(sq, allOcc);
			if (checkMovesForPiece(sq, att)) return true;
		}
	}

	// Rooks
	{
		uint64_t m = ownRooks;
		while (m) {
			uint8_t sq = __builtin_ctzll(m);
			m &= m - 1ULL;
			uint64_t att = rook_moves_magic(sq, allOcc);
			if (checkMovesForPiece(sq, att)) return true;
		}
	}

	// Queens
	{
		uint64_t m = ownQueens;
		while (m) {
			uint8_t sq = __builtin_ctzll(m);
			m &= m - 1ULL;
			uint64_t att = bishop_moves_magic(sq, allOcc) | rook_moves_magic(sq, allOcc);
			if (checkMovesForPiece(sq, att)) return true;
		}
	}

	// King (include castling)
	{
		uint64_t m = ownKing;
		while (m) {
			uint8_t sq = __builtin_ctzll(m);
			m &= m - 1ULL;
			uint64_t att = KingAttacks(sq) & ~ownOcc;
			// Castling: white e1 (4) and black e8 (60)
			if (movingIsWhite && sq == 4) {
				uint64_t occ = allOcc;
				bool inCheck = IsSquareAttacked(state, 4, false);
				if ((state.castlingRights & CASTLE_WHITE_K) && !inCheck) {
					if ((occ & ((1ULL<<5) | (1ULL<<6))) == 0ULL && !IsSquareAttacked(state,5,false) && !IsSquareAttacked(state,6,false))
						att |= (1ULL<<6);
				}
				if ((state.castlingRights & CASTLE_WHITE_Q) && !inCheck) {
					if ((occ & ((1ULL<<3) | (1ULL<<2) | (1ULL<<1))) == 0ULL && !IsSquareAttacked(state,3,false) && !IsSquareAttacked(state,2,false))
						att |= (1ULL<<2);
				}
			} else if (!movingIsWhite && sq == 60) {
				uint64_t occ = allOcc;
				bool inCheck = IsSquareAttacked(state, 60, true);
				if ((state.castlingRights & CASTLE_BLACK_K) && !inCheck) {
					if ((occ & ((1ULL<<61) | (1ULL<<62))) == 0ULL && !IsSquareAttacked(state,61,true) && !IsSquareAttacked(state,62,true))
						att |= (1ULL<<62);
				}
				if ((state.castlingRights & CASTLE_BLACK_Q) && !inCheck) {
					if ((occ & ((1ULL<<59) | (1ULL<<58) | (1ULL<<57))) == 0ULL && !IsSquareAttacked(state,59,true) && !IsSquareAttacked(state,58,true))
						att |= (1ULL<<58);
				}
			}
			if (checkMovesForPiece(sq, att)) return true;
		}
	}

	return false;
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
