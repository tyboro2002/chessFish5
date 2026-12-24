#pragma once
// Tests for what perft doesn't look at: the Zobrist hash, the bookkeeping after special moves
// (castling, en passant, promotion, clocks), the game-end rules and reading/writing FEN.
// Everything here is deterministic: the random games use a fixed seed.
#include <cstdint>
#include <iostream>
#include <random>
#include <string>
#include <vector>
#include "../Board.h"
#include "../Fen.h"
#include "../Zobrist.h"
#include "../moving/General.h"
#include "../move_generation/General.h"

// One line per check; counts failures so a group can report pass/fail at the end
struct TestLog {
    int failed = 0, passed = 0;
    void check(bool ok, const std::string &what) {
        if (ok) { ++passed; return; }
        ++failed;
        std::cout << "  FAIL " << what << "\n";
    }
    bool done(const char *group) const {
        std::cout << (failed ? "  " : "  ") << group << ": " << passed << " checks passed";
        if (failed) std::cout << ", " << failed << " FAILED";
        std::cout << "\n";
        return failed == 0;
    }
};

// Play a UCI move such as "e2e4" or "b7b8n"
inline void PlayUci(GameState &s, const std::string &uci) {
    const int from = SquareFromName(uci, 0), to = SquareFromName(uci, 2);
    MovePiece(s, from, to, uci.size() >= 5 ? uci[4] : 0);
}

// Positions to start random games from: the start position and the perft positions' FENs
inline std::vector<std::string> TestStartFens() {
    return {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
        "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
        "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
        "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",          // en passant possible at once
    };
}

// Calls visit(state) after every move of `games` random games (fixed seed, so always the same games)
template <class F>
inline void ForEachRandomPosition(int games, int maxPlies, F visit) {
    std::mt19937 rng(12345);
    const auto fens = TestStartFens();
    std::vector<std::pair<int,int>> moves;
    for (int g = 0; g < games; ++g) {
        GameState s = FromFen(fens[g % fens.size()]);
        for (int ply = 0; ply < maxPlies; ++ply) {
            GenerateAllMoves(s, moves);
            if (moves.empty() || s.halfmoveClock >= 100) break;
            const auto mv = moves[rng() % moves.size()];
            MovePiece(s, mv.first, mv.second);
            visit(s);
        }
    }
}

// ---- 1. Zobrist hash: the hash MovePiece keeps must equal the hash computed from scratch ----
inline bool RunZobristTests() {
    std::cout << "Running Zobrist hash tests\n";
    TestLog log;
    long positions = 0, bad = 0;
    ForEachRandomPosition(2000, 200, [&](const GameState &s) {
        ++positions;
        if (s.zobristHash != ComputeZobrist(s)) {
            if (++bad <= 5) log.check(false, "incremental hash differs from ComputeZobrist in " + ToFen(s));
        }
    });
    log.check(bad == 0, std::to_string(bad) + " of " + std::to_string(positions) + " positions had a wrong hash");
    // The same position reached by different move orders must have the same hash
    GameState a = StartPosition(), b = StartPosition();
    for (auto m : { "g1f3", "g8f6", "b1c3", "b8c6" }) PlayUci(a, m);
    for (auto m : { "b1c3", "b8c6", "g1f3", "g8f6" }) PlayUci(b, m);
    log.check(a.zobristHash == b.zobristHash, "transposition (Nf3 Nf6 Nc3 Nc6 / Nc3 Nc6 Nf3 Nf6) gives the same hash");
    // ... and positions that differ only in side to move or castling rights must differ
    GameState w = FromFen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"), bl = FromFen("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1");
    GameState nc = FromFen("r3k2r/8/8/8/8/8/8/R3K2R w - - 0 1");
    log.check(ComputeZobrist(w) != ComputeZobrist(bl), "side to move changes the hash");
    log.check(ComputeZobrist(w) != ComputeZobrist(nc), "castling rights change the hash");
    std::cout << "  (" << positions << " positions from random games)\n";
    return log.done("Zobrist hash");
}

