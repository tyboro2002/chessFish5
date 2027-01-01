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
#include "../nnue/trainer/Adam.h"
#include "../nnue/trainer/Dataset.h"
#include "../nnue/Evaluate.h"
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

    // 4 (header) + 4 (H) + (768*H + H + 2H + 1) floats * 4 bytes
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

// ---- NNUE trainer (phase 4a/4b): target, loss and backpropagation ----

// Sigmoid, Prediction, Loss, ClippedReLUSlope and Target with hand-calculated values.
inline bool TestNnueLoss() {
    bool ok = true;
    int passed = 0, total = 0;
    auto expect = [&](const char *what, float got, float expected) {
        ++total;
        if (std::fabs(got - expected) < 1e-4f) { ++passed; return; }
        std::cout << "  " << what << ": expected " << expected << ", got " << got << "\n";
        ok = false;
    };
    expect("Sigmoid(0)", nnue::Sigmoid(0.0f), 0.5f);
    expect("Sigmoid(1)", nnue::Sigmoid(1.0f), 0.731059f);
    expect("Sigmoid(-1)", nnue::Sigmoid(-1.0f), 0.268941f);
    expect("Prediction(0)", nnue::Prediction(0.0f), 0.5f);
    expect("Prediction(1) (= +400 cp)", nnue::Prediction(1.0f), 0.731059f);
    expect("Loss(0.6, 0.5)", nnue::Loss(0.6f, 0.5f), 0.01f);
    expect("Loss(0.5, 0.8)", nnue::Loss(0.5f, 0.8f), 0.09f);
    expect("ClippedReLUSlope(0.4)", nnue::ClippedReLUSlope(0.4f), 1.0f);
    expect("ClippedReLUSlope(-0.3)", nnue::ClippedReLUSlope(-0.3f), 0.0f);
    expect("ClippedReLUSlope(1.7)", nnue::ClippedReLUSlope(1.7f), 0.0f);

    // Target: score +400 (White's view) and White won. White to move: 0.75 * 0.731 + 0.25 * 1 = 0.798.
    // The same line with Black to move is seen from Black: score -400, Black lost: 0.75 * 0.269 + 0 = 0.202.
    nnue::TrainingPos w;
    w.st = FromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1"); w.score = 400; w.result = 1.0f;
    nnue::TrainingPos b = w;
    b.st.whiteToMove = false;
    expect("Target, White to move", nnue::Target(w), 0.798294f);
    expect("Target, Black to move", nnue::Target(b), 0.201706f);
    expect("Target, lambda 0 (score only)", nnue::Target(w, 0.0f), 0.731059f);
    expect("Target, lambda 1 (result only)", nnue::Target(w, 1.0f), 1.0f);
    expect("Target, lambda 1, Black to move", nnue::Target(b, 1.0f), 0.0f);
    nnue::TrainingPos d = w; d.score = 0; d.result = 0.5f;
    expect("Target, score 0 and a draw", nnue::Target(d), 0.5f);

    std::cout << "  loss and target: " << passed << " of " << total << " values correct\n";
    return ok;
}

