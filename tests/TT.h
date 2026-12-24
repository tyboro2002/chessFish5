#pragma once
// Transposition table: store/probe, bounds, replacement, mate-score conversion, resizing, and
// the search tests again with the table switched on. Restores the table's default state after.
#include <iostream>
#include <string>
#include "State.h"
#include "Search.h"
#include "../engines/TranspositionTable.h"

inline bool RunTTTests() {
    std::cout << "Running transposition table tests\n";
    TestLog log;
    const bool wasOn = TTEnabled();
    UseTranspositionTable(true);
    ClearTranspositionTable();

    const GameState a = StartPosition();
    GameState b = StartPosition(); PlayUci(b, "e2e4");

    // an exact value comes back, with its best move; a deeper request only gives the move
    TTStore(a, 5, 123, TT_EXACT, SQ_E2, SQ_E4);
    int alpha = -1000, beta = 1000, v = 0, bf = -1, bt = -1;
    log.check(TTProbe(a, 5, alpha, beta, v, &bf, &bt) && v == 123, "exact entry: same depth gives the stored value");
    log.check(bf == SQ_E2 && bt == SQ_E4, "exact entry: stored best move comes back");
    alpha = -1000; beta = 1000; bf = bt = -1;
    log.check(TTProbe(a, 4, alpha, beta, v) && v == 123, "exact entry: a shallower request can use it");
    log.check(!TTProbe(a, 6, alpha, beta, v, &bf, &bt) && bf == SQ_E2, "exact entry: a deeper request can't use the value, but gets the move");
    // another position isn't found
    alpha = -1000; beta = 1000;
    log.check(!TTProbe(b, 1, alpha, beta, v), "a position that was never stored is not found");
    // bounds: a lower bound raises alpha, an upper bound lowers beta, a cutoff when they cross
    TTStore(b, 3, 50, TT_LOWER);
    alpha = 0; beta = 100;
    log.check(!TTProbe(b, 3, alpha, beta, v) && alpha == 50 && beta == 100, "lower bound 50 raises alpha from 0 to 50");
    alpha = 0; beta = 40;
    log.check(TTProbe(b, 3, alpha, beta, v) && v == 50, "lower bound 50 >= beta 40 gives a cutoff");
    TTStore(b, 4, -20, TT_UPPER);
    alpha = -100; beta = 100;
    log.check(!TTProbe(b, 4, alpha, beta, v) && beta == -20, "upper bound -20 lowers beta to -20");
    // replacement: a shallower result doesn't push out a deeper one of the same position
    TTStore(a, 2, 999, TT_EXACT);
    alpha = -1000; beta = 1000;
    log.check(TTProbe(a, 5, alpha, beta, v) && v == 123, "a depth-2 store doesn't replace the depth-5 entry");
    TTStore(a, 7, 77, TT_EXACT);
    alpha = -1000; beta = 1000;
    log.check(TTProbe(a, 7, alpha, beta, v) && v == 77, "a deeper store does replace it");
    // the table can be switched off
    UseTranspositionTable(false);
    alpha = -1000; beta = 1000;
    log.check(!TTProbe(a, 1, alpha, beta, v), "switched off: nothing is found");
    UseTranspositionTable(true);
    ClearTranspositionTable();
    alpha = -1000; beta = 1000;
    log.check(!TTProbe(a, 1, alpha, beta, v), "after clearing: nothing is found");

    // mate scores: "mate in k plies" must stay the same distance when read back at another depth
    long badMate = 0;
    for (int d = 1; d <= 20; ++d) for (int k = 0; k <= d; ++k) for (int d2 = 1; d2 <= 20; ++d2) for (int sign : { 1, -1 }) {
        const int value = sign * (MATE_SCORE + d - k);          // found at remaining depth d, mate k plies away
        const int back = TTValueFromStore(TTValueToStore(value, d), d2);
        if (back != sign * (MATE_SCORE + d2 - k)) ++badMate;
    }
    log.check(badMate == 0, std::to_string(badMate) + " mate scores came back with a different mate distance");
    log.check(TTValueFromStore(TTValueToStore(345, 9), 3) == 345 && TTValueFromStore(TTValueToStore(-345, 9), 3) == -345,
              "normal scores are stored unchanged");
    // and through the table itself
    TTStore(b, 6, MATE_SCORE + 6 - 3, TT_EXACT);              // mate in 3 plies, found at depth 6
    alpha = -INT32_MAX / 4; beta = INT32_MAX / 4;
    log.check(TTProbe(b, 4, alpha, beta, v) && v == MATE_SCORE + 4 - 3, "a stored mate in 3 plies reads back as mate in 3 at another depth");

    // resizing: a power of two that fits, empty afterwards
    const double mb = SetHashMB(1);
    log.check(mb <= 1.0 && (TT_SIZE & (TT_SIZE - 1)) == 0, "Hash 1 MB: " + std::to_string(mb) + " MB, a power-of-two number of entries");
    TTStore(a, 3, 5, TT_EXACT);
    SetHashMB(TT_DEFAULT_MB);
    alpha = -1000; beta = 1000;
    log.check(!TTProbe(a, 1, alpha, beta, v), "the table is empty after resizing");

    // the search tests again, now with the table on: it must not change the answers
    std::cout << "  search sanity with the table on:\n";
    const bool searchOk = RunSearchTests();
    log.check(searchOk, "search sanity tests with the transposition table switched on");

    ClearTranspositionTable();
    UseTranspositionTable(wasOn);
    return log.done("transposition table");
}
