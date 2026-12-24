#pragma once
// ChessFishTiming: how fast are the parts of the engine?
//
//   movegen  perft on the test positions (nodes/s, counts checked) and the move functions,
//            each called in batches on the same 10,000 positions
//   pieces   GenerateMovesForSquare split by piece type (pawns, knights, ... king) on those positions:
//            which piece's move generation takes the most time
//   situations  GenerateMovesForSquare per piece type and situation: the shortcut, on a line through
//            its own king, side in check, en passant, promotion, castling rights (why a piece is slow)
//   squares  GenerateMovesForSquare per piece type and start square: a heat map per piece (where it
//            is slow). Own, faster settings (SQUARES_* in settings.hpp)
//   eval     EvaluateMaterial on those positions
//   search   fixed-depth searches: nodes/s, and the total node count (must not change when you
//            only make things faster)
//
// How a speed is measured: the clock is read once around a batch of many calls (not around
// each call), every result goes into a checksum (so the compiler can't skip the work), and each
// measurement is repeated (settings.hpp: REPEATS); the median is used.
//
// Every run is saved as <date>_<time>_<part>.csv in timing/results/, or in timing/results/<label>/
// when it has a label (e.g. "battery"): each label is its own group of runs, with its own baseline.
// Each run is compared with two earlier runs of the same part in the same folder:
//   - the baseline: a run you chose as reference (SET_BASELINE / --baseline); the first run of a
//     part becomes the baseline automatically. baseline_<part>.txt says which file it is.
//   - the previous run: the newest file of that part.
// change = new speed / old speed - 1. Changes smaller than NOISE_PERCENT or than the spread of
// the repeats are shown as "~" (noise).
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <thread>
#include <unistd.h>
#include "settings.hpp"
#include "../Fen.h"
#include "../tests/Moves.h"   // Perft, CountLegalMoves, PERFT_CASES
#include "../tests/State.h"   // ForEachRandomPosition (random games with a fixed seed)
#include "../engines/General.h"
#include "../engines/TranspositionTable.h"