// Gradient check: for many weights in every part of the network, the gradient from Backward must match the
// measured slope (loss(w + e) - loss(w - e)) / 2e. Also: Backward returns the same loss as Forward -> Loss,
// and gradients ADD up (two calls give exactly twice as much).
inline bool TestNnueGradientCheck() {
    bool ok = true;
    using nnue::H;
    auto net = std::make_unique<nnue::Network>();
    auto grads = std::make_unique<nnue::Gradients>();
    nnue::InitRandom(*net, 3);
    for (int j = 0; j < H; ++j) net->b1[j] = 0.3f;   // more neurons inside 0..1, where the gradients are not 0
    std::mt19937 rng(5);
    long checked = 0, bad = 0, skipped = 0;

    const char *fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 4 4",   // Black to move
        "8/5k2/3p4/1p1Pp2p/pP2Pp1P/P4P1K/8/8 w - - 0 1",                       // few pieces
    };
    for (const char *fen : fens) {
        nnue::TrainingPos p;
        p.st = FromFen(fen); p.score = 150; p.result = 1.0f;
        auto lossOf = [&]() { return nnue::Loss(nnue::Prediction(nnue::Forward(*net, p.st)), nnue::Target(p)); };

        nnue::Clear(*grads);
        const float loss = nnue::Backward(*net, p, nnue::DEFAULT_LAMBDA, *grads);
        if (std::fabs(loss - lossOf()) > 1e-6f) {
            std::cout << "  Backward returned loss " << loss << ", Forward gives " << lossOf() << "\n";
            ok = false;
        }

        // Near acc = 0 or 1 the clamp has a corner: nudging a weight can cross it and the measured slope
        // means nothing there. Skip weights whose neuron is that close to a corner (in either view).
        float accW[H], accB[H];
        nnue::Accumulate(*net, p.st, nnue::WHITE, accW);
        nnue::Accumulate(*net, p.st, nnue::BLACK, accB);
        auto nearCorner = [&](int j) {
            for (float a : { accW[j], accB[j] })
                if (std::fabs(a) < 5e-3f || std::fabs(a - 1.0f) < 5e-3f) return true;
            return false;
        };

        auto check = [&](float &w, float analytic, const char *what) {
            const float e = 1e-3f, old = w;
            w = old + e; const float plus = lossOf();
            w = old - e; const float minus = lossOf();
            w = old;
            const float measured = (plus - minus) / (2 * e);
            ++checked;
            // float rounding makes the measured slope about 1% noisy: allow 2% plus a tiny absolute margin
            const float tol = 2e-2f * std::max(std::fabs(measured), std::fabs(analytic)) + 2e-5f;
            if (std::fabs(measured - analytic) > tol && ++bad <= 5)
                std::cout << "  gradient " << what << ": Backward " << analytic << ", measured " << measured
                          << " (" << fen << ")\n";
        };

        check(net->b2, grads->b2, "b2");
        for (int k = 0; k < 60; ++k) { const int j = (int)(rng() % (2 * H)); check(net->W2[j], grads->W2[j], "W2"); }
        for (int k = 0; k < 60; ++k) {
            const int j = (int)(rng() % H);
            if (nearCorner(j)) { ++skipped; continue; }
            check(net->b1[j], grads->b1[j], "b1");
        }
        for (int view : { nnue::WHITE, nnue::BLACK }) {   // W1 rows of pieces that are on the board, in both views
            int features[nnue::MAX_ACTIVE];
            const int n = nnue::ActiveFeatures(p.st, view, features);
            for (int k = 0; k < 90; ++k) {
                const int f = features[rng() % n], j = (int)(rng() % H);
                if (nearCorner(j)) { ++skipped; continue; }
                check(net->W1[f][j], grads->W1[f][j], view == nnue::WHITE ? "W1 (White's view)" : "W1 (Black's view)");
            }
        }
        for (int k = 0; k < 20; ++k) {                    // any W1 row: inactive rows must get exactly 0
            const int f = (int)(rng() % nnue::NUM_FEATURES), j = (int)(rng() % H);
            if (nearCorner(j)) { ++skipped; continue; }
            check(net->W1[f][j], grads->W1[f][j], "W1 (any row)");
        }
    }
    if (bad) { std::cout << "  " << bad << " of " << checked << " gradients wrong\n"; ok = false; }

    // Gradients add up: the same position twice gives exactly twice the gradients of once.
    nnue::TrainingPos p;
    p.st = StartPosition(); p.score = -60; p.result = 0.5f;
    auto twice = std::make_unique<nnue::Gradients>();
    nnue::Clear(*grads); nnue::Clear(*twice);
    nnue::Backward(*net, p, nnue::DEFAULT_LAMBDA, *grads);
    nnue::Backward(*net, p, nnue::DEFAULT_LAMBDA, *twice);
    nnue::Backward(*net, p, nnue::DEFAULT_LAMBDA, *twice);
    bool adds = twice->b2 == 2 * grads->b2;
    for (int j = 0; j < 2 * H && adds; ++j) adds = twice->W2[j] == 2 * grads->W2[j];
    for (int j = 0; j < H && adds; ++j) adds = twice->b1[j] == 2 * grads->b1[j];
    if (!adds) { std::cout << "  Backward does not add into the gradients (+=)\n"; ok = false; }

    std::cout << "  gradient check: " << checked - bad << " of " << checked << " gradients correct ("
              << skipped << " skipped near a clamp corner)" << (adds ? ", gradients add up" : "") << "\n";
    return ok;
}

