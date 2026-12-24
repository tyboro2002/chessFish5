#pragma once

#include <cstdint>
#include <iostream>
#include <array>
#include <vector>
#include <string>
#include <unordered_set>
#include "../Board.h"
#include "../moving/General.h"
#include "../move_generation/General.h"
#include "../Fen.h"
#include <chrono>
#include <iomanip>

// Simple pop-lsb helper
static inline int PopLsbIndex(uint64_t &bb) {
    if (bb == 0) return -1;
#if defined(__GNUG__)
    int idx = __builtin_ctzll(bb);
#else
    int idx = 0;
    uint64_t tmp = bb;
    while ((tmp & 1ULL) == 0) { tmp >>= 1; ++idx; }
#endif
    bb &= bb - 1ULL;
    return idx;
}

// Test: enumerate all unique root moves for standard starting position; if duplicates found print all moves
static bool RunUniqueRootMovesTest() {
    using std::cout; using std::endl;
    cout << "Running unique-root-moves test (start position)" << endl;

    const GameState start = StartPosition();

    std::vector<std::string> movesOut;
    for (uint8_t sq = 0; sq < 64; ++sq) {
        uint64_t mv = GenerateMovesForSquare(start, sq);
        uint64_t m = mv;
        while (m) {
            int to = PopLsbIndex(m);
            if (to < 0) break;
            int file = sq % 8; int rank = sq / 8;
            int tfile = to % 8; int trank = to / 8;
            char pc = '?';
            const Bitboards &bb = start.bitboards;
            uint64_t mask = 1ULL << sq;
            if (bb.whitePawns & mask) pc = 'P';
            else if (bb.whiteKnights & mask) pc = 'N';
            else if (bb.whiteBishops & mask) pc = 'B';
            else if (bb.whiteRooks & mask) pc = 'R';
            else if (bb.whiteQueens & mask) pc = 'Q';
            else if (bb.whiteKing & mask) pc = 'K';
            std::string s;
            s.push_back(pc);
            s.push_back(' ');
            s.push_back(char('a'+file)); s.push_back(char('1'+rank));
            s.push_back('-');
            s.push_back(char('a'+tfile)); s.push_back(char('1'+trank));
            movesOut.push_back(s);
        }
    }

    std::unordered_set<std::string> uniq;
    bool dup = false;
    for (auto &mv : movesOut) {
        if (uniq.find(mv) != uniq.end()) { dup = true; break; }
        uniq.insert(mv);
    }

    if (dup) {
        cout << "Duplicate moves found — listing all root moves:\n";
        for (auto &mv : movesOut) cout << mv << "\n";
    } else {
        cout << "All root moves unique (count=" << movesOut.size() << ")" << endl;
    }
    return !dup;
}

// Number of legal moves for the side to move, counted from the move bitboards
// (no move list, no MovePiece). A promotion counts as 4 moves (Q, R, B, N),
// just like GenerateAllMoves makes 4 entries for it.
static inline uint64_t CountLegalMoves(const GameState& state) {
    const Bitboards& bb = state.bitboards;
    uint64_t own = state.whiteToMove
        ? (bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing)
        : (bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing);
    const uint64_t pawns = bb.whitePawns | bb.blackPawns;
    const uint64_t lastRanks = RANK_1 | RANK_8;

    uint64_t n = 0;
    while (own) {
        const int sq = __builtin_ctzll(own);
        own &= own - 1ULL;                      // remove that piece from own
        const uint64_t m = GenerateMovesForSquare(state, (uint8_t)sq);
        n += __builtin_popcountll(m);
        if ((pawns >> sq) & 1ULL)                          // the piece on sq is a pawn
            n += 3 * __builtin_popcountll(m & lastRanks);  // a promotion is 4 moves (Q, R, B, N): 1 already counted, 3 extra
    }
    return n;
}

// One move list per ply, reused, so perft doesn't allocate at every node
static std::vector<std::pair<int, int>> g_perftMoves[64];

static uint64_t Perft(GameState& state, int depth, int ply = 0) {
    if (depth == 0) return 1ULL;
    if (depth == 1) return CountLegalMoves(state);
    std::vector<std::pair<int, int>>& moves = g_perftMoves[ply];
    GenerateAllMoves(state, moves);            // fills moves, promotions as 4 moves
    uint64_t nodes = 0;
    for (const auto& mv : moves) {
        GameState s2 = state;
        MovePiece(s2, mv.first, mv.second);   // from-square, to-square (promotion encoded in it)
        nodes += Perft(s2, depth - 1, ply + 1);
    }
    return nodes;
}

