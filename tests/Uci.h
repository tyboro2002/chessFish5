#pragma once
// UCI and time management: runs the real UCI loop (RunUCI) in this program, with its input
// taken from a string and its output captured, so no separate engine program is needed.
// The time checks use generous margins: they catch an engine that ignores its time, not 20 ms.
#include <chrono>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "State.h"
#include "../uci/UCIEngine.h"

// Feed `commands` to the UCI loop; returns everything it printed. ms: how long the loop ran.
inline std::string RunUciScript(const std::string &commands, double *ms = nullptr) {
    std::istringstream in(commands);
    std::ostringstream out;
    std::streambuf *oldIn = std::cin.rdbuf(in.rdbuf()), *oldOut = std::cout.rdbuf(out.rdbuf());
    const auto t0 = std::chrono::steady_clock::now();
    RunUCI();                                   // returns at "quit" or at the end of the input
    const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::cin.rdbuf(oldIn); std::cout.rdbuf(oldOut);
    if (ms) *ms = took;
    return out.str();
}

// The move after the last "bestmove" in the output ("" if none)
inline std::string BestMoveIn(const std::string &output) {
    const size_t p = output.rfind("bestmove ");
    if (p == std::string::npos) return "";
    std::istringstream rest(output.substr(p + 9));
    std::string m; rest >> m;
    return m;
}

// Is `uci` (e.g. "e7e8q") one of the legal moves in s, with the promotion letter where needed?
inline bool IsLegalUci(const GameState &s, const std::string &uci) {
    if (uci.size() < 4) return false;
    for (const auto &m : GenerateAllMoves(s)) {
        std::string name = { char('a' + m.first % 8), char('1' + m.first / 8),
                             char('a' + MoveToSq(m.second) % 8), char('1' + MoveToSq(m.second) / 8) };
        if (m.second > 63) name += MovePromoChar(m.second);
        else if (((s.bitboards.whitePawns | s.bitboards.blackPawns) >> m.first & 1) && (MoveToSq(m.second) >= 56 || MoveToSq(m.second) <= 7))
            name += 'q';
        if (name == uci) return true;
    }
    return false;
}

inline bool RunUciTests() {
    std::cout << "Running UCI tests\n";
    TestLog log;
    const bool ttWas = TTEnabled();
    std::string o = RunUciScript("uci\nisready\nquit\n");
    log.check(o.find("id name") != std::string::npos && o.find("uciok") != std::string::npos, "\"uci\" answers with id name ... uciok");
    log.check(o.find("readyok") != std::string::npos, "\"isready\" answers readyok");
    // the table must be on by default when searching (the engine announces "UseTT default true";
    // it switches the table on at every "go"), and off after "setoption name UseTT value false"
    UseTranspositionTable(false);
    RunUciScript("position startpos\ngo depth 1\n");
    log.check(TTEnabled(), "the transposition table is on during a search without any setoption");
    RunUciScript("setoption name UseTT value false\nposition startpos\ngo depth 1\n");
    log.check(!TTEnabled(), "setoption UseTT false switches the table off");
    UseTranspositionTable(ttWas);

    // positions with moves, from startpos and from a FEN; the answer must be legal there
    GameState s = StartPosition();
    for (auto m : { "e2e4", "e7e5", "g1f3" }) PlayUci(s, m);
    std::string bm = BestMoveIn(RunUciScript("position startpos moves e2e4 e7e5 g1f3\ngo depth 3\n"));
    log.check(IsLegalUci(s, bm), "startpos + moves: bestmove " + bm + " is legal (black to move)");
    GameState k = FromFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    PlayUci(k, "e1g1");
    bm = BestMoveIn(RunUciScript("position fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1 moves e1g1\ngo depth 3\n"));
    log.check(IsLegalUci(k, bm), "fen + castling move: bestmove " + bm + " is legal");
    // a promotion is sent with its letter
    bm = BestMoveIn(RunUciScript("position fen 4k3/1P6/8/8/8/8/8/4K3 w - - 0 1\ngo depth 3\n"));
    log.check(bm.size() == 5 && bm.substr(0, 4) == "b7b8", "promotion: bestmove " + bm + " is b7b8 plus a piece letter");
    // a promotion move received from the GUI is played with the right piece
    GameState u = FromFen("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1"); PlayUci(u, "b7b8n");
    bm = BestMoveIn(RunUciScript("position fen 4k3/1P6/8/8/8/8/8/4K3 w - - 0 1 moves b7b8n\ngo depth 2\n"));
    log.check(IsLegalUci(u, bm), "after b7b8n from the GUI: bestmove " + bm + " is legal in the position with a knight on b8");
    // no legal moves
    bm = BestMoveIn(RunUciScript("position fen rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3\ngo depth 2\n"));
    log.check(bm == "0000", "checkmated: bestmove " + bm + " (expected 0000)");
    // ucinewgame resets the position
    bm = BestMoveIn(RunUciScript("position startpos moves e2e4\nucinewgame\ngo depth 2\n"));
    log.check(IsLegalUci(StartPosition(), bm), "ucinewgame: bestmove " + bm + " is legal in the start position");
    // the Hash option resizes the table
    o = RunUciScript("setoption name Hash value 1\nisready\n");
    log.check(o.find("info string hash") != std::string::npos && TT_SIZE * sizeof(TTEntry) <= 1024 * 1024, "setoption Hash 1: table is at most 1 MB");
    RunUciScript("setoption name Hash value " + std::to_string(TT_DEFAULT_MB) + "\n");
    UseTranspositionTable(ttWas);
    return log.done("UCI");
}

