#pragma once
#include <cmath>               // std::fabs
#include <cstring>             // std::memcmp
#include <filesystem>          // temp folder, file size (test T9)
#include <fstream>             // writing broken files (test T9)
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

// ClippedReLU: values below 0 become 0, above 1 become 1, in between stay the same.
inline bool TestNnueClippedReLU() {
    bool ok = true;
    struct Case { float in, expected; };
    const Case cases[] = { { -1.0f, 0.0f }, { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f }, { 3.0f, 1.0f } };
    int passed = 0;
    for (const Case &c : cases) {
        const float got = nnue::ClippedReLU(c.in);
        if (got == c.expected) { ++passed; continue; }
        std::cout << "  ClippedReLU(" << c.in << "): expected " << c.expected << ", got " << got << "\n";
        ok = false;
    }
    std::cout << "  ClippedReLU: " << passed << " of " << std::size(cases) << " cases correct\n";
    return ok;
}

// Accumulate: acc = b1 + the W1 rows of all active features, from each side's view.
// Hand-made weights on top of Clear: b1[0] = 0.25, W1[8][0] = 0.5, W1[432][1] = 2.0.
//   White's view: pawn a2 = feature 8 -> acc[0] = 0.25 + 0.5; pawn a7 = feature 432 -> acc[1] = 2.0
//   Black's view: its own pawn a7 = feature 8 -> acc[0] = 0.75; White's pawn a2 = feature 432 -> acc[1] = 2.0
//   acc[2] has no weights at all -> 0 (also checks that Clear really cleared everything)
inline bool TestNnueAccumulate() {
    bool ok = true;
    auto net = std::make_unique<nnue::Network>();   // too big for the stack
    nnue::Clear(*net);
    net->b1[0] = 0.25f;
    net->W1[8][0] = 0.5f;
    net->W1[432][1] = 2.0f;
    const GameState st = StartPosition();
    struct View { int perspective; const char *name; };
    const View views[] = { { nnue::WHITE, "white view" }, { nnue::BLACK, "black view" } };
    for (const View &v : views) {
        float acc[nnue::H];
        nnue::Accumulate(*net, st, v.perspective, acc);
        const float expected[3] = { 0.75f, 2.0f, 0.0f };
        for (int j = 0; j < 3; ++j) {
            if (acc[j] == expected[j]) continue;
            std::cout << "  Accumulate start position, " << v.name << ": acc[" << j << "] expected "
                      << expected[j] << ", got " << acc[j] << "\n";
            ok = false;
        }
    }
    return ok;
}

// Forward with hand-made weights (T1-T7 from NNUE_TODO.md, plus the last neuron of each half).
// Every case starts from Clear and sets only a few weights, so the expected output can be worked out by hand.
// Feature 8 = "own pawn on a2" from the viewer's side: White's a2 pawn from White's view, Black's a7 pawn from Black's view.
inline bool TestNnueForwardHandWeights() {
    bool ok = true;
    using nnue::H;
    auto net = std::make_unique<nnue::Network>();   // too big for the stack
    GameState whiteToMove = StartPosition();
    GameState blackToMove = StartPosition();
    blackToMove.whiteToMove = false;                // same pieces, Black to move
    struct Case {
        const char *what;
        void (*setWeights)(nnue::Network &);
        bool blackMoves;
        float expected;
    };
    const Case cases[] = {
        { "T1 output bias only",                [](nnue::Network &n) { n.b2 = 0.25f; }, false, 0.25f },
        { "T2 'us' weight, White to move",      [](nnue::Network &n) { n.W1[8][0] = 0.5f; n.W2[0] = 2.0f; }, false, 1.0f },
        { "T3 'us' weight, Black to move",      [](nnue::Network &n) { n.W1[8][0] = 0.5f; n.W2[0] = 2.0f; }, true, 1.0f },
        { "T4 'them' weight, White to move",    [](nnue::Network &n) { n.W1[8][0] = 0.5f; n.W2[H] = 2.0f; }, false, 1.0f },
        { "T5 clipped above 1 (3.0 -> 1.0)",    [](nnue::Network &n) { n.W1[8][0] = 3.0f; n.W2[0] = 2.0f; }, false, 2.0f },
        { "T6 clipped below 0 (-1.0 -> 0.0)",   [](nnue::Network &n) { n.W1[8][0] = -1.0f; n.W2[0] = 2.0f; }, false, 0.0f },
        { "T7 b1 goes into both accumulators",  [](nnue::Network &n) { n.b1[5] = 0.3f; n.W2[5] = 1.0f; n.W2[H + 5] = 1.0f; }, false, 0.6f },
        { "last neuron of the 'us' half",       [](nnue::Network &n) { n.W1[8][H - 1] = 0.5f; n.W2[H - 1] = 2.0f; }, false, 1.0f },
        { "last neuron of the 'them' half",     [](nnue::Network &n) { n.W1[8][H - 1] = 0.5f; n.W2[2 * H - 1] = 2.0f; }, false, 1.0f },
    };
    int passed = 0;
    for (const Case &c : cases) {
        nnue::Clear(*net);
        c.setWeights(*net);
        const float got = nnue::Forward(*net, c.blackMoves ? blackToMove : whiteToMove);
        if (std::fabs(got - c.expected) < 1e-5f) { ++passed; continue; }   // floats: allow a tiny rounding difference
        std::cout << "  Forward " << c.what << ": expected " << c.expected << ", got " << got << "\n";
        ok = false;
    }
    std::cout << "  Forward (hand-made weights): " << passed << " of " << std::size(cases) << " cases correct\n";
    return ok;
}