// Overfit 10 positions: train a random network (Backward + AdamStep) on only 10 very different positions with
// random scores and results. A working trainer learns them by heart, so the average loss must drop to almost 0.
// This checks that target, gradients and Adam work TOGETHER: if any of them is wrong, the loss stays high.
inline bool TestNnueOverfit() {
    bool ok = true;
    auto net = std::make_unique<nnue::Network>();
    auto grads = std::make_unique<nnue::Gradients>();
    auto adam = std::make_unique<nnue::Adam>();
    nnue::InitRandom(*net, 1);
    nnue::Clear(*adam);

    const char *fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1",
        "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 4 4",
        "8/5k2/3p4/1p1Pp2p/pP2Pp1P/P4P1K/8/8 w - - 0 1",
        "4k3/8/8/8/8/8/8/R3K3 w - - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w - - 0 1",
        "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1",
        "6k1/5ppp/8/8/8/8/5PPP/3R2K1 b - - 0 1",
        "rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3",
        "8/8/4k3/8/8/4K3/4P3/8 w - - 0 1",
    };
    std::vector<nnue::TrainingPos> positions;
    std::mt19937 rng(7);
    for (const char *fen : fens) {
        nnue::TrainingPos p;
        p.st = FromFen(fen);
        p.score = (int)(rng() % 1201) - 600;            // -600 .. +600, White's view
        p.result = (float)(rng() % 3) * 0.5f;           // 0, 0.5 or 1
        positions.push_back(p);
    }

    auto averageLoss = [&]() {                          // without changing anything
        float sum = 0.0f;
        for (const nnue::TrainingPos &p : positions)
            sum += nnue::Loss(nnue::Prediction(nnue::Forward(*net, p.st)), nnue::Target(p));
        return sum / positions.size();
    };
    const float before = averageLoss();
    for (int step = 0; step < 1000; ++step) {
        nnue::Clear(*grads);
        for (const nnue::TrainingPos &p : positions) nnue::Backward(*net, p, nnue::DEFAULT_LAMBDA, *grads);
        nnue::AdamStep(*net, *grads, (int)positions.size(), *adam, 0.01f);
    }
    const float after = averageLoss();

    // Random start: about 0.05. Learned by heart: well under 0.001 (about 0.000000 in practice).
    if (!(after < 0.001f && after < before / 50)) {
        std::cout << "  overfit: loss " << before << " -> " << after << " after 1000 steps (expected < 0.001)\n";
        ok = false;
    }
    std::cout << "  overfit 10 positions: loss " << before << " -> " << after << " after 1000 Adam steps\n";
    return ok;
}

// Pack / Unpack: a TrainingPos packed into 32 bytes and unpacked again must give the same pieces (the network's
// features from both views), side to move, score and result. Castling, en passant, the move counters and the
// history are not kept (the network doesn't use them), so those are not compared.
inline bool TestNnuePackUnpack() {
    bool ok = true;
    std::mt19937 rng(3);
    const float results[3] = { 0.0f, 0.5f, 1.0f };
    long positions = 0, bad = 0;
    auto check = [&](const nnue::TrainingPos &p, const char *what) {
        ++positions;
        const nnue::TrainingPos q = nnue::Unpack(nnue::Pack(p));
        bool same = q.st.whiteToMove == p.st.whiteToMove && q.score == p.score && q.result == p.result;
        for (int view : { nnue::WHITE, nnue::BLACK }) {
            int a[nnue::MAX_ACTIVE], b[nnue::MAX_ACTIVE];
            const int na = nnue::ActiveFeatures(p.st, view, a), nb = nnue::ActiveFeatures(q.st, view, b);
            if (na != nb) same = false;
            for (int i = 0; same && i < na; ++i) if (a[i] != b[i]) same = false;
        }
        if (!same && ++bad <= 5) std::cout << "  pack/unpack changed " << what << ": " << nnue::ToLine(p) << "\n";
    };
    // Edge cases: a full board (32 pieces), only two kings, extreme scores, every result.
    nnue::TrainingPos e;
    e.st = StartPosition(); e.score = 32767; e.result = 1.0f;   check(e, "the start position");
    e.st = FromFen("4k3/8/8/8/8/8/8/4K3 b - - 0 1"); e.score = -32767; e.result = 0.0f;   check(e, "two kings");
    e.st = FromFen("7k/8/8/8/8/8/8/K7 w - - 0 1"); e.score = 0; e.result = 0.5f;   check(e, "kings in the corners");
    // Many random positions with random scores and results.
    ForEachRandomPosition(300, 200, [&](const GameState &s) {
        nnue::TrainingPos p;
        p.st = s;
        p.score = (int)(rng() % 6001) - 3000;
        p.result = results[rng() % 3];
        check(p, "a random position");
    });
    if (bad) { std::cout << "  " << bad << " of " << positions << " positions changed\n"; ok = false; }
    std::cout << "  pack/unpack: " << positions - bad << " of " << positions << " positions identical (32 bytes each)\n";
    return ok;
}