inline bool RunTimeTests() {
    std::cout << "Running time management tests\n";
    TestLog log;
    const bool ttWas = TTEnabled();
    const std::string mid = "position fen r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10\n";
    double ms = 0;
    for (int movetime : { 100, 500 }) {
        std::string bm = BestMoveIn(RunUciScript(mid + "go movetime " + std::to_string(movetime) + "\n", &ms));
        log.check(!bm.empty() && ms <= movetime + 150, "go movetime " + std::to_string(movetime) + ": answered in " + std::to_string((int)ms) + " ms");
        log.check(ms >= movetime * 0.5, "go movetime " + std::to_string(movetime) + ": used " + std::to_string((int)ms) + " ms, at least half of it");
    }
    // with a clock: never more than a third of the time left
    std::string bm = BestMoveIn(RunUciScript(mid + "go wtime 3000 btime 3000\n", &ms));
    log.check(!bm.empty() && ms <= 1000 + 150, "go wtime 3000: answered in " + std::to_string((int)ms) + " ms (at most a third of 3000)");
    bm = BestMoveIn(RunUciScript(mid + "go wtime 60000 btime 60000 winc 1000 binc 1000\n", &ms));
    log.check(!bm.empty() && ms <= 60000 / 3 + 150 && ms >= 500, "go wtime 60000 winc 1000: answered in " + std::to_string((int)ms) + " ms (between 0.5 s and 20 s)");
    // very little time left: still a legal move, fast
    bm = BestMoveIn(RunUciScript(mid + "go wtime 50 btime 50\n", &ms));
    log.check(!bm.empty() && ms <= 200, "go wtime 50: answered in " + std::to_string((int)ms) + " ms");
    // go infinite must wait for stop, then answer
    bm = BestMoveIn(RunUciScript(mid + "go infinite\nstop\n", &ms));
    log.check(!bm.empty() && ms <= 1000, "go infinite + stop: answered in " + std::to_string((int)ms) + " ms after stop");
    // go depth: no time limit from the clock
    bm = BestMoveIn(RunUciScript(mid + "go depth 2\n", &ms));
    log.check(!bm.empty(), "go depth 2: answered");
    UseTranspositionTable(ttWas);
    return log.done("time management");
}