// T8: symmetry. With ANY weights (here random ones), a position and its colour-flipped twin must get the
// same score for the side to move: the side to move's view of one is exactly the side to move's view of the other.
// If "us"/"them" were mixed up somewhere, random weights would show it at once.
inline bool TestNnueSymmetry() {
    bool ok = true;
    auto net = std::make_unique<nnue::Network>();
    nnue::InitRandom(*net, 1);
    long positions = 0, bad = 0;
    float worst = 0.0f;
    ForEachRandomPosition(500, 200, [&](const GameState &s) {
        ++positions;
        const float a = nnue::Forward(*net, s);
        const float b = nnue::Forward(*net, ColourFlipped(s));
        const float diff = std::fabs(a - b);
        worst = std::max(worst, diff);
        // Not exactly equal: the same rows are added in a different order, so float rounding can differ slightly.
        if (diff > 1e-4f && ++bad <= 5)
            std::cout << "  symmetry: " << a << " vs " << b << " (flipped) in " << ToFen(s) << "\n";
    });
    if (bad) { std::cout << "  " << bad << " of " << positions << " positions failed the symmetry test\n"; ok = false; }
    std::cout << "  symmetry (random net): " << positions - bad << " of " << positions
              << " random positions correct, largest difference " << worst << "\n";
    return ok;
}

// T9: Save and Load. A random network saved and loaded again must be identical, the file must have the
// documented size, and Load must refuse a file with a wrong header or a file that is too short.
inline bool TestNnueSaveLoad() {
    bool ok = true;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path();
    const std::string good = (dir / "chessfish_nnue_test.bin").string();
    const std::string badHeader = (dir / "chessfish_nnue_badheader.bin").string();
    const std::string tooShort = (dir / "chessfish_nnue_short.bin").string();
    auto a = std::make_unique<nnue::Network>();
    auto b = std::make_unique<nnue::Network>();
    nnue::InitRandom(*a, 7);
    nnue::Clear(*b);

    if (!nnue::Save(*a, good)) { std::cout << "  Save returned false for " << good << "\n"; return false; }

    // 4 (header) + 4 (H) + (768*H + H + 2H + 1) floats * 4 bytes = 394,764 bytes for H = 128
    const std::uintmax_t expectedSize = 8 + (std::uintmax_t)(nnue::NUM_FEATURES * nnue::H + nnue::H + 2 * nnue::H + 1) * 4;
    const std::uintmax_t size = fs::file_size(good);
    if (size != expectedSize) { std::cout << "  file size: expected " << expectedSize << ", got " << size << "\n"; ok = false; }

    if (!nnue::Load(*b, good)) { std::cout << "  Load returned false for a file Save just wrote\n"; ok = false; }
    else if (std::memcmp(a.get(), b.get(), sizeof(nnue::Network)) != 0) {
        std::cout << "  loaded network differs from the saved one\n"; ok = false;
    } else {
        const GameState s = StartPosition();
        if (nnue::Forward(*a, s) != nnue::Forward(*b, s)) { std::cout << "  loaded network gives a different output\n"; ok = false; }
    }

    // Broken files: copy the good file, then spoil the header / cut it short.
    std::string bytes;
    { std::ifstream in(good, std::ios::binary); bytes.assign(std::istreambuf_iterator<char>(in), {}); }
    { std::ofstream out(badHeader, std::ios::binary); out << "XXXX" << bytes.substr(4); }
    { std::ofstream out(tooShort, std::ios::binary); out << bytes.substr(0, 1000); }
    if (nnue::Load(*b, badHeader)) { std::cout << "  Load accepted a file with a wrong header\n"; ok = false; }
    if (nnue::Load(*b, tooShort)) { std::cout << "  Load accepted a file that is too short\n"; ok = false; }
    if (nnue::Load(*b, (dir / "chessfish_no_such_file.bin").string())) { std::cout << "  Load accepted a missing file\n"; ok = false; }
    // A failed load must leave the network as it was (b still holds the good network loaded above).
    if (std::memcmp(a.get(), b.get(), sizeof(nnue::Network)) != 0) {
        std::cout << "  a failed Load changed the network\n"; ok = false;
    }

    std::error_code ec;   // clean up; ignore errors
    fs::remove(good, ec); fs::remove(badHeader, ec); fs::remove(tooShort, ec);
    std::cout << "  save/load: " << (ok ? "round trip identical, " + std::to_string(size) + " bytes, broken files refused" : "FAILED") << "\n";
    return ok;
}

inline bool RunNnueForwardTests() {
    bool ok = true;
    ok &= TestNnueClippedReLU();
    ok &= TestNnueAccumulate();
    ok &= TestNnueForwardHandWeights();
    ok &= TestNnueSymmetry();
    ok &= TestNnueSaveLoad();
    return ok;
}