// LoadDataset on a small temp file: the right counts, a bad line skipped and counted, the validation share split
// off, nothing lost or duplicated (the same positions come back, shuffled), and a missing file refused.
inline bool TestNnueLoadDataset() {
    bool ok = true;
    namespace fs = std::filesystem;
    const std::string file = (fs::temp_directory_path() / "chessfish_nnue_dataset_test.txt").string();

    // 200 positions from random games (score = its number, so every line is different), plus one broken line.
    std::vector<std::string> lines;
    ForEachRandomPosition(5, 60, [&](const GameState &s) {
        if (lines.size() >= 200) return;
        nnue::TrainingPos p;
        p.st = s; p.score = (int)lines.size(); p.result = 0.5f;
        lines.push_back(nnue::ToLine(p));
    });
    {
        std::ofstream out(file, std::ios::binary);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            out << lines[i] << "\n";
            if (i == 50) out << "this is not a training line\n";
        }
    }

    nnue::Dataset data;
    long long badLines = 0;
    if (!nnue::LoadDataset({ file }, 0.1, 7, data, badLines)) {
        std::cout << "  LoadDataset could not read " << file << "\n";
        ok = false;
    } else {
        const std::size_t total = data.train.size() + data.validation.size();
        const std::size_t expectedValidation = lines.size() / 10;   // 10% of 200 = 20
        if (total != lines.size()) { std::cout << "  LoadDataset kept " << total << " of " << lines.size() << " positions\n"; ok = false; }
        if (badLines != 1) { std::cout << "  LoadDataset counted " << badLines << " bad lines (expected 1)\n"; ok = false; }
        if (data.validation.size() != expectedValidation) {
            std::cout << "  validation set has " << data.validation.size() << " positions (expected " << expectedValidation << ")\n"; ok = false;
        }
        // Every score 0..199 must appear exactly once over both sets: nothing lost, nothing doubled.
        std::vector<int> seen(lines.size(), 0);
        bool inOrder = true;
        int previous = -1;
        for (const auto *set : { &data.train, &data.validation })
            for (const nnue::PackedPos &k : *set) {
                if (k.score >= 0 && k.score < (int)seen.size()) ++seen[k.score];
                if (k.score < previous) inOrder = false;
                previous = k.score;
            }
        for (std::size_t i = 0; i < seen.size(); ++i)
            if (seen[i] != 1) { std::cout << "  position " << i << " appears " << seen[i] << " times\n"; ok = false; break; }
        if (inOrder) { std::cout << "  LoadDataset did not shuffle\n"; ok = false; }
    }
    nnue::Dataset none;
    long long noBad = 0;
    if (nnue::LoadDataset({ file + ".missing" }, 0.01, 1, none, noBad)) { std::cout << "  LoadDataset accepted a missing file\n"; ok = false; }

    std::error_code ec;
    fs::remove(file, ec);
    std::cout << "  LoadDataset: " << (ok ? "200 positions + 1 bad line, 10% validation, shuffled, nothing lost, missing file refused"
                                         : std::string("FAILED")) << "\n";
    return ok;
}

inline bool RunNnueTrainerTests() {
    bool ok = true;
    ok &= TestNnueLoss();
    ok &= TestNnueGradientCheck();
    ok &= TestNnueOverfit();
    ok &= TestNnuePackUnpack();
    ok &= TestNnueLoadDataset();
    return ok;
}

// ---- NNUE engine (phase 5): the network as the engine's evaluation ----
// These tests use their own small random network, saved to the temp folder: they don't depend on a net in
// nnue/release/ or nnue/nets/. At the end the engine is set back to "no net" (PeSTO), so nothing after them is affected.

// LoadEvalFile: a missing file or an empty path is refused, a good file is loaded, and a failed load keeps the
// network that was loaded before.
inline bool TestNnueLoadEvalFile(const std::string &netFile) {
    bool ok = true;
    nnue::g_net.reset();
    if (nnue::LoadEvalFile(netFile + ".missing") || nnue::g_net) { std::cout << "  LoadEvalFile accepted a missing file\n"; ok = false; }
    if (nnue::LoadEvalFile("") || nnue::g_net) { std::cout << "  LoadEvalFile accepted an empty path\n"; ok = false; }
    if (!nnue::LoadEvalFile(netFile) || !nnue::g_net) { std::cout << "  LoadEvalFile could not load " << netFile << "\n"; ok = false; }
    const nnue::Network *before = nnue::g_net.get();
    if (nnue::LoadEvalFile(netFile + ".missing") || nnue::g_net.get() != before || nnue::g_netFile != netFile) {
        std::cout << "  a failed LoadEvalFile changed the loaded network\n"; ok = false;
    }
    std::cout << "  LoadEvalFile: missing file and empty path refused, good file loaded, failed load keeps the net"
              << (ok ? "" : " FAILED") << "\n";
    return ok;
}

