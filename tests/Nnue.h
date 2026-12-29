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
#include "../nnue/datagen/Data.h"
#include "../nnue/datagen/SelfPlay.h"
#include <set>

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

// ---- NNUE data (phase 3a): one training example per text line, "<fen> | <score> | <result>" ----

// ToLine: exact text for a few hand-made examples (score and result from White's view).
inline bool TestNnueDataToLine() {
    bool ok = true;
    struct Case { const char *fen; int score; float result; const char *expected; };
    const Case cases[] = {
        { "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 25, 0.5f,
          "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1 | 25 | 0.5" },
        { "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1", -140, 1.0f,
          "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1 | -140 | 1" },
        { "4k3/8/8/8/8/8/8/4K2R w K - 12 40", 0, 0.0f,
          "4k3/8/8/8/8/8/8/4K2R w K - 12 40 | 0 | 0" },
    };
    int passed = 0;
    for (const Case &c : cases) {
        nnue::TrainingPos p;
        p.st = FromFen(c.fen); p.score = c.score; p.result = c.result;
        const std::string got = nnue::ToLine(p);
        if (got == c.expected) { ++passed; continue; }
        std::cout << "  ToLine: expected \"" << c.expected << "\"\n          got      \"" << got << "\"\n";
        ok = false;
    }
    std::cout << "  ToLine: " << passed << " of " << std::size(cases) << " lines exact\n";
    return ok;
}

// FromLine on valid lines: the right score, result and position, also with other spacing and a '\r' at the end
// (a file with Windows line endings read on Linux).
inline bool TestNnueDataFromLineGood() {
    bool ok = true;
    const std::string start = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    struct Case { std::string line; int score; float result; const char *what; };
    const Case cases[] = {
        { start + " | 25 | 0.5",     25, 0.5f, "normal line" },
        { start + " | -140 | 1",   -140, 1.0f, "negative score, White won" },
        { start + " | 0 | 0",         0, 0.0f, "zero score, Black won" },
        { start + "|7|1",              7, 1.0f, "no spaces around '|'" },
        { start + "  |  33  |  0.5  ", 33, 0.5f, "extra spaces" },
        { start + " | 25 | 0.5\r",   25, 0.5f, "'\\r' at the end" },
    };
    int passed = 0;
    for (const Case &c : cases) {
        nnue::TrainingPos p;
        if (!nnue::FromLine(c.line, p)) { std::cout << "  FromLine refused a valid line (" << c.what << ")\n"; ok = false; continue; }
        if (p.score != c.score || p.result != c.result || ToFen(p.st) != start) {
            std::cout << "  FromLine (" << c.what << "): got score " << p.score << ", result " << p.result
                      << ", fen " << ToFen(p.st) << "\n";
            ok = false; continue;
        }
        ++passed;
    }
    std::cout << "  FromLine, valid lines: " << passed << " of " << std::size(cases) << " read correctly\n";
    return ok;
}

// FromLine on broken lines: every one must be refused, and `out` must stay exactly as it was.
inline bool TestNnueDataFromLineBad() {
    bool ok = true;
    const std::string fen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    const std::pair<std::string, const char *> cases[] = {
        { "",                              "empty line" },
        { fen,                             "no '|' at all" },
        { fen + " | 25",                   "only one '|'" },
        { fen + " | 25 | 0.5 | 3",         "three '|'" },
        { fen + " |  | 0.5",               "empty score" },
        { fen + " | 25 | ",                "empty result" },
        { fen + " | 25x | 0.5",            "garbage after the score" },
        { fen + " | 3.5 | 0.5",            "score not a whole number" },
        { fen + " | abc | 0.5",            "score not a number" },
        { fen + " | 99999999999 | 0.5",    "score too big for int" },
        { fen + " | 25 | 0.7",             "result not 0, 0.5 or 1" },
        { fen + " | 25 | 2",               "result 2" },
        { fen + " | 25 | -1",              "result -1" },
        { fen + " | 25 | nan",             "result nan" },
        { fen + " | 25 | 1 1",             "two numbers as result" },
    };
    int passed = 0;
    for (const auto &[line, what] : cases) {
        nnue::TrainingPos p;
        p.st = FromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1"); p.score = 12345; p.result = 0.5f;   // marker values
        const bool accepted = nnue::FromLine(line, p);
        const bool untouched = p.score == 12345 && p.result == 0.5f && ToFen(p.st) == "4k3/8/8/8/8/8/8/4K3 w - - 0 1";
        if (!accepted && untouched) { ++passed; continue; }
        std::cout << "  FromLine (" << what << "): " << (accepted ? "accepted" : "refused but changed `out`") << "\n";
        ok = false;
    }
    std::cout << "  FromLine, broken lines: " << passed << " of " << std::size(cases) << " refused\n";
    return ok;
}

