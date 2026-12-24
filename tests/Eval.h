#pragma once
// Evaluation symmetry: a position and the same position with the colours swapped (board mirrored
// top to bottom, white <-> black, side to move and castling swapped) must get opposite scores.
// EvaluateMaterial scores from White's side, so eval(flipped) must be exactly -eval(position).
// A wrong rank count (r instead of 7 - r), a mask for one colour only or a sign error breaks it.
#include <cstdint>
#include <iostream>
#include <string>
#include "State.h"            // TestLog, ForEachRandomPosition, TestStartFens
#include "../engines/Utils.h" // EvaluateMaterial

// Mirror a bitboard top to bottom: a1 <-> a8, b2 <-> b7, ... (byte swap)
inline uint64_t MirrorRanks(uint64_t b) { return __builtin_bswap64(b); }

inline GameState ColourFlipped(const GameState &s) {
    GameState f = {};
    const Bitboards &a = s.bitboards;
    Bitboards &b = f.bitboards;
    b.whitePawns = MirrorRanks(a.blackPawns);     b.blackPawns = MirrorRanks(a.whitePawns);
    b.whiteKnights = MirrorRanks(a.blackKnights); b.blackKnights = MirrorRanks(a.whiteKnights);
    b.whiteBishops = MirrorRanks(a.blackBishops); b.blackBishops = MirrorRanks(a.whiteBishops);
    b.whiteRooks = MirrorRanks(a.blackRooks);     b.blackRooks = MirrorRanks(a.whiteRooks);
    b.whiteQueens = MirrorRanks(a.blackQueens);   b.blackQueens = MirrorRanks(a.whiteQueens);
    b.whiteKing = MirrorRanks(a.blackKing);       b.blackKing = MirrorRanks(a.whiteKing);
    f.whiteToMove = !s.whiteToMove;
    // KQkq -> kqKQ: white's two bits and black's two bits swap places
    f.castlingRights = (uint8_t)(((s.castlingRights & 3) << 2) | ((s.castlingRights >> 2) & 3));
    f.enPassantSquare = s.enPassantSquare ? (uint8_t)(((s.enPassantSquare - 1) ^ 56) + 1) : 0;
    f.halfmoveClock = s.halfmoveClock;
    f.fullmoveNumber = s.fullmoveNumber;
    return f;
}

inline bool RunEvalSymmetryTests() {
    std::cout << "Running evaluation symmetry tests\n";
    TestLog log;
    // the flip itself must be right, or the test below proves nothing
    log.check(ToFen(ColourFlipped(StartPosition())) == "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1",
              "flipping the start position gives the start position with black to move");
    log.check(EvaluateMaterial(StartPosition()) == 0, "start position scores 0");
    long n = 0, bad = 0;
    auto test = [&](const GameState &s) {
        ++n;
        const int e = EvaluateMaterial(s), f = EvaluateMaterial(ColourFlipped(s));
        if (e != -f && ++bad <= 5)
            log.check(false, "eval " + std::to_string(e) + " but flipped " + std::to_string(f) + " in " + ToFen(s));
    };
    for (const std::string &fen : TestStartFens()) test(FromFen(fen));
    ForEachRandomPosition(1000, 200, test);
    log.check(bad == 0, std::to_string(bad) + " of " + std::to_string(n) + " positions were not symmetric");
    std::cout << "  (" << n << " positions)\n";
    return log.done("evaluation symmetry");
}