// NnueEvaluate: centipawns from WHITE's view. For every position: equal to Forward * 400 for the side to move, with
// the sign turned for Black, and a position and its colour-flipped twin get exactly opposite scores.
// NnueEvaluate (phase 7: the cached int16 accumulator + integer output layer): centipawns from WHITE's view.
// It must be EXACTLY QuantizedEvaluate (the same int16 network, computed from scratch), close to the float network
// (Forward x 400 for the side to move, sign turned for Black), and exactly symmetric: a position and its
// colour-flipped twin get opposite scores.
inline bool TestNnueEvaluate() {
    bool ok = true;
    long positions = 0, notExact = 0, notSymmetric = 0;
    double sumDiff = 0, maxDiff = 0;
    ForEachRandomPosition(300, 200, [&](const GameState &s) {
        ++positions;
        const int e = nnue::NnueEvaluate(s);                  // s's cache is carried along the game (incremental)
        const int exact = nnue::QuantizedEvaluate(*nnue::g_qnet, s);
        if (e != exact && ++notExact <= 3)
            std::cout << "  NnueEvaluate " << e << ", QuantizedEvaluate " << exact << " in " << ToFen(s) << "\n";
        const long sideToMove = std::lround(nnue::Forward(*nnue::g_net, s) * nnue::EVAL_SCALE);
        const double d = std::abs(e - std::clamp(sideToMove, -20000L, 20000L) * (s.whiteToMove ? 1 : -1));
        sumDiff += d; maxDiff = std::max(maxDiff, d);
        const int f = nnue::NnueEvaluate(ColourFlipped(s));
        if (e + f != 0 && ++notSymmetric <= 3)
            std::cout << "  NnueEvaluate " << e << " but " << f << " for the colour-flipped twin of " << ToFen(s) << "\n";
    });
    const double average = sumDiff / positions;
    if (notExact || notSymmetric || average > 5 || maxDiff > 40) {
        std::cout << "  " << notExact << " not equal to QuantizedEvaluate, " << notSymmetric << " not symmetric, of " << positions
                  << "; vs float " << average << " cp on average, " << maxDiff << " cp at most\n";
        ok = false;
    }
    std::cout << "  NnueEvaluate: " << positions << " random positions: = QuantizedEvaluate exactly, vs float " << average
              << " cp on average (" << maxDiff << " at most), flipped = negated" << (ok ? "" : " FAILED") << "\n";
    return ok;
}

// Evaluate (engines/Minimax.h): PeSTO without a net, the net with one. And a search with the net still finds
// a mate in one and plays a legal move (mates are found by the search, not by the evaluation).
inline bool TestNnueSearchWithNet(const std::string &netFile) {
    bool ok = true;
    const GameState pos = FromFen("r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 4 4");
    nnue::g_net.reset();
    if (Evaluate(pos) != EvaluateMaterial(pos)) { std::cout << "  Evaluate without a net is not PeSTO\n"; ok = false; }
    nnue::LoadEvalFile(netFile);
    if (Evaluate(pos) != nnue::NnueEvaluate(pos)) { std::cout << "  Evaluate with a net is not the net\n"; ok = false; }

    auto *const oldCallback = g_searchInfoCallback;   // the UCI tests leave one that prints "info depth" lines
    g_searchInfoCallback = nullptr;
    GameState mate = FromFen("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1");   // Rd1-d8 mate
    const auto mv = RunEngine(EngineType::MinimaxIterative, mate, 4, 100000);
    if (mv.first != SquareFromName("d1") || mv.second != SquareFromName("d8")) {
        std::cout << "  search with the net: expected Rd1-d8 mate, got " << mv.first << "-" << mv.second << "\n"; ok = false;
    }
    GameState start = StartPosition();
    const auto first = RunEngine(EngineType::MinimaxIterative, start, 5, 100000);
    bool legal = false;
    for (const auto &m : GenerateAllMoves(start)) if (m == first) legal = true;
    if (!legal) { std::cout << "  search with the net returned an illegal move from the start position\n"; ok = false; }
    g_searchInfoCallback = oldCallback;

    std::cout << "  search: Evaluate = PeSTO without a net and the net with one; with the net it finds a mate in one"
                 " and plays a legal move" << (ok ? "" : " FAILED") << "\n";
    return ok;
}

// LoadFromMemory (what the embedded net uses): the bytes of a saved net give exactly the same network as Load from
// the file; a block that is too short, too long or has a wrong header is refused and leaves the network unchanged.
inline bool TestNnueLoadFromMemory(const std::string &netFile) {
    bool ok = true;
    std::vector<unsigned char> bytes;
    {
        std::ifstream in(netFile, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), {});
    }
    auto fromFile = std::make_unique<nnue::Network>();
    auto fromMemory = std::make_unique<nnue::Network>();
    nnue::Clear(*fromMemory);
    if (bytes.size() != nnue::NET_FILE_BYTES) { std::cout << "  test net has " << bytes.size() << " bytes\n"; ok = false; }
    if (!nnue::Load(*fromFile, netFile)) { std::cout << "  Load could not read the test net\n"; ok = false; }
    if (!nnue::LoadFromMemory(*fromMemory, bytes.data(), bytes.size())) { std::cout << "  LoadFromMemory refused a good block\n"; ok = false; }
    else if (std::memcmp(fromFile.get(), fromMemory.get(), sizeof(nnue::Network)) != 0) {
        std::cout << "  LoadFromMemory gives a different network than Load\n"; ok = false;
    }

    // Broken blocks: each must be refused, and fromMemory must stay the good network.
    std::vector<unsigned char> longer = bytes; longer.push_back(0);
    std::vector<unsigned char> wrongMagic = bytes; wrongMagic[0] = 'X';
    std::vector<unsigned char> wrongH = bytes; wrongH[4] ^= 1;
    const std::pair<const std::vector<unsigned char> *, const char *> broken[] = {
        { &longer, "one byte too long" }, { &wrongMagic, "wrong header" }, { &wrongH, "wrong H" } };
    for (const auto &[block, what] : broken)
        if (nnue::LoadFromMemory(*fromMemory, block->data(), block->size())) { std::cout << "  LoadFromMemory accepted a block with " << what << "\n"; ok = false; }
    if (nnue::LoadFromMemory(*fromMemory, bytes.data(), bytes.size() - 1)) { std::cout << "  LoadFromMemory accepted a block one byte too short\n"; ok = false; }
    if (nnue::LoadFromMemory(*fromMemory, nullptr, 0)) { std::cout << "  LoadFromMemory accepted no data\n"; ok = false; }
    if (std::memcmp(fromFile.get(), fromMemory.get(), sizeof(nnue::Network)) != 0) { std::cout << "  a refused block changed the network\n"; ok = false; }

    std::cout << "  LoadFromMemory: same network as from the file; too short, too long, wrong header, wrong H and no data refused"
              << (ok ? "" : " FAILED") << "\n";
    return ok;
}