namespace timing {

// Raise this when a change to this file changes what is measured or how the checksum is made:
// runs with a different (or no) bench version are not compared on their checksum.
inline constexpr int BENCH_VERSION = 1;

struct Result {                 // one line of the results
    std::string name, unit;     // e.g. "GenerateAllMoves", "calls/s"
    double median = 0, spreadPct = 0;
    std::vector<double> repeats; // every repeat's speed, in the order measured
};
struct Run {                    // one run of one part
    std::string part, file, label, commit, host, build, bench;   // bench: BENCH_VERSION ("" = older file)
    std::string pieces;         // pieces part only: how many pieces of each type, e.g. "pawn:52113;knight:9120;..." (per batch)
    double positions = 0;       // pieces part only: positions per batch
    uint64_t checksum = 0;
    std::vector<Result> results;
    const Result *find(const std::string &n) const {
        for (const auto &r : results) if (r.name == n) return &r;
        return nullptr;
    }
};

inline std::string ResultsDir() {
#ifdef TIMING_RESULTS_DIR
    return TIMING_RESULTS_DIR;
#else
    return "timing/results";
#endif
}

// The folder of a label: timing/results/<label>, or timing/results itself without a label.
// Characters that can't be in a folder name become '_'.
inline std::string RunDir(const std::string &label) {
    if (label.empty()) return ResultsDir();
    std::string safe;
    for (char c : label) safe += (std::isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') ? c : '_';
    return ResultsDir() + "/" + safe;
}

// Spread of a set of speeds, in % of their median: the middle half (interquartile range,
// 25th to 75th percentile). One disturbed repeat out of 15 barely moves it, unlike max - min.
// With fewer than 4 values there is no middle half: max - min is used.
inline double SpreadPct(std::vector<double> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    const double med = n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
    if (med <= 0) return 0;
    if (n < 4) return (v.back() - v.front()) / med * 100.0;
    auto at = [&](double q) { const double x = q * (n - 1); const size_t i = (size_t)x; const double f = x - i;
                              return i + 1 < n ? v[i] * (1 - f) + v[i + 1] * f : v[i]; };
    return (at(0.75) - at(0.25)) / med * 100.0;
}

// median and spread of the repeats
inline void Summarise(std::vector<double> v, Result &r) {
    r.repeats = v;
    std::sort(v.begin(), v.end());
    r.median = v[v.size() / 2];
    r.spreadPct = SpreadPct(v);
}

// Times `batch` (which does `perBatch` units of work and returns a checksum part) so one
// measurement takes about SECONDS_PER_MEASUREMENT; repeats it REPEATS times. Result: units/s.
template <class F>
inline Result Measure(const std::string &name, const std::string &unit, double perBatch, F batch, uint64_t &checksum, int repeats,
                      double seconds = timing_settings::SECONDS_PER_MEASUREMENT) {
    using clock = std::chrono::steady_clock;
    // calibrate: how many batches fill one measurement?
    // the checksum comes from exactly one batch, so it's the same every run; the timed batches
    // go into `sink`, which is printed nowhere but keeps the compiler from skipping the work
    static volatile uint64_t sink = 0;
    // then untimed batches for a fifth of a measurement: this function's own warm-up (its code and
    // data in the caches, the branch predictor trained), and a better estimate of one batch's time
    auto t0 = clock::now(); checksum += batch();
    int warm = 1; uint64_t w = 0;
    while (std::chrono::duration<double>(clock::now() - t0).count() < seconds / 5) { w += batch(); ++warm; }
    sink = sink + w;
    double one = std::chrono::duration<double>(clock::now() - t0).count() / warm;
    int batches = std::max(1, (int)(seconds / std::max(one, 1e-6)));
    std::vector<double> speeds;
    for (int r = 0; r < repeats; ++r) {
        auto t = clock::now();
        uint64_t local = 0;
        for (int b = 0; b < batches; ++b) local += batch();
        sink = sink + local;
        double s = std::chrono::duration<double>(clock::now() - t).count();
        speeds.push_back(batches * perBatch / s);
    }
    Result res; res.name = name; res.unit = unit;
    Summarise(speeds, res);
    return res;
}

// The fixed set of positions: every few moves of random games (same seed every run)
inline std::vector<GameState> TimingPositions(int count) {
    static std::map<int, std::vector<GameState>> cache;   // made once per run of the program
    if (auto it = cache.find(count); it != cache.end()) return it->second;
    std::vector<GameState> &out = cache[count];
    long n = 0;
    ForEachRandomPosition(count / 10 + 50, 120, [&](const GameState &s) {
        if ((int)out.size() < count && ++n % 3 == 0) out.push_back(s);
    });
    return out;
}

inline std::string Human(double v) {
    char b[32];
    if (v >= 1e9) std::snprintf(b, sizeof b, "%.2f G", v / 1e9);
    else if (v >= 1e6) std::snprintf(b, sizeof b, "%.2f M", v / 1e6);
    else if (v >= 1e3) std::snprintf(b, sizeof b, "%.2f k", v / 1e3);
    else std::snprintf(b, sizeof b, "%.2f", v);
    return b;
}

// Warm-up: run move generation for `seconds` and throw the time away, so the CPU has clocked up
// and the caches are warm before anything is measured.
inline void WarmUp(double seconds) {
    if (seconds <= 0) return;
    const auto positions = TimingPositions(timing_settings::POSITIONS);
    std::vector<std::pair<int,int>> moves;
    static volatile uint64_t sink = 0;
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    uint64_t c = 0;
    while (std::chrono::steady_clock::now() < end)
        for (const auto &p : positions) { GenerateAllMoves(p, moves); c += moves.size() + (uint64_t)EvaluateMaterial(p); }
    sink = sink + c;
}

// ---------------------------------------------------------------- the three parts
inline void PartMovegen(Run &run, int repeats) {
    uint64_t &cs = run.checksum;
    // perft: each test position to the depths in PERFT_CASES, repeated like the functions so even
    // the short ones are measured for SECONDS_PER_MEASUREMENT; the counts must still be right
    for (const PerftCase &pc : PERFT_CASES) {
        const GameState pos = FromFen(std::string(pc.fen));
        const int d = (int)pc.expected.size();
        const uint64_t want = pc.expected.back();
        bool wrong = false;
        std::string shortName = pc.name; shortName = shortName.substr(0, shortName.find(" ("));
        run.results.push_back(Measure("perft " + shortName + ", depth " + std::to_string(d), "nodes/s", (double)want, [&] {
            GameState s = pos;
            const uint64_t n = Perft(s, d);
            if (n != want) wrong = true;
            return n; }, cs, repeats));
        if (wrong) std::cout << "  WARNING: perft count wrong for " << pc.name << ": move generation is broken (run ChessFishTests)\n";
    }
    // single functions on the fixed positions
    const auto positions = TimingPositions(timing_settings::POSITIONS);
    const double P = (double)positions.size();
    std::vector<std::vector<std::pair<int,int>>> legal(positions.size());
    uint64_t pieceCalls = 0;
    for (size_t i = 0; i < positions.size(); ++i) {
        GenerateAllMoves(positions[i], legal[i]);
        const Bitboards &bb = positions[i].bitboards;
        pieceCalls += __builtin_popcountll(positions[i].whiteToMove
            ? (bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing)
            : (bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing));
    }
    std::vector<std::pair<int,int>> moves;
    run.results.push_back(Measure("GenerateAllMoves", "calls/s", P, [&] {
        uint64_t c = 0; for (const auto &p : positions) { GenerateAllMoves(p, moves); c += moves.size(); } return c; }, cs, repeats));
    run.results.push_back(Measure("CountLegalMoves", "calls/s", P, [&] {
        uint64_t c = 0; for (const auto &p : positions) c += CountLegalMoves(p); return c; }, cs, repeats));
    run.results.push_back(Measure("GenerateMovesForSquare", "calls/s", (double)pieceCalls, [&] {
        uint64_t c = 0;
        for (const auto &p : positions) {
            const Bitboards &bb = p.bitboards;
            uint64_t own = p.whiteToMove ? (bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing)
                                         : (bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing);
            while (own) { int sq = __builtin_ctzll(own); own &= own - 1; c += GenerateMovesForSquare(p, (uint8_t)sq); }
        }
        return c; }, cs, repeats));
    run.results.push_back(Measure("MovePiece (copy + move)", "calls/s", P, [&] {
        uint64_t c = 0;
        for (size_t i = 0; i < positions.size(); ++i) {
            if (legal[i].empty()) continue;
            const auto &m = legal[i][i % legal[i].size()];
            GameState s = positions[i]; MovePiece(s, m.first, m.second); c += s.zobristHash;
        }
        return c; }, cs, repeats));
    run.results.push_back(Measure("IsSquareAttacked", "calls/s", P * 64, [&] {
        uint64_t c = 0;
        for (const auto &p : positions) for (int sq = 0; sq < 64; ++sq) c += IsSquareAttacked(p, (uint8_t)sq, !p.whiteToMove);
        return c; }, cs, repeats));
    run.results.push_back(Measure("IsInCheck", "calls/s", P, [&] {
        uint64_t c = 0; for (const auto &p : positions) c += IsInCheck(p, p.whiteToMove); return c; }, cs, repeats));
    run.results.push_back(Measure("HasAnyLegalMove", "calls/s", P, [&] {
        uint64_t c = 0; for (const auto &p : positions) c += HasAnyLegalMove(p); return c; }, cs, repeats));
}

inline void PartEval(Run &run, int repeats) {
    const auto positions = TimingPositions(timing_settings::POSITIONS);
    run.results.push_back(Measure("EvaluateMaterial", "evals/s", (double)positions.size(), [&] {
        uint64_t c = 0; for (const auto &p : positions) c += (uint64_t)(int64_t)EvaluateMaterial(p); return c; }, run.checksum, repeats));
}

// GenerateMovesForSquare for one piece type at a time: every piece of that type of the side to
// move, on the same positions as movegen. Unit: positions/s (all pawns of one position = one unit),
// so 1 / speed is the time move generation spends on that piece type per position, and the rows
// together show where the time goes. The number of pieces per type is saved too (ns per piece).
inline void PartPieces(Run &run, int repeats) {
    const auto positions = TimingPositions(timing_settings::POSITIONS);
    const double P = (double)positions.size();
    struct Type { const char *name; uint64_t Bitboards::*white, Bitboards::*black; };
    const Type types[6] = {
        { "pawn",   &Bitboards::whitePawns,   &Bitboards::blackPawns },
        { "knight", &Bitboards::whiteKnights, &Bitboards::blackKnights },
        { "bishop", &Bitboards::whiteBishops, &Bitboards::blackBishops },
        { "rook",   &Bitboards::whiteRooks,   &Bitboards::blackRooks },
        { "queen",  &Bitboards::whiteQueens,  &Bitboards::blackQueens },
        { "king",   &Bitboards::whiteKing,    &Bitboards::blackKing },
    };
    run.positions = P; run.pieces.clear();
    for (const Type &t : types) {
        // every (position, square) of this piece type, made once: the batch only calls the function
        std::vector<std::pair<uint32_t, uint8_t>> items;
        for (size_t i = 0; i < positions.size(); ++i) {
            const GameState &p = positions[i];
            for (uint64_t b = p.whiteToMove ? p.bitboards.*t.white : p.bitboards.*t.black; b; b &= b - 1)
                items.push_back({ (uint32_t)i, (uint8_t)__builtin_ctzll(b) });
        }
        run.pieces += (run.pieces.empty() ? "" : ";") + std::string(t.name) + ":" + std::to_string(items.size());
        run.results.push_back(Measure(std::string(t.name) + " moves", "positions/s", P, [&] {
            uint64_t c = 0;
            for (const auto &[i, sq] : items) c += GenerateMovesForSquare(positions[i], sq) * 0x9E3779B97F4A7C15ULL + sq;
            return c; }, run.checksum, repeats));
    }
}

// pieces part: where the time goes. Time per position for each piece type (1 / speed), its share
// of the six together, and the time per single piece.
inline void PrintPieceShares(const Run &run) {
    std::map<std::string, double> count;
    std::stringstream ss(run.pieces); std::string kv;
    while (std::getline(ss, kv, ';')) { const size_t c = kv.find(':'); if (c != std::string::npos) count[kv.substr(0, c)] = std::stod(kv.substr(c + 1)); }
    double total = 0;
    for (const auto &r : run.results) if (r.median > 0) total += 1e9 / r.median;
    std::cout << "\n  where the time goes (per position, all pieces of a type together):\n";
    for (const auto &r : run.results) {
        if (r.median <= 0) continue;
        const double ns = 1e9 / r.median, n = count[r.name.substr(0, r.name.find(' '))] / std::max(run.positions, 1.0);
        char b[160];
        std::snprintf(b, sizeof b, "    %-14s %7.1f ns per position  %5.1f%%  %s  (%.2f per position, %.1f ns each)\n",
                      r.name.c_str(), ns, ns / total * 100, std::string((size_t)(ns / total * 40 + 0.5), '#').c_str(), n, n > 0 ? ns / n : 0.0);
        std::cout << b;
    }
}

// ---------------------------------------------------------------- situations and squares
// Every own piece of every position, sorted into groups; each group is timed as one measurement
// (GenerateMovesForSquare on all its calls). Unit: calls/s, so 1e9 / speed = ns per call.
struct MoveCall { uint32_t pos; uint8_t sq; };
inline const char *PIECE_NAMES[6] = { "pawn", "knight", "bishop", "rook", "queen", "king" };

// calls the function on every (position, square) of a group; returns a checksum part
inline uint64_t CallGroup(const std::vector<GameState> &P, const std::vector<MoveCall> &calls) {
    uint64_t c = 0;
    for (const MoveCall &m : calls) c += GenerateMovesForSquare(P[m.pos], m.sq) * 0x9E3779B97F4A7C15ULL + m.sq;
    return c;
}

// The situation of a piece decides which route GenerateMovesForSquare takes:
//   shortcut                     not the king, not on a line through its own king, not in check,
//                                (pawns: no en passant): every move is legal, no checking
//   on a line through own king   could be pinned: every move is checked separately
//   side in check                every move is checked separately
//   en passant possible          pawns: checked separately
//   on 7th rank (promotion)      pawns that can promote (shortcut otherwise)
//   king: in check / castling rights / no castling rights   (king moves are always checked)
// key = "<piece> · <situation>", or for squares "<piece> <square>" seen from the side to move
// (rank 1 = its own back rank, so black's pieces are mirrored).
template <class Key>
inline std::map<std::string, std::vector<MoveCall>> GroupCalls(const std::vector<GameState> &P, Key key) {
    std::map<std::string, std::vector<MoveCall>> groups;
    for (size_t i = 0; i < P.size(); ++i) {
        const GameState &p = P[i]; const Bitboards &b = p.bitboards; const bool w = p.whiteToMove;
        const uint64_t own[6] = { w ? b.whitePawns : b.blackPawns, w ? b.whiteKnights : b.blackKnights, w ? b.whiteBishops : b.blackBishops,
                                  w ? b.whiteRooks : b.blackRooks, w ? b.whiteQueens : b.blackQueens, w ? b.whiteKing : b.blackKing };
        if (!own[5]) continue;
        const int ksq = __builtin_ctzll(own[5]);
        const uint64_t kingLines = rook_moves_magic((uint8_t)ksq, 0) | bishop_moves_magic((uint8_t)ksq, 0);
        const bool check = IsSquareAttacked(p, (uint8_t)ksq, !w);
        const bool castle = w ? (p.castlingRights & 3) : (p.castlingRights & 12);
        for (int t = 0; t < 6; ++t)
            for (uint64_t m = own[t]; m; m &= m - 1) {
                const int sq = __builtin_ctzll(m), rel = w ? sq : (sq ^ 56);
                groups[key(t, sq, rel, p, check, castle, kingLines)].push_back({ (uint32_t)i, (uint8_t)sq });
            }
    }
    return groups;
}

inline void PartSituations(Run &run, int repeats) {
    const auto P = TimingPositions(timing_settings::POSITIONS);
    auto groups = GroupCalls(P, [](int t, int sq, int rel, const GameState &p, bool check, bool castle, uint64_t kingLines) {
        std::string s;
        if (t == 5) s = check ? "in check" : castle ? "castling rights" : "no castling rights";
        else if (check) s = "side in check";
        else if (kingLines & (1ULL << sq)) s = "on a line through own king";
        else if (t == 0 && p.enPassantSquare) s = "en passant possible";
        else if (t == 0 && (rel >> 3) == 6) s = "on 7th rank (promotion)";
        else s = "shortcut";
        return std::string(PIECE_NAMES[t]) + " · " + s;
    });
    for (int t = 0; t < 6; ++t)                       // piece by piece, in the usual order
        for (const auto &[name, calls] : groups) {
            if (name.rfind(std::string(PIECE_NAMES[t]) + " ", 0) != 0 || calls.size() < 30) continue;
            run.results.push_back(Measure(name, "calls/s", (double)calls.size(), [&] { return CallGroup(P, calls); },
                                          run.checksum, timing_settings::SITUATIONS_REPEATS, timing_settings::SITUATIONS_SECONDS));
        }
}

inline void PartSquares(Run &run, int) {
    const auto P = TimingPositions(timing_settings::SQUARES_POSITIONS);
    auto groups = GroupCalls(P, [](int t, int, int rel, const GameState &, bool, bool, uint64_t) {
        return std::string(PIECE_NAMES[t]) + " " + char('a' + (rel & 7)) + char('1' + (rel >> 3));
    });
    size_t done = 0;
    for (int t = 0; t < 6; ++t)
        for (int rel = 0; rel < 64; ++rel) {
            const std::string name = std::string(PIECE_NAMES[t]) + " " + char('a' + (rel & 7)) + char('1' + (rel >> 3));
            auto it = groups.find(name);
            if (it == groups.end() || it->second.size() < 30) continue;   // too rare to time
            const auto &calls = it->second;
            run.results.push_back(Measure(name, "calls/s", (double)calls.size(), [&] { return CallGroup(P, calls); },
                                          run.checksum, timing_settings::SQUARES_REPEATS, timing_settings::SQUARES_SECONDS));
            if (++done % 64 == 0) std::cout << "  " << done << " squares measured...\n" << std::flush;
        }
}

inline void PartSearch(Run &run, int repeats) {
    // the 7 test positions and 8 positions from random games; table on, cleared before each search
    std::vector<GameState> positions;
    for (const auto &f : TestStartFens()) positions.push_back(FromFen(f));
    const auto extra = TimingPositions(400);
    for (size_t i = 0; i < extra.size() && positions.size() < 15; i += 50) positions.push_back(extra[i]);
    const bool ttWas = TTEnabled();
    UseTranspositionTable(true);
    const int depth = timing_settings::SEARCH_DEPTH;
    // one batch = every position searched once, from a clean start (empty table, no killers);
    // the searches are the same every time, so a batch always searches the same number of nodes
    uint64_t nodes = 0, moveSum = 0;
    auto batch = [&] {
        uint64_t n = 0, ms = 0;
        for (const auto &p : positions) {
            ClearTranspositionTable(); ResetSearchHeuristics();
            const uint32_t before = g_searchNodes;
            auto mv = MinimaxChooseMoveIterative(p, depth, 1000 * 60 * 60);
            n += (uint32_t)(g_searchNodes - before);
            ms = ms * 131 + (uint64_t)(mv.first * 256 + mv.second);
        }
        nodes = n; moveSum = ms;
        return n;
    };
    batch();                                   // count the nodes (and warm up the search)
    const uint64_t perBatch = nodes;
    uint64_t ignore = 0;
    Result r = Measure("search depth " + std::to_string(depth) + " (" + std::to_string(positions.size()) + " positions)", "nodes/s",
                       (double)perBatch, batch, ignore, repeats);
    UseTranspositionTable(ttWas);
    run.results.push_back(r);
    Result n; n.name = "search node count"; n.unit = "nodes"; n.median = (double)nodes;   // not a speed: must stay the same
    run.results.push_back(n);
    run.checksum += perBatch * 1000003ULL + moveSum;
}

// ---------------------------------------------------------------- saving, loading, comparing
inline std::string Shell(const std::string &cmd) {
    std::string out; char buf[256];
    if (FILE *f = popen(cmd.c_str(), "r")) { while (fgets(buf, sizeof buf, f)) out += buf; pclose(f); }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

inline void FillInfo(Run &run) {
    char host[256] = {}; gethostname(host, sizeof host - 1);
    run.host = host;
#if defined(__OPTIMIZE__) && defined(NDEBUG)
    run.build = "Release";
#elif defined(__OPTIMIZE__)
    run.build = "optimised";
#else
    run.build = "Debug";
#endif
#ifdef TIMING_PROJECT_DIR
    const std::string git = "git -C \"" + std::string(TIMING_PROJECT_DIR) + "\" ";
#else
    const std::string git = "git ";
#endif
    run.commit = Shell(git + "rev-parse --short HEAD 2>/dev/null");
    if (!run.commit.empty() && !Shell(git + "status --porcelain --untracked-files=no 2>/dev/null").empty()) run.commit += "+changes";
    if (run.commit.empty()) run.commit = "?";
}

inline void Save(const Run &run, const std::string &path) {
    std::ofstream f(path);
    f << "# bench," << BENCH_VERSION << "\n# part," << run.part << "\n# label," << run.label << "\n# commit," << run.commit << "\n# host," << run.host
      << "\n# build," << run.build << "\n# checksum," << run.checksum << "\n";
    if (!run.pieces.empty()) f << "# pieces," << run.pieces << "\n# positions," << (uint64_t)run.positions << "\n";
    f << "name,unit,median,spread_pct,repeats\n";
    for (const auto &r : run.results) {
        f << '"' << r.name << "\"," << r.unit << ',' << std::setprecision(10) << r.median << ',' << r.spreadPct << ',';
        for (size_t i = 0; i < r.repeats.size(); ++i) f << (i ? ";" : "") << r.repeats[i];
        f << "\n";
    }
}

inline bool Load(const std::string &path, Run &run) {
    std::ifstream f(path); if (!f) return false;
    run.file = std::filesystem::path(path).filename().string();
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("# ", 0) == 0) {
            const size_t c = line.find(',');
            const std::string k = line.substr(2, c - 2), v = c == std::string::npos ? "" : line.substr(c + 1);
            if (k == "part") run.part = v; else if (k == "label") run.label = v; else if (k == "commit") run.commit = v;
            else if (k == "host") run.host = v; else if (k == "build") run.build = v; else if (k == "bench") run.bench = v;
            else if (k == "checksum") run.checksum = std::stoull(v.empty() ? "0" : v);
            else if (k == "pieces") run.pieces = v; else if (k == "positions") run.positions = std::stod(v.empty() ? "0" : v);
            continue;
        }
        if (line.empty() || line[0] != '"') continue;
        const size_t q = line.find('"', 1);
        Result r; r.name = line.substr(1, q - 1);
        std::istringstream rest(line.substr(q + 2)); std::string unit, med, spread;
        std::getline(rest, unit, ','); std::getline(rest, med, ','); std::getline(rest, spread, ',');
        r.unit = unit; r.median = std::stod(med); r.spreadPct = spread.empty() ? 0 : std::stod(spread);
        // files with the repeats saved: recompute the spread the current way (older files used max - min)
        std::string reps; std::getline(rest, reps);
        std::stringstream rs(reps); std::string one;
        while (std::getline(rs, one, ';')) if (!one.empty()) r.repeats.push_back(std::stod(one));
        if (r.repeats.size() >= 2) r.spreadPct = SpreadPct(r.repeats);
        run.results.push_back(r);
    }
    return true;
}

// all saved runs of a part, oldest first
inline std::vector<std::string> RunFiles(const std::string &dir, const std::string &part) {
    std::vector<std::string> files;
    std::error_code ec;
    for (const auto &e : std::filesystem::directory_iterator(dir, ec)) {
        const std::string n = e.path().filename().string();
        if (n.size() > part.size() + 5 && n.compare(n.size() - part.size() - 5, std::string::npos, "_" + part + ".csv") == 0)
            files.push_back(e.path().string());
    }
    std::sort(files.begin(), files.end());   // names start with the date and time
    return files;
}

inline std::string BaselinePath(const std::string &dir, const std::string &part) { return dir + "/baseline_" + part + ".txt"; }

inline std::string ChangeText(const Result &now, const Result *old) {
    if (!old || old->median <= 0) return "";
    if (now.unit == "nodes") return now.median == old->median ? "same" : "DIFFERENT";
    const double ch = (now.median / old->median - 1) * 100;
    const double noise = std::max({ timing_settings::NOISE_PERCENT, now.spreadPct, old->spreadPct });
    char b[32];
    if (std::abs(ch) < noise) std::snprintf(b, sizeof b, "~ (%+.1f%%)", ch);
    else std::snprintf(b, sizeof b, "%+.1f%%", ch);
    return b;
}

inline void Report(const Run &now, const Run *base, const Run *prev) {
    std::cout << "\n" << std::left << std::setw(46) << "" << std::right << std::setw(14) << "speed"
              << std::setw(16) << "vs baseline" << std::setw(16) << "vs previous" << "\n";
    for (const auto &r : now.results) {
        std::string v = r.unit == "nodes" ? std::to_string((uint64_t)r.median) : Human(r.median) + " " + r.unit;
        std::cout << "  " << std::left << std::setw(44) << r.name << std::right << std::setw(14) << v
                  << std::setw(16) << ChangeText(r, base ? base->find(r.name) : nullptr)
                  << std::setw(16) << ChangeText(r, prev ? prev->find(r.name) : nullptr) << "\n";
    }
    auto describe = [](const char *what, const Run *r) {
        if (!r) return;
        std::cout << "  " << what << ": " << r->file << (r->label.empty() ? "" : " (\"" + r->label + "\")") << ", commit " << r->commit << "\n";
    };
    std::cout << "\n"; describe("baseline", base); describe("previous", prev);
    for (const Run *r : { base, prev }) {
        if (!r) continue;
        if (r->build != now.build) std::cout << "  NOTE: " << r->file << " is a " << r->build << " build, this run is " << now.build << ": not a fair comparison\n";
        else if (r->host != now.host) std::cout << "  NOTE: " << r->file << " was measured on " << r->host << ", this run on " << now.host << ": not a fair comparison\n";
    }
    if (base && base->bench == now.bench && base->checksum != now.checksum)
        std::cout << "  NOTE: the checksum differs from the baseline: the functions now return different results (or the positions changed). "
                     "If you only meant to make things faster, run ChessFishTests.\n";
    if (now.build != "Release") std::cout << "  NOTE: this is not a Release build; use Release for timing.\n";
}

} // namespace timing

