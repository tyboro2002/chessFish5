#pragma once
#include <memory>              // std::make_unique
#include "State.h"
#include "Eval.h"              // ColourFlipped (for test T8)
#include "../nnue/Features.h"
#include "../nnue/Network.h"

// FeatureIndex: one piece on one square, seen from White's and from Black's side.
inline bool TestNnueFeatureIndex() {
    bool ok = true;
    // Pieces: 0 = pawn, 1 = knight, 2 = bishop, 3 = rook, 4 = queen, 5 = king. Squares: a1 = 0 ... h8 = 63.
    struct Case { int persp, color, type, square, expected; const char *what; };
    const Case cases[] = {
        { nnue::WHITE, nnue::WHITE, 0,  8,   8, "white pawn a2, white view" },
        { nnue::BLACK, nnue::WHITE, 0,  8, 432, "white pawn a2, black view" },
        { nnue::WHITE, nnue::BLACK, 0, 48, 432, "black pawn a7, white view" },
        { nnue::BLACK, nnue::BLACK, 0, 48,   8, "black pawn a7, black view" },
        { nnue::WHITE, nnue::WHITE, 1,  6,  70, "white knight g1, white view" },
        { nnue::BLACK, nnue::WHITE, 1,  6, 510, "white knight g1, black view" },
        { nnue::WHITE, nnue::WHITE, 5,  4, 324, "white king e1, white view" },
        { nnue::BLACK, nnue::WHITE, 5,  4, 764, "white king e1, black view" },
        { nnue::WHITE, nnue::BLACK, 5, 60, 764, "black king e8, white view" },
        { nnue::BLACK, nnue::BLACK, 5, 60, 324, "black king e8, black view" },
        { nnue::WHITE, nnue::BLACK, 4, 59, 699, "black queen d8, white view" },
        { nnue::BLACK, nnue::BLACK, 4, 59, 259, "black queen d8, black view" },
    };
    int passed = 0;
    for (const Case &c : cases) {
        const int got = nnue::FeatureIndex(c.persp, c.color, c.type, c.square);
        if (got == c.expected) { ++passed; continue; }
        std::cout << "  FeatureIndex " << c.what << ": expected " << c.expected << ", got " << got << "\n";
        ok = false;
    }
    std::cout << "  FeatureIndex: " << passed << " of " << std::size(cases) << " cases correct\n";

    return ok;
}

// Marks every active feature of `st` from `perspective` in seen[768] and returns how many there are.
// Also checks them: every index in 0..767 and none twice (prints a message and sets ok = false if not).
// `what` names the position and view in those messages.
inline int NnueMarkFeatures(const GameState &st, int perspective, bool seen[768], const char *what, bool &ok) {
    for (int i = 0; i < 768; ++i) seen[i] = false;
    int f[nnue::MAX_ACTIVE];
    const int n = nnue::ActiveFeatures(st, perspective, f);
    for (int k = 0; k < n; ++k) {
        const int i = f[k];
        if (i < 0 || i > 767) {
            std::cout << "  " << what << ": found " << i << ", expected all between 0 and 767\n";
            ok = false;
            continue;   // out of range: can't be used as an index into seen
        }
        if (seen[i]) {
            std::cout << "  " << what << ": feature " << i << " found twice\n";
            ok = false;
        }
        seen[i] = true;
    }
    return n;
}

// ActiveFeatures on the start position: 32 per side, the same set from both views, all in 0..767, no duplicates.
inline bool TestNnueStartPosition() {
    bool ok = true;
    const GameState st = StartPosition();
    bool seenWhite[768], seenBlack[768];   // seenWhite[i]: feature i is active from White's view
    const int nWhite = NnueMarkFeatures(st, nnue::WHITE, seenWhite, "start position, white view", ok);   // also checks range + duplicates
    const int nBlack = NnueMarkFeatures(st, nnue::BLACK, seenBlack, "start position, black view", ok);
    if (nWhite != 32 || nBlack != 32) {
        std::cout << "  start position: expected 32 features per side, got " << nWhite << " (white view) and " << nBlack << " (black view)\n";
        ok = false;
    }
    // The start position is symmetric, so both views must find exactly the same features
    int differences = 0;
    for (int i = 0; i < 768; ++i) {
        if (seenWhite[i] == seenBlack[i]) continue;
        if (++differences <= 5)   // show the first few, not hundreds of lines
            std::cout << "  feature " << i << " found only from " << (seenWhite[i] ? "White's" : "Black's") << " view\n";
        ok = false;
    }
    if (differences > 5) std::cout << "  ... " << differences << " differences in total\n";
    return ok;
}