// Phase 7a: the int16 network. ToInt16 rounds and clamps; Quantize scales W1/b1 by QA, W2 by QB and b2 by QA*QB;
// QuantizedEvaluate (computed from scratch) is close to the float evaluation, and exactly symmetric:
// whole numbers have no rounding that depends on the order of the additions.
inline bool TestNnueQuantized() {
    bool ok = true;
    struct Case { float in; int16_t out; };
    const Case cases[] = { { 0.4f, 0 }, { 0.6f, 1 }, { -0.6f, -1 }, { 111.49f, 111 }, { 111.5f, 112 },
                           { 1e9f, 32767 }, { -1e9f, -32767 } };
    for (const Case &c : cases)
        if (nnue::ToInt16(c.in) != c.out) { std::cout << "  ToInt16(" << c.in << ") = " << nnue::ToInt16(c.in) << ", expected " << c.out << "\n"; ok = false; }

    if (!nnue::g_qnet) { std::cout << "  loading a net did not make the int16 version (g_qnet)\n"; return false; }
    const nnue::Network &f = *nnue::g_net;
    const nnue::QNet &q = *nnue::g_qnet;
    bool scaled = q.b2 == (int32_t)std::lround(f.b2 * nnue::QA * nnue::QB);
    for (int i = 0; i < nnue::NUM_FEATURES && scaled; i += 97)
        for (int j = 0; j < nnue::H; j += 13) scaled = scaled && q.W1[i][j] == nnue::ToInt16(f.W1[i][j] * nnue::QA);
    for (int j = 0; j < nnue::H; ++j) scaled = scaled && q.b1[j] == nnue::ToInt16(f.b1[j] * nnue::QA);
    for (int j = 0; j < 2 * nnue::H; ++j) scaled = scaled && q.W2[j] == nnue::ToInt16(f.W2[j] * nnue::QB);
    if (!scaled) { std::cout << "  Quantize: a weight is not scaled as expected (W1, b1 x QA; W2 x QB; b2 x QA x QB)\n"; ok = false; }

    long positions = 0, notSymmetric = 0;
    double sumDiff = 0, maxDiff = 0;
    ForEachRandomPosition(300, 200, [&](const GameState &s) {
        ++positions;
        const int qe = nnue::QuantizedEvaluate(q, s);
        const long sideToMove = std::lround(nnue::Forward(f, s) * nnue::EVAL_SCALE);   // the float network
        const double d = std::abs(qe - std::clamp(sideToMove, -20000L, 20000L) * (s.whiteToMove ? 1 : -1));
        sumDiff += d; maxDiff = std::max(maxDiff, d);
        if (nnue::QuantizedEvaluate(q, ColourFlipped(s)) != -qe && ++notSymmetric <= 3)
            std::cout << "  QuantizedEvaluate is not symmetric in " << ToFen(s) << "\n";
    });
    const double average = sumDiff / positions;
    if (notSymmetric) { std::cout << "  " << notSymmetric << " of " << positions << " positions not symmetric\n"; ok = false; }
    if (average > 5 || maxDiff > 40) {
        std::cout << "  int16 vs float too far apart: " << average << " cp on average, " << maxDiff << " cp at most\n"; ok = false;
    }
    std::cout << "  int16 network: ToInt16 and Quantize correct; vs float " << average << " cp on average, " << maxDiff
              << " cp at most, " << positions << " positions; exactly symmetric" << (ok ? "" : " FAILED") << "\n";
    return ok;
}