// ---- 2. Bookkeeping after special moves ----
inline bool RunSpecialMoveTests() {
    std::cout << "Running special-move bookkeeping tests\n";
    TestLog log;
    auto after = [](const std::string &fen, std::initializer_list<const char*> moves) {
        GameState s = FromFen(fen);
        for (auto m : moves) PlayUci(s, m);
        return s;
    };
    auto expect = [&](const std::string &name, const GameState &s, const std::string &fen) {
        const std::string got = ToFen(s);
        log.check(got == fen, name + ": got \"" + got + "\", expected \"" + fen + "\"");
    };
    const std::string castle = "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1";
    // castling moves the right rook and removes that side's rights
    expect("white O-O",   after(castle, { "e1g1" }), "r3k2r/8/8/8/8/8/8/R4RK1 b kq - 1 1");
    expect("white O-O-O", after(castle, { "e1c1" }), "r3k2r/8/8/8/8/8/8/2KR3R b kq - 1 1");
    expect("black O-O",   after("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", { "e8g8" }), "r4rk1/8/8/8/8/8/8/R3K2R w KQ - 1 2");
    expect("black O-O-O", after("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", { "e8c8" }), "2kr3r/8/8/8/8/8/8/R3K2R w KQ - 1 2");
    // a king move (not castling) removes both rights; a rook move removes one
    expect("king step",   after(castle, { "e1e2" }), "r3k2r/8/8/8/8/8/4K3/R6R b kq - 1 1");
    expect("rook h1 moves", after(castle, { "h1h2" }), "r3k2r/8/8/8/8/8/7R/R3K3 b Qkq - 1 1");
    expect("rook a1 moves", after(castle, { "a1a2" }), "r3k2r/8/8/8/8/8/R7/4K2R b Kkq - 1 1");
    // capturing a rook on its start square removes the opponent's right too
    expect("Rxa8 (both lose the queenside)", after(castle, { "a1a8" }), "R3k2r/8/8/8/8/8/8/4K2R b Kk - 0 1");
    // en passant square: set after a double push, cleared after the next move
    GameState s = StartPosition();
    PlayUci(s, "e2e4");
    expect("e2e4 sets e3", s, "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
    PlayUci(s, "g8f6");
    expect("next move clears it", s, "rnbqkb1r/pppppppp/5n2/8/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 1 2");
    // en passant capture removes the pawn that passed, for both colours
    expect("white exd6 e.p.", after("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", { "e5d6" }), "4k3/8/3P4/8/8/8/8/4K3 b - - 0 1");
    expect("black dxe3 e.p.", after("4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 1", { "d4e3" }), "4k3/8/8/8/8/4p3/8/4K3 w - - 0 2");
    // promotions: every piece, a capture-promotion, and black
    expect("b8=Q", after("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1", { "b7b8q" }), "1Q2k3/8/8/8/8/8/8/4K3 b - - 0 1");
    expect("b8=R", after("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1", { "b7b8r" }), "1R2k3/8/8/8/8/8/8/4K3 b - - 0 1");
    expect("b8=B", after("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1", { "b7b8b" }), "1B2k3/8/8/8/8/8/8/4K3 b - - 0 1");
    expect("b8=N", after("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1", { "b7b8n" }), "1N2k3/8/8/8/8/8/8/4K3 b - - 0 1");
    expect("bxa8=N (captures the rook, black loses q)", after("r3k3/1P6/8/8/8/8/8/4K3 w q - 0 1", { "b7a8n" }), "N3k3/8/8/8/8/8/8/4K3 b - - 0 1");
    expect("black g1=Q", after("4k3/8/8/8/8/8/6p1/K7 b - - 0 1", { "g2g1q" }), "4k3/8/8/8/8/8/8/K5q1 w - - 0 2");
    // the promotion piece encoded in the move (as GenerateAllMoves makes it) works too
    GameState e = FromFen("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1");
    MovePiece(e, SQ_B7, EncodePromotion(SQ_B8, 3));
    expect("encoded promotion to knight", e, "1N2k3/8/8/8/8/8/8/4K3 b - - 0 1");
    // clocks: halfmove +1 on a quiet piece move, 0 after a pawn move or a capture; fullmove after black
    expect("quiet move", after("4k3/8/8/8/8/8/4P3/R3K3 w - - 7 20", { "a1a2" }), "4k3/8/8/8/8/8/R3P3/4K3 b - - 8 20");
    expect("pawn move", after("4k3/8/8/8/8/8/4P3/R3K3 w - - 7 20", { "e2e3" }), "4k3/8/8/8/8/4P3/8/R3K3 b - - 0 20");
    expect("capture", after("r3k3/8/8/8/8/8/8/R3K3 w - - 7 20", { "a1a8" }), "R3k3/8/8/8/8/8/8/4K3 b - - 0 20");
    expect("fullmove after black", after("4k3/8/8/8/8/8/8/R3K3 b - - 0 20", { "e8d7" }), "8/3k4/8/8/8/8/8/R3K3 w - - 1 21");
    return log.done("special moves");
}

// ---- 3. Game-end rules ----
inline const char *EndName(EndGameResult r) {
    switch (r) {
        case EndGameResult::Ongoing: return "ongoing";
        case EndGameResult::WhiteCheckmated: return "white checkmated";
        case EndGameResult::BlackCheckmated: return "black checkmated";
        case EndGameResult::Stalemate: return "stalemate";
        case EndGameResult::FiftyMoveRule: return "fifty-move rule";
        case EndGameResult::InsufficientMaterial: return "insufficient material";
        case EndGameResult::ThreefoldRepetition: return "threefold repetition";
    }
    return "?";
}
inline bool RunGameEndTests() {
    std::cout << "Running game-end rule tests\n";
    TestLog log;
    auto expect = [&](const std::string &name, const GameState &s, EndGameResult want) {
        const EndGameResult got = GetEndGameResult(s);
        log.check(got == want, name + ": got " + EndName(got) + ", expected " + EndName(want));
    };
    expect("fool's mate", FromFen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3"), EndGameResult::WhiteCheckmated);
    expect("back-rank mate", FromFen("R5k1/5ppp/8/8/8/8/8/6K1 b - - 0 1"), EndGameResult::BlackCheckmated);
    expect("queen stalemate", FromFen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"), EndGameResult::Stalemate);
    expect("start position", StartPosition(), EndGameResult::Ongoing);
    expect("K vs K", FromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1"), EndGameResult::InsufficientMaterial);
    expect("K+B vs K", FromFen("4k3/8/8/8/8/8/8/2B1K3 w - - 0 1"), EndGameResult::InsufficientMaterial);
    expect("K+N vs K", FromFen("4k3/8/8/8/8/8/8/1N2K3 w - - 0 1"), EndGameResult::InsufficientMaterial);
    expect("K+R vs K is not a draw", FromFen("4k3/8/8/8/8/8/8/R3K3 w - - 0 1"), EndGameResult::Ongoing);
    expect("K+P vs K is not a draw", FromFen("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1"), EndGameResult::Ongoing);
    // fifty-move rule: 99 half-moves is not yet a draw, the 100th is
    GameState f = FromFen("4k3/8/8/8/8/8/8/R3K3 w - - 99 60");
    expect("halfmove clock 99", f, EndGameResult::Ongoing);
    PlayUci(f, "a1a2");
    expect("halfmove clock 100", f, EndGameResult::FiftyMoveRule);
    // ... but a checkmate on that 100th half-move counts as a win (FIDE 9.3)
    GameState fm = FromFen("6k1/5ppp/8/8/8/8/8/R5K1 w - - 99 80");
    PlayUci(fm, "a1a8");
    expect("mate on the 100th half-move", fm, EndGameResult::BlackCheckmated);
    // threefold repetition: the start position after two knight round trips has occurred 3 times
    GameState r = StartPosition();
    for (auto m : { "g1f3", "g8f6", "f3g1", "f6g8" }) PlayUci(r, m);
    expect("position seen twice", r, EndGameResult::Ongoing);
    for (auto m : { "g1f3", "g8f6", "f3g1", "f6g8" }) PlayUci(r, m);
    expect("position seen three times", r, EndGameResult::ThreefoldRepetition);
    // a pawn move in between makes the earlier positions impossible to repeat
    GameState p = StartPosition();
    for (auto m : { "g1f3", "g8f6", "f3g1", "f6g8", "e2e3", "e7e6", "g1f3", "g8f6", "f3g1", "f6g8" }) PlayUci(p, m);
    expect("repeats on both sides of a pawn move don't add up", p, EndGameResult::Ongoing);
    return log.done("game-end rules");
}

// ---- 5. FEN: reading and writing give back the same position ----
inline bool RunFenTests() {
    std::cout << "Running FEN tests\n";
    TestLog log;
    for (const std::string &fen : TestStartFens())
        log.check(ToFen(FromFen(fen)) == fen, "FEN in -> out: \"" + fen + "\" came back as \"" + ToFen(FromFen(fen)) + "\"");
    // every field read correctly
    const GameState s = FromFen("r3k2r/8/8/3pP3/8/8/8/R3K2R w Kq d6 13 42");
    log.check(s.bitboards.whiteKing == SquareMask(SQ_E1) && s.bitboards.blackRooks == (SquareMask(SQ_A8) | SquareMask(SQ_H8)), "pieces");
    log.check(s.whiteToMove, "side to move");
    log.check(s.castlingRights == (CASTLE_WHITE_K | CASTLE_BLACK_Q), "castling rights Kq");
    log.check(s.enPassantSquare == SQ_D6 + 1, "en passant square d6 (stored 1-based)");
    log.check(s.halfmoveClock == 13 && s.fullmoveNumber == 42, "halfmove and fullmove clocks");
    log.check(ToFen(StartPosition()) == "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "StartPosition() as FEN");
    // positions after random moves survive the round trip too
    long bad = 0, n = 0;
    ForEachRandomPosition(300, 120, [&](const GameState &g) {
        ++n;
        const GameState back = FromFen(ToFen(g));
        const bool same = std::memcmp(&back.bitboards, &g.bitboards, sizeof(Bitboards)) == 0
            && back.whiteToMove == g.whiteToMove && back.castlingRights == g.castlingRights
            && back.enPassantSquare == g.enPassantSquare && back.halfmoveClock == g.halfmoveClock
            && back.fullmoveNumber == g.fullmoveNumber;
        if (!same && ++bad <= 3) log.check(false, "round trip changed " + ToFen(g));
    });
    log.check(bad == 0, std::to_string(bad) + " of " + std::to_string(n) + " random positions changed in a FEN round trip");
    return log.done("FEN");
}
