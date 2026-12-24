#pragma once
// Search sanity: fixed positions with one clearly right answer, searched to a fixed depth with
// an empty transposition table, so the result is always the same for the same code.
// The checks are written loosely on purpose: they ask "is it mate?" or "is the queen taken?",
// not "is it exactly this move?", so a legitimate change in the search doesn't break them.
#include <iostream>
#include <string>
#include "State.h"                         // TestLog, PlayUci, ForEachRandomPosition
#include "../engines/General.h"            // MinimaxChooseMoveIterative
#include "../engines/TranspositionTable.h" // ClearTranspositionTable

// Search st to exactly `depth` (no time limit) from a clean start: empty table, no killers/history
inline std::pair<int,int> SearchFixedDepth(const GameState &st, int depth) {
    ClearTranspositionTable();
    ResetSearchHeuristics();
    return MinimaxChooseMoveIterative(st, depth, 1000 * 60 * 60);
}

inline std::string MoveName(std::pair<int,int> m) {
    if (m.first < 0) return "(none)";
    const int to = MoveToSq(m.second);
    std::string s = { char('a' + m.first % 8), char('1' + m.first / 8), char('a' + to % 8), char('1' + to / 8) };
    if (m.second > 63) s += MovePromoChar(m.second);
    return s;
}

// Brute force, independent of the engine: can the side to move force mate within n of its moves?
inline bool ForcesMateIn(const GameState &s, int n) {
    for (const auto &m : GenerateAllMoves(s)) {
        GameState a = s; MovePiece(a, m.first, m.second);
        const auto replies = GenerateAllMoves(a);
        if (replies.empty()) { if (IsInCheck(a, a.whiteToMove)) return true; continue; } // mate (stalemate: no)
        if (n == 1) continue;
        bool all = true;
        for (const auto &r : replies) {
            GameState b = a; MovePiece(b, r.first, r.second);
            if (!ForcesMateIn(b, n - 1)) { all = false; break; }
        }
        if (all) return true;
    }
    return false;
}

inline bool RunSearchTests() {
    std::cout << "Running search sanity tests\n";
    TestLog log;
    auto play = [](const GameState &s, std::pair<int,int> m) { GameState a = s; MovePiece(a, m.first, m.second); return a; };
    auto isMate = [](const GameState &a) { return GenerateAllMoves(a).empty() && IsInCheck(a, a.whiteToMove); };

    // mate in 1, for both colours
    for (const char *fen : { "6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", "r5k1/8/8/8/8/8/5PPP/6K1 b - - 0 1" }) {
        const GameState s = FromFen(std::string(fen));
        const auto m = SearchFixedDepth(s, 3);
        log.check(isMate(play(s, m)), std::string("mate in 1 (") + fen + "): played " + MoveName(m) + ", which is not mate");
    }
    // mate in 2 (1.Ra6! bxa6 2.b7#): first checked by brute force, then the engine's move must keep a forced mate
    {
        const GameState s = FromFen("kbK5/pp6/1P6/8/8/8/8/R7 w - - 0 1");
        log.check(ForcesMateIn(s, 2) && !ForcesMateIn(s, 1), "the mate-in-2 position really is a mate in 2 (brute force)");
        const auto m = SearchFixedDepth(s, 5);
        const GameState a = play(s, m);
        bool forced = !GenerateAllMoves(a).empty();
        for (const auto &r : GenerateAllMoves(a)) if (!ForcesMateIn(play(a, r), 1)) { forced = false; break; }
        log.check(forced, "mate in 2: played " + MoveName(m) + ", after which there is no forced mate in 1");
    }
    // a free queen is taken, for both colours
    for (const char *fen : { "4k3/8/8/3q4/8/8/8/3RK3 w - - 0 1", "3rk3/8/8/8/3Q4/8/8/4K3 b - - 0 1" }) {
        const GameState s = FromFen(std::string(fen));
        const auto m = SearchFixedDepth(s, 4);
        const uint64_t queens = s.whiteToMove ? s.bitboards.blackQueens : s.bitboards.whiteQueens;
        log.check((queens >> MoveToSq(m.second)) & 1, std::string("free queen (") + fen + "): played " + MoveName(m) + " instead of taking it");
    }
    // winning side mates instead of stalemating (Qf7 would be stalemate here, Qf8 is mate)
    {
        const GameState s = FromFen("7k/8/6K1/8/8/8/8/5Q2 w - - 0 1");
        const auto m = SearchFixedDepth(s, 4);
        const GameState a = play(s, m);
        log.check(GetEndGameResult(a) != EndGameResult::Stalemate, "stalemate trap: played " + MoveName(m) + ", which is stalemate");
        log.check(isMate(a), "stalemate trap: played " + MoveName(m) + " instead of the mate in 1");
    }
    // the only legal move is found (Kxg2)
    {
        const GameState s = FromFen("7k/8/8/8/8/8/6q1/7K w - - 0 1");
        const auto m = SearchFixedDepth(s, 4);
        log.check(GenerateAllMoves(s).size() == 1 && MoveName(m) == "h1g2", "only legal move: played " + MoveName(m) + ", expected h1g2");
    }
    // no legal moves: no move is returned
    {
        const auto m = SearchFixedDepth(FromFen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3"), 3);
        log.check(m.first == -1, "checkmated side: returned " + MoveName(m) + " instead of no move");
    }
    // the move returned is always one of the legal moves (positions from random games)
    long n = 0, bad = 0;
    std::vector<GameState> sample;
    ForEachRandomPosition(60, 80, [&](const GameState &s) { if (++n % 20 == 0) sample.push_back(s); });
    for (const GameState &s : sample) {
        const auto legal = GenerateAllMoves(s);
        if (legal.empty()) continue;
        const auto m = SearchFixedDepth(s, 3);
        bool found = false;
        for (const auto &l : legal) if (l == m) { found = true; break; }
        if (!found && ++bad <= 3) log.check(false, "illegal move " + MoveName(m) + " in " + ToFen(s));
    }
    log.check(bad == 0, std::to_string(bad) + " of " + std::to_string(sample.size()) + " searches returned an illegal move");
    std::cout << "  (" << sample.size() << " random positions searched to depth 3)\n";
    return log.done("search sanity");
}