// ---- Perft suite: known node counts for positions that test the hard parts of move generation ----
// Values from the Chess Programming Wiki ("Perft Results"). expected[d - 1] = perft(d).
// To add a position: add one line. Depths are kept low enough that the whole suite takes a few seconds.
struct PerftCase { const char *name; const char *fen; std::vector<uint64_t> expected; };
static const PerftCase PERFT_CASES[] = {
    { "start position",         "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
      { 20, 400, 8902, 197281, 4865609, 119060324 } },
    { "Kiwipete (castling, pins, en passant)", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
      { 48, 2039, 97862, 4085603 } },
    { "position 3 (en passant, discovered checks)", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
      { 14, 191, 2812, 43238, 674624, 11030083 } },
    { "position 4 (promotions, checks)", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
      { 6, 264, 9467, 422333, 15833292 } },
    { "position 4 mirrored (same, black to move)", "r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1",
      { 6, 264, 9467, 422333, 15833292 } },
    { "position 5 (promotion with capture)", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
      { 44, 1486, 62379, 2103487 } },
    { "position 6 (quiet middlegame)", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
      { 46, 2079, 89890, 3894594 } },
};

// Runs perft on every position above at every depth listed, prints OK/FAIL and the time.
// Returns true if every count matched.
static bool RunPerftSuite() {
    using std::cout;
    cout << "Running perft suite (" << std::size(PERFT_CASES) << " positions)\n";
    bool ok = true;
    for (const PerftCase &pc : PERFT_CASES) {
        cout << "  " << pc.name << "\n";
        const GameState pos = FromFen(std::string(pc.fen));
        for (size_t d = 1; d <= pc.expected.size(); ++d) {
            GameState s = pos;
            const auto t0 = std::chrono::steady_clock::now();
            const uint64_t nodes = Perft(s, (int)d);
            const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            const bool good = nodes == pc.expected[d - 1];
            if (!good) ok = false;
            cout << "    depth " << d << ": " << nodes;
            if (!good) cout << " (expected " << pc.expected[d - 1] << ")";
            cout << (good ? " [OK]" : " [FAIL]");
            if (sec >= 0.01) cout << "  " << std::fixed << std::setprecision(2) << sec << " s" << std::defaultfloat;
            cout << "\n";
        }
    }
    cout << (ok ? "Perft suite passed.\n" : "Perft suite FAILED.\n");
    return ok;
}