// Runs the timing benchmark. Arguments (all optional) override timing/settings.hpp:
//   [all|movegen|pieces|situations|squares|eval|search] [--label NAME] [--baseline] [--baseline-from RUN] [--repeats N]
inline int run_Timing_Tests(int argc = 0, char **argv = nullptr) {
    using namespace timing;
    std::string part = timing_settings::PART, label = timing_settings::LABEL, baselineFrom = timing_settings::BASELINE_FROM_RUN;
    bool setBaseline = timing_settings::SET_BASELINE;
    int repeats = timing_settings::REPEATS, runs = timing_settings::RUNS;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](const char *what) -> std::string {
            if (i + 1 >= argc) { std::cerr << a << " needs " << what << "\n"; std::exit(1); }
            return argv[++i];
        };
        if (a == "all" || a == "movegen" || a == "pieces" || a == "situations" || a == "squares" || a == "eval" || a == "search") part = a;
        else if (a == "--label") label = next("a name");
        else if (a == "--baseline") setBaseline = true;
        else if (a == "--baseline-from") baselineFrom = next("a run (its date and time)");
        else if (a == "--repeats") repeats = std::max(1, std::atoi(next("a number").c_str()));
        else if (a == "--runs") runs = std::max(1, std::atoi(next("a number").c_str()));
        else { std::cerr << "unknown argument: " << a << "\nusage: ChessFishTiming [all|movegen|pieces|situations|squares|eval|search] [--label NAME] [--baseline] [--baseline-from RUN] [--repeats N] [--runs N]\n"; return 1; }
    }
    const std::string dir = RunDir(label);
    std::error_code ec; std::filesystem::create_directories(dir, ec);

    const std::vector<std::string> parts = part == "all" ? std::vector<std::string>{ "movegen", "pieces", "situations", "squares", "eval", "search" } : std::vector<std::string>{ part };

    // only point the baseline at an earlier run of this folder: the first run whose file name
    // starts with `baselineFrom` (e.g. "2026-12-23_1954" or the full "2026-12-23_195458")
    if (!baselineFrom.empty()) {
        for (const auto &p : parts) {
            std::string found;
            for (const auto &f : RunFiles(dir, p)) {
                const std::string n = std::filesystem::path(f).filename().string();
                if (found.empty() && n.rfind(baselineFrom, 0) == 0) found = n;
            }
            if (found.empty()) { std::cout << p << ": no run starting with \"" << baselineFrom << "\" in " << dir << "\n"; continue; }
            std::ofstream(BaselinePath(dir, p)) << found << "\n";
            std::cout << p << ": baseline is now " << found << "\n";
        }
        return 0;
    }

    if (timing_settings::WARMUP_SECONDS > 0) {
        std::cout << "warming up for " << timing_settings::WARMUP_SECONDS << " s...\n";
        WarmUp(timing_settings::WARMUP_SECONDS);
    }
    // RUNS: the whole measurement several times in a row, each run saved as its own files
    std::map<std::string, std::vector<Run>> done;   // part -> the runs made now (for the summary)
    for (int runNo = 1; runNo <= runs; ++runNo) {
    if (runs > 1) std::cout << "\n##### run " << runNo << " of " << runs << " #####\n";
    char stamp[32]; std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d_%H%M%S", std::localtime(&now));
    // two runs started within one second (a quick part) would get the same file name: wait a moment
    while (std::filesystem::exists(dir + "/" + std::string(stamp) + "_" + parts.front() + ".csv")) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        now = std::time(nullptr); std::strftime(stamp, sizeof stamp, "%Y-%m-%d_%H%M%S", std::localtime(&now));
    }
        for (const auto &p : parts) {
            Run run; run.part = p; run.label = label; run.bench = std::to_string(BENCH_VERSION); FillInfo(run);
            std::cout << "\n=== " << p << " ===  (" << run.build << ", commit " << run.commit << (label.empty() ? "" : ", label \"" + label + "\"") << ")\n";
            auto t0 = std::chrono::steady_clock::now();
            if (p == "movegen") PartMovegen(run, repeats);
            else if (p == "pieces") PartPieces(run, repeats);
            else if (p == "situations") PartSituations(run, repeats);
            else if (p == "squares") PartSquares(run, repeats);
            else if (p == "eval") PartEval(run, repeats);
            else PartSearch(run, repeats);

            // what to compare with: the baseline and the previous run (before this one is saved)
            const auto files = RunFiles(dir, p);
            Run prevRun, baseRun; bool havePrev = false, haveBase = false;
            if (!files.empty()) havePrev = Load(files.back(), prevRun);
            std::string baseName; { std::ifstream b(BaselinePath(dir, p)); std::getline(b, baseName); }
            if (!baseName.empty()) haveBase = Load(dir + "/" + baseName, baseRun);

            run.file = std::string(stamp) + "_" + p + ".csv";
            Save(run, dir + "/" + run.file);
            Report(run, haveBase ? &baseRun : nullptr, havePrev ? &prevRun : nullptr);
            if (p == "pieces") PrintPieceShares(run);
            if ((setBaseline && runNo == 1) || !haveBase) {   // SET_BASELINE: only the first of the runs
                std::ofstream(BaselinePath(dir, p)) << run.file << "\n";
                std::cout << "  this run is now the baseline for " << p << (label.empty() ? "" : " in \"" + label + "\"") << (haveBase ? "" : " (there was none yet)") << "\n";
            }
            const std::string shown = label.empty() ? "timing/results/" : "timing/results/" + std::filesystem::path(dir).filename().string() + "/";
            std::cout << "  saved: " << shown << run.file << "  (checksum " << std::hex << run.checksum << std::dec << ", "
                      << std::fixed << std::setprecision(1) << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()
                      << std::defaultfloat << " s)\n";
            done[p].push_back(run);
        }
    }

    // several runs: how far they lie apart (the noise right now), per part
    if (runs > 1) {
        std::cout << "\n##### " << runs << " runs: how far they lie apart (max - min of the runs, % of their median) #####\n";
        for (const auto &p : parts) {
            const auto &rs = done[p];
            std::vector<double> ranges; std::string worst; double worstV = -1;
            for (const auto &r0 : rs.front().results) {
                if (r0.unit == "nodes") continue;
                std::vector<double> v;
                for (const auto &r : rs) if (const Result *x = r.find(r0.name)) v.push_back(x->median);
                std::sort(v.begin(), v.end());
                const double med = v[v.size() / 2], range = med > 0 ? (v.back() - v.front()) / med * 100 : 0;
                ranges.push_back(range);
                if (range > worstV) { worstV = range; worst = r0.name; }
            }
            if (ranges.empty()) continue;
            std::sort(ranges.begin(), ranges.end());
            char b[200];
            std::snprintf(b, sizeof b, "  %-11s typical %.1f%%, most %.1f%% (%s)\n", p.c_str(), ranges[ranges.size() / 2], worstV, worst.c_str());
            std::cout << b;
        }
    }
    return 0;
}