// ActiveFeatures after 1.e4: White's view loses 12 and gains 28; Black's view loses 436 and gains 420.
// Everything else must stay the same.
inline bool TestNnueAfterE4() {
    bool ok = true;
    const GameState before = StartPosition();
    const GameState after = FromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
    struct View { int perspective; const char *name; int removed, added; };
    const View views[] = {
        { nnue::WHITE, "White's view", 12, 28 },     // white pawn e2 (12) -> e4 (28)
        { nnue::BLACK, "Black's view", 436, 420 },   // same pawn, board flipped: (6+0)*64 + (12^56) -> (6+0)*64 + (28^56)
    };
    for (const View &v : views) {
        bool b[768], a[768];
        NnueMarkFeatures(before, v.perspective, b, "start position", ok);
        NnueMarkFeatures(after, v.perspective, a, "after 1.e4", ok);
        if (!b[v.removed] || a[v.removed]) {
            std::cout << "  1.e4, " << v.name << ": feature " << v.removed << " should be on before and off after\n";
            ok = false;
        }
        if (b[v.added] || !a[v.added]) {
            std::cout << "  1.e4, " << v.name << ": feature " << v.added << " should be off before and on after\n";
            ok = false;
        }
        for (int i = 0; i < 768; ++i) {   // nothing else may change
            if (i == v.removed || i == v.added || a[i] == b[i]) continue;
            std::cout << "  1.e4, " << v.name << ": feature " << i << " changed, but only "
                      << v.removed << " and " << v.added << " should\n";
            ok = false;
        }
    }
    return ok;
}

// Mirror test on many random positions: the features of a position from White's view must be exactly the
// features of the colour-flipped position (ColourFlipped, tests/Eval.h) from Black's view, and the other way round.
// This covers every piece type on every square, not just the few cases above.
inline bool TestNnueMirroredPositions() {
    bool ok = true;
    long positions = 0, bad = 0;
    ForEachRandomPosition(500, 200, [&](const GameState &s) {
        ++positions;
        const GameState m = ColourFlipped(s);
        bool posWhite[768], posBlack[768], mirWhite[768], mirBlack[768];
        bool checks = true;   // range/duplicate problems are reported by NnueMarkFeatures
        NnueMarkFeatures(s, nnue::WHITE, posWhite, "random position, white view", checks);
        NnueMarkFeatures(s, nnue::BLACK, posBlack, "random position, black view", checks);
        NnueMarkFeatures(m, nnue::WHITE, mirWhite, "mirrored position, white view", checks);
        NnueMarkFeatures(m, nnue::BLACK, mirBlack, "mirrored position, black view", checks);
        bool same = checks;
        for (int i = 0; i < 768 && same; ++i)
            if (posWhite[i] != mirBlack[i] || posBlack[i] != mirWhite[i]) same = false;
        if (!same && ++bad <= 5) std::cout << "  mirror mismatch in " << ToFen(s) << "\n";
    });
    if (bad) { std::cout << "  " << bad << " of " << positions << " positions failed the mirror test\n"; ok = false; }
    std::cout << "  mirror test: " << positions - bad << " of " << positions << " random positions correct\n";
    return ok;
}

inline bool RunNnueFeatureTests() {
    bool ok = true;
    ok &= TestNnueFeatureIndex();
    ok &= TestNnueStartPosition();
    ok &= TestNnueAfterE4();
    ok &= TestNnueMirroredPositions();
    return ok;
}

inline bool RunNnueForwardTests() {
    bool ok = true;
    auto net = std::make_unique<nnue::Network>();
    // TODO: T1-T7 with hand-made weights (Clear first, then set the few weights each test needs)
    // TODO: T8: InitRandom, then Forward(pos) == Forward(ColourFlipped(pos)) for random positions
    // TODO: T9: Save, Load into a second network, same output; file size 394,764 bytes
    return ok;
}