// Test that applying different move types flips the playing side for both colors
static bool RunSideFlipMoveTypesTest() {
    using std::cout; using std::endl;
    cout << "Running side-flip-by-move-type tests" << endl;
    bool ok = true;

    auto mkEmpty = [&]() {
        GameState s{};
        s.bitboards = {};
        s.castlingRights = CASTLE_WHITE_K | CASTLE_WHITE_Q | CASTLE_BLACK_K | CASTLE_BLACK_Q;
        s.enPassantSquare = 0;
        s.halfmoveClock = 0;
        s.fullmoveNumber = 1;
        return s;
    };

    auto checkFlip = [&](GameState s, int from, int to) {
        bool before = s.whiteToMove;
        MovePiece(s, from, to);
        bool after = s.whiteToMove;
        if (after != !before) {
            cout << "FAIL: side did not flip for move " << from << "->" << to << " (before=" << before << ")\n";
            ok = false;
        }
    };

    // --- White scenarios ---
    // 1) Normal pawn move e2->e4 (12->28)
    {
        GameState s = mkEmpty();
        s.bitboards.whitePawns = 1ULL << 12; // e2
        s.whiteToMove = true;
        checkFlip(s, 12, 28);
    }

    // 2) Capture: white rook a1(0) captures pawn a2(8)
    {
        GameState s = mkEmpty();
        s.bitboards.whiteRooks = 1ULL << 0;
        s.bitboards.blackPawns = 1ULL << 8;
        s.whiteToMove = true;
        checkFlip(s, 0, 8);
    }

    // 3) Castling (white kingside): e1(4)->g1(6)
    {
        GameState s = mkEmpty();
        s.bitboards.whiteKing = 1ULL << 4;
        s.bitboards.whiteRooks = 1ULL << 7;
        s.whiteToMove = true;
        s.castlingRights = CASTLE_WHITE_K | CASTLE_WHITE_Q;
        checkFlip(s, 4, 6);
    }

    // 4) En-passant (white captures): black moved d7->d5 earlier, so ep target is d6 (43)
    // white pawn at e5 (36) captures to d6 (43)
    {
        GameState s = mkEmpty();
        s.bitboards.whitePawns = 1ULL << 36; // e5
        s.bitboards.blackPawns = 1ULL << 35; // d5 (will be captured)
        s.enPassantSquare = (uint8_t)(43 + 1); // stored as +1
        s.whiteToMove = true;
        checkFlip(s, 36, 43);
    }

    // 5) Promotion-like move: pawn from e7(52) to e8(60)
    {
        GameState s = mkEmpty();
        s.bitboards.whitePawns = 1ULL << 52;
        s.whiteToMove = true;
        checkFlip(s, 52, 60);
    }

    // 6) Double pawn push white e2(12)->e4(28)
    {
        GameState s = mkEmpty();
        s.bitboards.whitePawns = 1ULL << 12;
        s.whiteToMove = true;
        checkFlip(s, 12, 28);
    }

    // --- Black scenarios ---
    // 1) Normal pawn move e7(52)->e6(44)
    {
        GameState s = mkEmpty();
        s.bitboards.blackPawns = 1ULL << 52;
        s.whiteToMove = false;
        checkFlip(s, 52, 44);
    }

    // 2) Capture: black rook a8(56) captures pawn a7(48)
    {
        GameState s = mkEmpty();
        s.bitboards.blackRooks = 1ULL << 56;
        s.bitboards.whitePawns = 1ULL << 48;
        s.whiteToMove = false;
        checkFlip(s, 56, 48);
    }

    // 3) Castling (black kingside): e8(60)->g8(62)
    {
        GameState s = mkEmpty();
        s.bitboards.blackKing = 1ULL << 60;
        s.bitboards.blackRooks = 1ULL << 63;
        s.whiteToMove = false;
        s.castlingRights = CASTLE_BLACK_K | CASTLE_BLACK_Q;
        checkFlip(s, 60, 62);
    }

    // 4) En-passant (black captures): white double-pushed d2->d4 earlier, ep target is d3 (19)
    // black pawn at e4 (28) captures to d3 (19)
    {
        GameState s = mkEmpty();
        s.bitboards.blackPawns = 1ULL << 28; // e4
        s.bitboards.whitePawns = 1ULL << 27; // d4 (will be captured)
        s.enPassantSquare = (uint8_t)(19 + 1);
        s.whiteToMove = false;
        checkFlip(s, 28, 19);
    }

    // 5) Promotion-like move for black: pawn from e2(12) to e1(4)
    {
        GameState s = mkEmpty();
        s.bitboards.blackPawns = 1ULL << 12;
        s.whiteToMove = false;
        checkFlip(s, 12, 4);
    }

    // 6) Double pawn push black e7(52)->e5(36)
    {
        GameState s = mkEmpty();
        s.bitboards.blackPawns = 1ULL << 52;
        s.whiteToMove = false;
        checkFlip(s, 52, 36);
    }

    cout << (ok ? "Side-flip move-type tests passed." : "Side-flip move-type tests failed.") << endl;
    return ok;
}