// Phase 7c: Refresh fills the cached accumulator of a position for both views (WHITE, BLACK) with b1 + the int16 rows
// of its pieces, and records for which pieces it is (nnueBoards) and that it is valid.
inline bool TestNnueRefresh() {
    bool ok = true;
    const nnue::QNet &q = *nnue::g_qnet;
    long positions = 0, bad = 0;
    GameState fresh = StartPosition();
    if (fresh.nnueValid) { std::cout << "  a new GameState starts with a valid NNUE cache\n"; ok = false; }
    ForEachRandomPosition(200, 200, [&](const GameState &s) {
        ++positions;
        GameState st = s;
        st.nnueValid = false;
        nnue::Refresh(st);
        bool same = st.nnueValid;
        for (int p = 0; p < 12 && same; ++p)
            same = (st.nnueBoards.*ZOBRIST_BITBOARD[p]) == (st.bitboards.*ZOBRIST_BITBOARD[p]);
        for (int view : { nnue::WHITE, nnue::BLACK }) {      // the straightforward way: b1 + the row of every active feature
            int features[nnue::MAX_ACTIVE];
            const int n = nnue::ActiveFeatures(st, view, features);
            for (int j = 0; j < nnue::H && same; ++j) {
                int32_t expected = q.b1[j];
                for (int k = 0; k < n; ++k) expected += q.W1[features[k]][j];
                same = st.nnueAcc[view][j] == expected;
            }
        }
        if (!same && ++bad <= 3) std::cout << "  Refresh gave a wrong cache for " << ToFen(s) << "\n";
    });
    if (bad) { std::cout << "  " << bad << " of " << positions << " positions wrong\n"; ok = false; }
    std::cout << "  Refresh: " << positions - bad << " of " << positions << " positions: both views = b1 + rows, pieces recorded, valid"
              << (ok ? "" : " FAILED") << "\n";
    return ok;
}

// Phase 7d: Update. A position copied from its parent inherits the parent's cache; Update must bring it to EXACTLY
// what Refresh computes from scratch. Random games, where the position before a move is sometimes not evaluated (so
// one to several moves pile up: the incremental path and the "too many changes -> Refresh" path both get used),
// plus special moves: castling, en passant, promotion with capture, and a null move (nothing changes).
inline bool TestNnueUpdate() {
    bool ok = true;
    long checks = 0, bad = 0;
    std::mt19937 rng(21);
    auto compare = [&](const GameState &st, const char *what) {
        ++checks;
        nnue::Update(st);
        GameState fresh = st;
        fresh.nnueValid = false;
        nnue::Refresh(fresh);
        bool same = st.nnueValid;
        for (int p = 0; p < 12 && same; ++p) same = (st.nnueBoards.*ZOBRIST_BITBOARD[p]) == (st.bitboards.*ZOBRIST_BITBOARD[p]);
        for (int v = 0; v < 2 && same; ++v)
            for (int j = 0; j < nnue::H && same; ++j) same = st.nnueAcc[v][j] == fresh.nnueAcc[v][j];
        if (!same && ++bad <= 3) std::cout << "  Update != Refresh after " << what << ": " << ToFen(st) << "\n";
    };

    // Random games from the test start positions. Before each move the position is evaluated with probability 1/2,
    // so a child inherits a cache that is 1, 2, 3 ... moves old.
    const auto fens = TestStartFens();
    std::vector<std::pair<int, int>> moves;
    for (int g = 0; g < 300; ++g) {
        GameState s = FromFen(fens[g % fens.size()]);
        for (int ply = 0; ply < 160; ++ply) {
            GenerateAllMoves(s, moves);
            if (moves.empty() || s.halfmoveClock >= 100) break;
            if (rng() % 2) compare(s, "a random game move");
            const auto mv = moves[rng() % moves.size()];
            GameState child = s;                         // the child inherits s's cache, as in the search
            MovePiece(child, mv.first, mv.second);
            s = child;
        }
        compare(s, "the end of a random game");
    }

    // Special moves, each from an evaluated parent.
    struct Special { const char *fen, *move, *what; };
    const Special specials[] = {
        { "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1g1", "white castles short" },
        { "r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", "e8c8", "black castles long" },
        { "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", "e5d6", "en passant" },
        { "1n2k3/P7/8/8/8/8/8/4K3 w - - 0 1", "a7b8", "promotion with capture" },
    };
    for (const Special &sp : specials) {
        GameState parent = FromFen(sp.fen);
        nnue::Update(parent);
        GameState child = parent;
        MovePiece(child, SquareFromName(sp.move), SquareFromName(sp.move, 2));
        compare(child, sp.what);
    }
    GameState parent = StartPosition();
    nnue::Update(parent);
    GameState nullMove = parent;                         // same pieces, other side to move: 0 changes
    nullMove.whiteToMove = !nullMove.whiteToMove;
    compare(nullMove, "a null move");

    if (bad) { std::cout << "  " << bad << " of " << checks << " checks wrong\n"; ok = false; }
    std::cout << "  Update: " << checks - bad << " of " << checks << " positions identical to Refresh (random games with"
                 " 1+ moves since the last evaluation, castling, en passant, promotion, null move)" << (ok ? "" : " FAILED") << "\n";
    return ok;
}