// Round trip on many random positions with random scores and results: ToLine, then FromLine, must give
// back the same position, score and result (and the same line again).
inline bool TestNnueDataRoundTrip() {
    bool ok = true;
    std::mt19937 rng(99);
    const float results[3] = { 0.0f, 0.5f, 1.0f };
    long positions = 0, bad = 0;
    ForEachRandomPosition(100, 200, [&](const GameState &s) {
        ++positions;
        nnue::TrainingPos p;
        p.st = s;
        p.score = (int)(rng() % 6001) - 3000;   // -3000 .. 3000
        p.result = results[rng() % 3];
        const std::string line = nnue::ToLine(p);
        nnue::TrainingPos q;
        const bool same = nnue::FromLine(line, q) && q.score == p.score && q.result == p.result &&
                          ToFen(q.st) == ToFen(p.st) && nnue::ToLine(q) == line;
        if (!same && ++bad <= 5) std::cout << "  round trip failed for: " << line << "\n";
    });
    if (bad) { std::cout << "  " << bad << " of " << positions << " positions failed the round trip\n"; ok = false; }
    std::cout << "  round trip: " << positions - bad << " of " << positions << " random positions identical\n";
    return ok;
}

// KeepPosition: which positions the data generator keeps. Quiet ones only: not in check, the best move is not a
// capture / en passant / promotion, no mate score, and not a position that already occurred in this game.
inline bool TestNnueKeepPosition() {
    bool ok = true;
    struct Case { const char *what; GameState st; const char *from, *to; int score; bool keep; };
    GameState again = StartPosition();   // Nf3 Nf6 Ng1 Ng8: the start position for the second time
    for (const char *mv : { "g1f3", "g8f6", "f3g1", "f6g8" })
        MovePiece(again, SquareFromName(mv), SquareFromName(mv, 2));
    GameState fresh = StartPosition();   // Nf3 Nf6: a new position
    for (const char *mv : { "g1f3", "g8f6" })
        MovePiece(fresh, SquareFromName(mv), SquareFromName(mv, 2));
    const Case cases[] = {
        { "start position, e2e4",            StartPosition(), "e2", "e4", 20, true },
        { "quiet pawn push next to a pawn",  FromFen("4k3/8/8/3p4/4P3/8/8/4K3 w - - 0 1"), "e4", "e5", 0, true },
        { "new position after Nf3 Nf6",      fresh, "e2", "e4", 0, true },
        { "mate score for White",            StartPosition(), "e2", "e4", MATE_THRESHOLD + 5, false },
        { "mate score for Black",            StartPosition(), "e2", "e4", -(MATE_THRESHOLD + 5), false },
        { "in check",                        FromFen("4k3/8/8/8/8/8/8/R3K2r w - - 0 1"), "e1", "d2", 0, false },
        { "white capture",                   FromFen("4k3/8/8/3p4/4P3/8/8/4K3 w - - 0 1"), "e4", "d5", 0, false },
        { "black capture",                   FromFen("4k3/8/8/3p4/4P3/8/8/4K3 b - - 0 1"), "d5", "e4", 0, false },
        { "en passant",                      FromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"), "e5", "d6", 0, false },
        { "white promotion",                 FromFen("4k3/P7/8/8/8/8/8/4K3 w - - 0 1"), "a7", "a8", 0, false },
        { "black promotion",                 FromFen("4k3/8/8/8/8/8/p7/4K3 b - - 0 1"), "a2", "a1", 0, false },
        { "position seen before (repetition)", again, "e2", "e4", 0, false },
    };
    int passed = 0;
    for (const Case &c : cases) {
        const bool got = nnue::KeepPosition(c.st, SquareFromName(c.from), SquareFromName(c.to), c.score);
        if (got == c.keep) { ++passed; continue; }
        std::cout << "  KeepPosition (" << c.what << "): expected " << (c.keep ? "keep" : "skip")
                  << ", got " << (got ? "keep" : "skip") << "\n";
        ok = false;
    }
    std::cout << "  KeepPosition: " << passed << " of " << std::size(cases) << " cases correct\n";
    return ok;
}

// One short self-play game (depth 4): only quiet, non-repeated positions with real scores, one result for the
// whole game that matches how it ended, and the same seed gives exactly the same game again.
inline bool TestNnueSelfPlayGame() {
    bool ok = true;
    nnue::SelfPlaySettings set;
    set.depth = 4;                                   // fast; the program uses more
    std::vector<nnue::TrainingPos> first, second;
    first.push_back({ StartPosition(), 77, 0.0f });  // an "earlier game": must not be touched
    std::mt19937 rng1(2024), rng2(2024);
    const EndGameResult end = nnue::PlaySelfPlayGame(set, rng1, first);
    nnue::PlaySelfPlayGame(set, rng2, second);

    const float expected = end == EndGameResult::BlackCheckmated ? 1.0f
                         : end == EndGameResult::WhiteCheckmated ? 0.0f : 0.5f;
    if (first[0].score != 77 || first[0].result != 0.0f) { std::cout << "  self-play changed an earlier game's position\n"; ok = false; }
    if (first.size() < 11) { std::cout << "  self-play kept only " << first.size() - 1 << " positions\n"; ok = false; }

    std::set<std::string> boards;                    // board + side to move + castling: each may occur only once
    for (std::size_t i = 1; i < first.size(); ++i) {
        const nnue::TrainingPos &p = first[i];
        const std::string fen = ToFen(p.st);
        if (IsInCheck(p.st, p.st.whiteToMove)) { std::cout << "  kept a position in check: " << fen << "\n"; ok = false; }
        if (std::abs(p.score) > MATE_THRESHOLD) { std::cout << "  kept a mate score: " << nnue::ToLine(p) << "\n"; ok = false; }
        if (p.result != expected) { std::cout << "  wrong result " << p.result << " (expected " << expected << "): " << fen << "\n"; ok = false; }
        const std::size_t third = fen.find(' ', fen.find(' ', fen.find(' ') + 1) + 1);   // end of the castling field
        const std::string board = fen.substr(0, third);
        if (!boards.insert(board).second) { std::cout << "  kept a repeated position: " << fen << "\n"; ok = false; }
    }

    bool same = second.size() + 1 == first.size();
    for (std::size_t i = 0; same && i < second.size(); ++i)
        same = nnue::ToLine(second[i]) == nnue::ToLine(first[i + 1]);
    if (!same) { std::cout << "  the same seed gave a different game\n"; ok = false; }

    std::cout << "  self-play game (depth 4): " << first.size() - 1 << " positions kept, result " << expected
              << (same ? ", same seed = same game" : "") << (ok ? "" : ", FAILED") << "\n";
    return ok;
}

inline bool RunNnueDataTests() {
    bool ok = true;
    ok &= TestNnueDataToLine();
    ok &= TestNnueDataFromLineGood();
    ok &= TestNnueDataFromLineBad();
    ok &= TestNnueDataRoundTrip();
    ok &= TestNnueKeepPosition();
    ok &= TestNnueSelfPlayGame();
    return ok;
}