// New: tests for HasAnyLegalMove on tricky positions
static bool RunHasAnyLegalMoveTests() {
    using std::cout; using std::endl;
    cout << "Running HasAnyLegalMove tricky-position tests" << endl;
    bool ok = true;

    // small helper to print the board and some state for debugging
    auto PrintBoard = [&](const GameState &s) {
        const Bitboards &bb = s.bitboards;
        cout << "Board (rank 8..1):\n";
        for (int rank = 7; rank >= 0; --rank) {
            cout << (rank + 1) << " ";
            for (int file = 0; file < 8; ++file) {
                uint8_t sq = rank * 8 + file;
                uint64_t mask = 1ULL << sq;
                char pc = '.';
                if (bb.whitePawns & mask) pc = 'P';
                else if (bb.whiteKnights & mask) pc = 'N';
                else if (bb.whiteBishops & mask) pc = 'B';
                else if (bb.whiteRooks & mask) pc = 'R';
                else if (bb.whiteQueens & mask) pc = 'Q';
                else if (bb.whiteKing & mask) pc = 'K';
                else if (bb.blackPawns & mask) pc = 'p';
                else if (bb.blackKnights & mask) pc = 'n';
                else if (bb.blackBishops & mask) pc = 'b';
                else if (bb.blackRooks & mask) pc = 'r';
                else if (bb.blackQueens & mask) pc = 'q';
                else if (bb.blackKing & mask) pc = 'k';
                cout << pc << ' ';
            }
            cout << "\n";
        }
        cout << "  a b c d e f g h\n";
        cout << "Side to move: " << (s.whiteToMove ? "White" : "Black") << "\n";
        cout << "Castling rights:";
        if (s.castlingRights & CASTLE_WHITE_K) cout << " K";
        if (s.castlingRights & CASTLE_WHITE_Q) cout << " Q";
        if (s.castlingRights & CASTLE_BLACK_K) cout << " k";
        if (s.castlingRights & CASTLE_BLACK_Q) cout << " q";
        cout << "\n";
        cout << "En-passant square (raw stored): " << int(s.enPassantSquare) << "\n";
    };

    // Ensure both sides have a king: place on preferred square (e1/e8) or first empty if occupied.
    auto EnsureBothKings = [&](GameState &t) {
        // compute occupancy
        uint64_t occ = t.bitboards.whitePawns | t.bitboards.whiteKnights | t.bitboards.whiteBishops |
                       t.bitboards.whiteRooks | t.bitboards.whiteQueens | t.bitboards.whiteKing |
                       t.bitboards.blackPawns | t.bitboards.blackKnights | t.bitboards.blackBishops |
                       t.bitboards.blackRooks | t.bitboards.blackQueens | t.bitboards.blackKing;
        // helper to place king for side
        auto placeKingIfMissing = [&](bool white, int prefSq) {
            uint64_t &kingBB = white ? t.bitboards.whiteKing : t.bitboards.blackKing;
            if (kingBB) return;
            uint8_t sq = prefSq;
            if (occ & (1ULL<<sq)) {
                sq = -1;
                for (int i = 0; i < 64; ++i) {
                    if (!(occ & (1ULL<<i))) { sq = i; break; }
                }
                if (sq == -1) {
                    // no empty square: forcibly clear prefSq and use it
                    sq = prefSq;
                    uint64_t mask = 1ULL << sq;
                    // clear any piece there
                    t.bitboards.whitePawns &= ~mask; t.bitboards.whiteKnights &= ~mask; t.bitboards.whiteBishops &= ~mask;
                    t.bitboards.whiteRooks &= ~mask; t.bitboards.whiteQueens &= ~mask; t.bitboards.whiteKing &= ~mask;
                    t.bitboards.blackPawns &= ~mask; t.bitboards.blackKnights &= ~mask; t.bitboards.blackBishops &= ~mask;
                    t.bitboards.blackRooks &= ~mask; t.bitboards.blackQueens &= ~mask; t.bitboards.blackKing &= ~mask;
                }
            }
            uint64_t mask = 1ULL << sq;
            // clear any occupant just in case
            t.bitboards.whitePawns &= ~mask; t.bitboards.whiteKnights &= ~mask; t.bitboards.whiteBishops &= ~mask;
            t.bitboards.whiteRooks &= ~mask; t.bitboards.whiteQueens &= ~mask; t.bitboards.whiteKing &= ~mask;
            t.bitboards.blackPawns &= ~mask; t.bitboards.blackKnights &= ~mask; t.bitboards.blackBishops &= ~mask;
            t.bitboards.blackRooks &= ~mask; t.bitboards.blackQueens &= ~mask; t.bitboards.blackKing &= ~mask;
            if (white) t.bitboards.whiteKing = mask; else t.bitboards.blackKing = mask;
            occ |= mask;
        };

        placeKingIfMissing(true, 4);  // white prefer e1 (sq 4)
        placeKingIfMissing(false, 60); // black prefer e8 (sq 60)
    };

    // Helper to report and print board on failure
    auto check = [&](const std::string &name, const GameState &s, bool expect) {
        GameState s2 = s;                  // work on a copy
        EnsureBothKings(s2);               // guarantee both kings present
        bool got = HasAnyLegalMove(s2);
        if (got != expect) {
            cout << "FAIL [" << name << "]: HasAnyLegalMove returned " << got << " expected " << expect << "\n";
            PrintBoard(s2);
            ok = false;
        } else {
            cout << "OK   [" << name << "]\n";
        }
    };

    // A) Known stalemate position
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.blackKing = (1ULL << 63);
        s.bitboards.whiteQueens = (1ULL << 53);
        s.bitboards.whiteKing = (1ULL << 46);
        s.whiteToMove = false;
        s.castlingRights = 0; s.enPassantSquare = 0;
        check("A Stalemate_example", s, false);
    }

    // B) Castling-only scenario
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteKing = (1ULL << 4);
        s.bitboards.whiteRooks = (1ULL << 7);
        s.whiteToMove = true; s.castlingRights = CASTLE_WHITE_K; s.enPassantSquare = 0;
        check("B Castling_available", s, true);
    }

    // C) Pawn single push available
    {
        GameState s{}; s.bitboards = {};
        // keep only the white pawn on e2 and ensure all other piece bitboards are zero
        s.bitboards.whitePawns   = (1ULL << 12);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("C Pawn_single_push", s, true);
    }

    // D) En-passant availability
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whitePawns = (1ULL << 36);
        s.bitboards.blackPawns = (1ULL << 35);
        s.enPassantSquare = (uint8_t)(43 + 1);
        s.whiteToMove = true; s.castlingRights = 0;
        check("D EnPassant_available", s, true);
    }

    // E) Promotion available
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whitePawns = (1ULL << 52);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("E Promotion_available", s, true);
    }

    // F) King isolated moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteKing = (1ULL << 27);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("F King_moves_available", s, true);
    }

    // G) Blocked pawns no moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whitePawns = (1ULL << 12);
        s.bitboards.blackPawns = (1ULL << 20);
        s.bitboards.blackQueens = (1ULL << 27) | (1ULL << 29);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("G Blocked_pawns_no_moves", s, false);
    }

    // H) Black king center moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.blackKing = (1ULL << 35);
        s.whiteToMove = false; s.castlingRights = 0; s.enPassantSquare = 0;
        check("H Black_king_moves_available", s, true);
    }

    // I) In-check but capture attacker
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteKing = (1ULL << 4);
        s.bitboards.whiteKnights = (1ULL << 6);
        s.bitboards.blackRooks = (1ULL << 12);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("I InCheck_capture_to_escape", s, true);
    }

    // J) Simple checkmate example
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.blackKing = (1ULL << 60);
        s.bitboards.whiteQueens = (1ULL << 31);
        s.bitboards.whiteBishops = (1ULL << 26);
        s.bitboards.whiteRooks = (1ULL << 20) | (1ULL << 21);
        s.bitboards.whitePawns = (1ULL << 42);
        s.bitboards.whiteKing = (1ULL << 4);
        s.whiteToMove = false; s.castlingRights = 0; s.enPassantSquare = 0;
        check("J Simple_checkmate_example", s, false);
    }

    // K) Protected pawn before king no moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whitePawns = (1ULL << 52);
        s.bitboards.whiteQueens = (1ULL << 44);
        s.whiteToMove = false; s.castlingRights = 0; s.enPassantSquare = 0;
        check("K Protected_Pawn_no_moves", s, false);
    }

    // L) Close kings (not adjacent) - legal position
    {
        GameState s{}; s.bitboards = {};
        // white king on e1 (sq 4), black king on e3 (file 4, rank 2 -> 4 + 2*8 = 20)
        s.bitboards.whiteKing = (1ULL << 4);
        s.bitboards.blackKing = (1ULL << 20);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("L Close_kings_not_adjacent", s, true);
    }

    // M) Lone queen has moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteKing = (1ULL << 4);
        s.bitboards.whiteQueens = (1ULL << 31);
        s.bitboards.blackKing = (1ULL << 60);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("M Lone_queen_has_moves", s, true);
    }

    // N) Knight has moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteKnights = (1ULL << 1); // b1
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("N Knight_has_moves", s, true);
    }

    // O) Rook has moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteRooks = (1ULL << 0); // a1
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("O Rook_has_moves", s, true);
    }

    // P) Rook completely blocked (no moves)
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteRooks = (1ULL << 27); // d4
        s.bitboards.blackPawns= (1ULL << 43) | (1ULL << 34) | (1ULL << 36);
        s.bitboards.blackQueens = (1ULL << 10) | (1ULL << 14);
        s.bitboards.whitePawns = (1ULL << 35) | (1ULL << 19) | (1ULL << 26) | (1ULL << 28);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("P Rook_blocked_no_moves", s, false);
    }

    // Q) King in check but can move away
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteKing = (1ULL << 4); // e1
        s.bitboards.blackRooks = (1ULL << 12); // e2 checking
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("Q King_in_check_can_escape", s, true);
    }

    // R) Another simple mate (no moves)
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.blackKing = (1ULL << 63); // h8
        s.bitboards.whiteQueens = (1ULL << 54); // g7
        s.bitboards.whiteRooks = (1ULL << 55);  // h7
        s.whiteToMove = false; s.castlingRights = 0; s.enPassantSquare = 0;
        check("R Another_mate_example", s, false);
    }

    // S) Pawn capture available
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whitePawns = (1ULL << 27); // d4
        s.bitboards.blackPawns = (1ULL << 34); // c5
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("S Pawn_capture_available", s, true);
    }

    // T) Pawn on 7th blocked by own piece (no moves)
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whitePawns = (1ULL << 52);
        s.bitboards.blackKnights = (1ULL << 60) | (1ULL << 17) | (1ULL << 18) | (1ULL << 22) | (1ULL << 23);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("T Pawn_promotion_blocked_no_moves", s, false);
    }

    // U) Multiple pieces with moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteRooks = (1ULL << 0);
        s.bitboards.whiteKnights = (1ULL << 1);
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("U Multiple_pieces_have_moves", s, true);
    }

    // V) Queen surrounded by own pieces (no moves)
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteQueens = (1ULL << 0); // a1
        s.bitboards.whiteKing = (1ULL << 1); // b1
        s.bitboards.whitePawns = (1ULL << 8); // a2
        s.bitboards.blackPawns = (1ULL << 16); // a3
        s.bitboards.whiteKnights= (1ULL << 9); // b2
        s.bitboards.blackRooks = (1ULL << 57) | (1ULL << 58); // b8 and c8
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("V Queen_surrounded_no_moves", s, false);
    }

    // W) Queen has moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteQueens = (1ULL << 27); // d4
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("W Queen_has_moves", s, true);
    }

    // X) Did go for way too much queens (no moves)
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.blackKing = (1ULL << 7);
        s.bitboards.whiteKing = (1ULL << 49);
        s.bitboards.whiteQueens = (1ULL << 56) | (1ULL << 57) | (1ULL << 58) | (1ULL << 59) | (1ULL << 60) | (1ULL << 61) | (1ULL << 62);
        s.whiteToMove = false; s.castlingRights = 0; s.enPassantSquare = 0;
        check("X Way_To_Much_Queens_no_moves", s, false);
    }

    // Y) Pawn double push available
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whitePawns = (1ULL << 12); // e2
        s.whiteToMove = true; s.castlingRights = 0; s.enPassantSquare = 0;
        check("Y Pawn_double_push_available", s, true);
    }

    // Z) Only kings, far apart -> side to move has moves
    {
        GameState s{}; s.bitboards = {};
        s.bitboards.whiteKing = (1ULL << 4);
        s.bitboards.blackKing = (1ULL << 60);
        s.whiteToMove = false; s.castlingRights = 0; s.enPassantSquare = 0;
        check("Z Kings_far_apart_black_moves", s, true);
    }

    cout << (ok ? "HasAnyLegalMove tests passed." : "HasAnyLegalMove tests failed.") << endl;
    return ok;
}

// Runs every move-generation test: the perft suite, unique root moves, side flips and
// HasAnyLegalMove. Returns true if all of them passed.
static bool RunGeneralMoveTests() {
    using std::cout; using std::endl;
    cout << "Running move-generation tests" << endl;

    bool all_ok = RunPerftSuite();
    // Run unique-root-moves test and fold result into overall status
    bool unique_ok = RunUniqueRootMovesTest();
    if (!unique_ok) all_ok = false;
    // Run side-flip tests for various move types (both colors)
    bool sideflip_ok = RunSideFlipMoveTypesTest();
    if (!sideflip_ok) all_ok = false;

    // New: run HasAnyLegalMove tricky tests
    bool hasany_ok = RunHasAnyLegalMoveTests();
    if (!hasany_ok) all_ok = false;

    cout << (all_ok ? "All move tests passed." : "Some move tests failed.") << endl;
    return all_ok;
}