// Hand-written AVX2 (phase 8): OutputLayerAvx2, AddRowAvx2 and SubRowAvx2 must give EXACTLY what the plain versions
// give, for any input: accumulator values below 0 and above QA (the clamp), weights over the whole int16 range,
// sums that wrap around in int16, and an accumulator that is not 32-byte aligned (as nnueAcc in GameState).
// In a build without AVX2 there is nothing to compare: the plain code is the only code.
inline bool TestNnueAvx2() {
#ifdef __AVX2__
    bool ok = true;
    std::mt19937 rng(31);
    std::uniform_int_distribution<int> any(-32768, 32767), accDist(-600, 600), weightDist(-3000, 3000);
    alignas(64) int16_t w2[2 * nnue::H];
    alignas(64) int16_t row[nnue::H];
    int16_t us[nnue::H + 1], them[nnue::H + 1];           // +1: used from index 1, so not 32-byte aligned
    int16_t a1[nnue::H + 1], a2[nnue::H + 1];

    long outputBad = 0, rowBad = 0;
    const int rounds = 20000;
    for (int t = 0; t < rounds; ++t) {
        const bool extreme = t % 10 == 0;                  // every 10th round: the whole int16 range everywhere
        for (int j = 0; j < 2 * nnue::H; ++j) w2[j] = (int16_t)(extreme ? any(rng) : weightDist(rng));
        for (int j = 0; j < nnue::H; ++j) {
            us[j + 1]   = (int16_t)(extreme ? any(rng) : accDist(rng));
            them[j + 1] = (int16_t)(extreme ? any(rng) : accDist(rng));
        }
        const int32_t plain = nnue::OutputLayerScalar(us + 1, them + 1, w2);
        const int32_t fast  = nnue::OutputLayerAvx2(us + 1, them + 1, w2);
        if (plain != fast && ++outputBad <= 3)
            std::cout << "  OutputLayerAvx2 " << fast << " != OutputLayerScalar " << plain << " (round " << t << ")\n";

        for (int j = 0; j < nnue::H; ++j) { row[j] = (int16_t)any(rng); a1[j + 1] = a2[j + 1] = (int16_t)any(rng); }
        if (t % 2) { nnue::AddRowScalar(a1 + 1, row); nnue::AddRowAvx2(a2 + 1, row); }
        else       { nnue::SubRowScalar(a1 + 1, row); nnue::SubRowAvx2(a2 + 1, row); }
        for (int j = 1; j <= nnue::H; ++j)
            if (a1[j] != a2[j] && ++rowBad <= 3)
                std::cout << "  " << (t % 2 ? "AddRowAvx2" : "SubRowAvx2") << " value " << j - 1 << ": " << a2[j]
                          << " != " << a1[j] << " (round " << t << ")\n";
    }
    // The dispatchers must pick the AVX2 versions in this build.
    const int32_t viaDispatch = nnue::OutputLayer(us + 1, them + 1, w2);
    if (viaDispatch != nnue::OutputLayerAvx2(us + 1, them + 1, w2)) { std::cout << "  OutputLayer != OutputLayerAvx2\n"; ok = false; }

    if (outputBad || rowBad) ok = false;
    std::cout << "  AVX2: output layer " << rounds - outputBad << " of " << rounds << ", AddRow/SubRow " << rounds
              << " rows with " << rowBad << " wrong values (clamp, full int16 range, wrap-around, unaligned)"
              << (ok ? "" : " FAILED") << "\n";
    return ok;
#else
    std::cout << "  AVX2: not in this build (no -mavx2 / -march=native with AVX2): only the plain code, nothing to compare\n";
    return true;
#endif
}

inline bool RunNnueEngineTests() {
    namespace fs = std::filesystem;
    const std::string netFile = (fs::temp_directory_path() / "chessfish_nnue_engine_test.nnue").string();
    auto net = std::make_unique<nnue::Network>();
    nnue::InitRandom(*net, 11);
    for (int j = 0; j < nnue::H; ++j) net->b1[j] = 0.002f * (j % 50) - 0.05f;   // InitRandom sets biases to 0: give them
    net->b2 = 0.037f;                                                          // values, so scaling mistakes show up
    if (!nnue::Save(*net, netFile)) { std::cout << "  could not write the test net " << netFile << "\n"; return false; }

    bool ok = true;
    ok &= TestNnueAvx2();                  // needs no net
    ok &= TestNnueLoadFromMemory(netFile);
    ok &= TestNnueLoadEvalFile(netFile);
    if (nnue::g_net) {                     // the next ones need a loaded net
        ok &= TestNnueEvaluate();
        ok &= TestNnueQuantized();
        ok &= TestNnueRefresh();
        ok &= TestNnueUpdate();
        ok &= TestNnueSearchWithNet(netFile);
    }
    nnue::g_net.reset();                   // back to PeSTO for whatever runs next
    nnue::g_qnet.reset();
    ClearTranspositionTable();
    std::error_code ec;
    fs::remove(netFile, ec);
    return ok;
}