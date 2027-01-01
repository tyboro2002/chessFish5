#pragma once
// NNUE phase 5: the network as the engine's evaluation.
// One global network, loaded once (at startup from the default file, or later with the UCI option EvalFile).
// The search asks Evaluate(st) (engines/Minimax.h): the network if one is loaded, otherwise PeSTO (EvaluateMaterial).
//
// The one thing to get right: the network answers for the SIDE TO MOVE (in network units, x EVAL_SCALE = centipawns),
// but the search works with scores from WHITE's view, like EvaluateMaterial. A sign mistake here makes the engine
// play the worst moves it can find; the symmetry test catches it.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include "Network.h"
#ifdef __AVX2__
#include <immintrin.h>   // AVX2 intrinsics (_mm256_...): the fast versions of the loops in this file
#endif

// The net used when nothing else is set: CMake sets this to <project>/nnue/release/<file> for the engine targets.
#ifndef NNUE_DEFAULT_NET
#define NNUE_DEFAULT_NET ""
#endif

// The embedded net: when NNUE_EMBED_FILE is set (CMake / deploy/build_release.sh: the full path of the release net),
// the assembler copies that file's bytes into the program (.incbin), between the symbols g_cfEmbeddedNetData and
// g_cfEmbeddedNetEnd. The program then has its net inside it and needs no file at runtime. This works with GCC and
// MinGW (x86-64). It may be compiled in only ONE .cpp file per program (here: main.cpp via uci/UCIEngine.h),
// otherwise the two symbols would be defined twice.
#ifdef NNUE_EMBED_FILE
#if defined(_WIN32)   // Windows (PE): read-only data is ".rdata"; this assembler has no section stack, so go back to .text
#define CF_NET_SECTION_START ".section .rdata,\"dr\"\n"
#define CF_NET_SECTION_END ".text\n"
#else                 // Linux (ELF): read-only data is ".rodata"; push/pop returns to whatever section came before
#define CF_NET_SECTION_START ".pushsection .rodata\n"
#define CF_NET_SECTION_END ".popsection\n"
#endif
asm(CF_NET_SECTION_START
    ".balign 16\n"
    ".global g_cfEmbeddedNetData\n"
    "g_cfEmbeddedNetData:\n"
    ".incbin \"" NNUE_EMBED_FILE "\"\n"
    ".global g_cfEmbeddedNetEnd\n"
    "g_cfEmbeddedNetEnd:\n"
    ".byte 0\n"
    CF_NET_SECTION_END);
extern "C" const unsigned char g_cfEmbeddedNetData[];
extern "C" const unsigned char g_cfEmbeddedNetEnd[];
#endif

namespace nnue {

    inline std::unique_ptr<Network> g_net;   // empty = no network loaded: the engine uses PeSTO
    inline std::string g_netFile;            // the file it came from, or "<embedded>" (for "info string" messages)

    // ---- Phase 7a: the int16 version of the network, made from the float one when a net is loaded ----
    // The engine computes with whole numbers: half the memory of floats, and the CPU adds 16 of them at once (AVX2).
    // Scales: the first layer (W1, b1) x QA, so clamp(0, 1) becomes clamp(0, QA); the output weights W2 x QB.
    // The output then comes out QA * QB times too big: NnueEvaluate divides it back (phase 7e).
    // QB must be large: x64 made the output about 20 cp off on average, x1024 about 2.5 cp.
    constexpr int QA = 255;
    constexpr int QB = 1024;

    struct QNet {
        alignas(64) int16_t W1[NUM_FEATURES][H];   // alignas(64): every row starts on a cache line (fast to load)
        alignas(64) int16_t b1[H];
        alignas(64) int16_t W2[2 * H];
        int32_t b2;                                // x QA x QB: too big for int16
    };
    inline std::unique_ptr<QNet> g_qnet;           // made together with g_net (see the TODOs in the Load functions)

    // A float -> the nearest int16 (round, and clamp to -32767..32767 so nothing wraps around).
    inline int16_t ToInt16(float x) {
        return (int16_t)std::clamp(std::lround(x), -32767L, 32767L);
    }

    // Fills `q` from the float network: W1 and b1 times QA, W2 times QB (each with ToInt16), b2 times QA * QB
    // (as int32_t: std::lround).
    inline void Quantize(const Network& net, QNet& q) {
        for (int f = 0; f < NUM_FEATURES; ++f)
            for (int j = 0; j < H; ++j)
                q.W1[f][j] = ToInt16(net.W1[f][j] * QA);
        for (int j = 0; j < H; ++j) q.b1[j] = ToInt16(net.b1[j] * QA);
        for (int j = 0; j < 2 * H; ++j) q.W2[j] = ToInt16(net.W2[j] * QB);
        q.b2 = (int32_t)std::lround(net.b2 * QA * QB);
    }

    // The int16 network's evaluation computed from scratch (no cache), in centipawns from WHITE's view.
    // A reference for the tests: phases 7c-7e must give exactly this, only faster.
    //   for both views: acc = b1 + the W1 rows of the active features (as int32 sums, then they fit in int16)
    //   out = b2 + sum clamp(accUs[j], 0, QA) * W2[j] + sum clamp(accThem[j], 0, QA) * W2[H + j]   (int32)
    //   centipawns for the side to move = out * EVAL_SCALE / (QA * QB)  (compute in int64: out * 400 can be big)
    //   clamp to +-20000, then White's view as in NnueEvaluate
    inline int QuantizedEvaluate(const QNet& q, const GameState& st) {
        const int us = st.whiteToMove ? WHITE : BLACK;
        const int them = 1 - us;
        int32_t out = q.b2;
        for (int half = 0; half < 2; ++half) {                 // half 0: "us" (W2[0..H-1]), half 1: "them" (W2[H..2H-1])
            int features[MAX_ACTIVE];
            const int n = ActiveFeatures(st, half == 0 ? us : them, features);
            int32_t acc[H];
            for (int j = 0; j < H; ++j) acc[j] = q.b1[j];
            for (int k = 0; k < n; ++k)
                for (int j = 0; j < H; ++j) acc[j] += q.W1[features[k]][j];
            for (int j = 0; j < H; ++j)
                out += std::clamp<int32_t>(acc[j], 0, QA) * q.W2[half * H + j];
        }
        const int64_t sideToMove = (int64_t)out * (int64_t)EVAL_SCALE / (QA * QB);   // centipawns, side to move
        const int cp = (int)std::clamp<int64_t>(sideToMove, -20000, 20000);
        return st.whiteToMove ? cp : -cp;                                          // -> White's view
    }

    static_assert(H % 16 == 0, "the AVX2 code handles 16 values at a time");

    // Adds one W1 row (H int16 values) to an accumulator.
    inline void AddRowScalar(int16_t* acc, const int16_t* row) { 
        for (int j = 0; j < H; ++j) {
            acc[j] += row[j];
        }
    }

#ifdef __AVX2__
    inline void AddRowAvx2(int16_t* acc, const int16_t* row) {
        for (int j = 0; j < H; j += 16) {
            __m256i a = _mm256_loadu_si256((const __m256i*)(acc + j));   // 16 accumulator values (acc is not aligned: loadu)
            __m256i r = _mm256_load_si256((const __m256i*)(row + j));    // 16 weights of the W1 row (aligned: load)
            _mm256_storeu_si256((__m256i*)(acc + j), _mm256_add_epi16(a, r));   // 16 additions, written back to acc
        }
    }
#endif

    inline void AddRow(int16_t* acc, const int16_t* row) {
        #ifdef __AVX2__
                AddRowAvx2(acc, row);
        #else
                AddRowScalar(acc, row);
        #endif
    }

    // Rebuilds the cached accumulator of `st` for both views (WHITE, BLACK) from scratch,
    // and remembers for which pieces it was built (nnueBoards).
    inline void Refresh(const GameState& st) {
        const QNet& q = *g_qnet;

        // 1. Both views start from b1.
        //    std::copy(first, last, destination): copies the elements from `first` up to (not including) `last`
        //    into `destination`. q.b1 = the first of the H b1 values, q.b1 + H = just past the last one,
        //    so this copies all H b1 values into the accumulator of that view.
        std::copy(q.b1, q.b1 + H, st.nnueAcc[WHITE]);   // White's view = b1
        std::copy(q.b1, q.b1 + H, st.nnueAcc[BLACK]);   // Black's view = b1

        // 2. Every piece on the board adds its W1 row to BOTH views (each view has its own feature number).
        for (int p = 0; p < 12; ++p) {                      // the 12 piece bitboards (ZobristPiece order)
            uint64_t bb = st.bitboards.*ZOBRIST_BITBOARD[p];   // all squares with piece p
            while (bb) {
                const int sq = std::countr_zero(bb);           // lowest square with that piece
                bb &= bb - 1;                                   // remove it from bb
                AddRow(st.nnueAcc[WHITE], q.W1[FeatureIndex(WHITE, p / 6, p % 6, sq)]);
                AddRow(st.nnueAcc[BLACK], q.W1[FeatureIndex(BLACK, p / 6, p % 6, sq)]);
            }
        }

        // 3. Remember for which pieces this accumulator is, and that it is valid.
        st.nnueBoards = st.bitboards;
        st.nnueValid = true;
    }

    // Subtracts one W1 row from an accumulator (the opposite of AddRow).
    inline void SubRowScalar(int16_t* acc, const int16_t* row) {
        for (int j = 0; j < H; ++j) {
            acc[j] -= row[j];
        }
    }

#ifdef __AVX2__
    inline void SubRowAvx2(int16_t* acc, const int16_t* row) {
        for (int j = 0; j < H; j += 16) {
            __m256i a = _mm256_loadu_si256((const __m256i*)(acc + j));   // 16 accumulator values (acc is not aligned: loadu)
            __m256i r = _mm256_load_si256((const __m256i*)(row + j));    // 16 weights of the W1 row (aligned: load)
            _mm256_storeu_si256((__m256i*)(acc + j), _mm256_sub_epi16(a, r));   // 16 subtractions, written back to acc
        }
    }
#endif

    inline void SubRow(int16_t* acc, const int16_t* row) {
#ifdef __AVX2__
        SubRowAvx2(acc, row);
#else
        SubRowScalar(acc, row);
#endif
    }

    // Brings the cached accumulator of `st` up to date with its pieces, as cheaply as possible.
    // `st` is usually a copy of its parent, so it inherits the parent's accumulator together with the pieces that
    // accumulator was made for (nnueBoards). Comparing nnueBoards with the real bitboards shows what changed:
    //   was = nnueBoards.*ZOBRIST_BITBOARD[p], now = bitboards.*ZOBRIST_BITBOARD[p]
    //   was & ~now = squares piece p LEFT    -> subtract its rows (both views)
    //   now & ~was = squares piece p ARRIVED -> add its rows (both views)
    // A normal move changes 2 squares, a capture 3, castling and en passant 4.
    inline void Update(const GameState& st) {
        // 1. A new position, never evaluated: nothing to start from.
        if (!st.nnueValid) { Refresh(st); return; }

        // 2. How many squares changed? XOR is 1 exactly where `was` and `now` differ (left or arrived).
        int changes = 0;
        for (int p = 0; p < 12; ++p)
            changes += std::popcount((st.nnueBoards.*ZOBRIST_BITBOARD[p]) ^ (st.bitboards.*ZOBRIST_BITBOARD[p]));
        if (changes == 0) return;                            // a null move, or evaluated twice: already right
        if (changes > 6) { Refresh(st); return; }            // several moves piled up: rebuilding is cheaper

        // 3. Only the pieces that changed: subtract where they left, add where they arrived, in both views.
        const QNet& q = *g_qnet;
        for (int p = 0; p < 12; ++p) {
            const uint64_t was = st.nnueBoards.*ZOBRIST_BITBOARD[p];
            const uint64_t now = st.bitboards.*ZOBRIST_BITBOARD[p];
            for (uint64_t left = was & ~now; left; left &= left - 1) {        // squares piece p left
                const int sq = std::countr_zero(left);
                SubRow(st.nnueAcc[WHITE], q.W1[FeatureIndex(WHITE, p / 6, p % 6, sq)]);
                SubRow(st.nnueAcc[BLACK], q.W1[FeatureIndex(BLACK, p / 6, p % 6, sq)]);
            }
            for (uint64_t arrived = now & ~was; arrived; arrived &= arrived - 1) {   // squares piece p arrived on
                const int sq = std::countr_zero(arrived);
                AddRow(st.nnueAcc[WHITE], q.W1[FeatureIndex(WHITE, p / 6, p % 6, sq)]);
                AddRow(st.nnueAcc[BLACK], q.W1[FeatureIndex(BLACK, p / 6, p % 6, sq)]);
            }
        }

        // 4. The accumulator now belongs to these pieces (nnueValid stays true).
        st.nnueBoards = st.bitboards;
    }

    // Is a net built into this program (NNUE_EMBED_FILE)?
    inline bool HasEmbeddedNet() {
#ifdef NNUE_EMBED_FILE
        return true;
#else
        return false;
#endif
    }

    // Loads the net that is built into the program. Like LoadEvalFile: g_net only changes on success.
    inline bool LoadEmbeddedNet() {
#ifdef NNUE_EMBED_FILE
        auto net = std::make_unique<Network>();
        const std::size_t size = (std::size_t)(g_cfEmbeddedNetEnd - g_cfEmbeddedNetData);
        if (!LoadFromMemory(*net, g_cfEmbeddedNetData, size)) return false;
        g_net = std::move(net);
        g_netFile = "<embedded>";
        g_qnet = std::make_unique<QNet>();           // the int16 version, for the fast evaluation (phase 7)
        Quantize(*g_net, *g_qnet);
        return true;
#else
        return false;
#endif
    }

    // Loads `path` into a NEW network and only then replaces g_net: a file that fails to load leaves the
    // current network (or none) as it was. Returns false if the file can't be loaded.
    inline bool LoadEvalFile(const std::string& path) {
        auto net = std::make_unique<Network>();      // 768*H floats: on the heap
        if (path.empty() || !Load(*net, path)) return false;   // g_net stays as it was
        g_net = std::move(net);                      // the old network (if any) is freed here
        g_netFile = path;
        g_qnet = std::make_unique<QNet>();           // the int16 version, for the fast evaluation (phase 7)
        Quantize(*g_net, *g_qnet);
        return true;
    }


    // The output layer without b2: the sum over both views of clamp(acc[j], 0, QA) * W2[j].
    // us = the side to move's view (weights W2[0 .. H-1]), them = the other view (W2[H .. 2H-1]).
    // The plain version: always compiled, so the tests can compare a faster (AVX2) version with it.
    inline int32_t OutputLayerScalar(const int16_t* us, const int16_t* them, const int16_t* W2) {
        int32_t out = 0;
        for (int j = 0; j < H; ++j) {
            out += std::clamp<int32_t>(us[j], 0, QA) * W2[j];          // "us" half: W2[0 .. H-1]
            out += std::clamp<int32_t>(them[j], 0, QA) * W2[H + j];    // "them" half: W2[H .. 2H-1]
        }
        return out;
    }

#ifdef __AVX2__
    // The same as OutputLayerScalar, 16 values at a time with AVX2. Must give EXACTLY the same result (the tests
    // compare the two). A __m256i holds 256 bits = 16 int16 values, or 8 int32 values.
    //
    // How the instruction names are built: _mm256_<what it does>_<how it sees the register>
    //   _mm256_ ...   works on a 256-bit register (__m256i); _mm_ ... on a 128-bit one (__m128i)
    //   ..._si256     "signed integer, 256 bits": the register as ONE block of bits. Used where the contents don't
    //                 matter: loading, storing, setting to zero, taking a half.
    //   ..._epi16     "extended packed integers, 16 bits": the register as 16 separate int16 values ("lanes"),
    //                 each handled on its own. ..._epi32: as 8 int32 lanes.
    //   So the same __m256i is 16 x int16 for _mm256_max_epi16 and 8 x int32 for _mm256_add_epi32: the instruction
    //   decides, not the variable.
    //
    // The instructions used here:
    //   _mm256_setzero_si256()           all 256 bits 0
    //   _mm256_set1_epi16(x)             x in all 16 int16 lanes
    //   _mm256_loadu_si256(p)            load 32 bytes (16 int16) starting at address p; "u" = unaligned: p may be
    //                                    any address
    //   _mm256_load_si256(p)             the same, but p must be a multiple of 32 ("aligned"). A little faster; an
    //                                    unaligned p crashes the program
    //   _mm256_max_epi16(a, b)           per lane the larger of a and b, 16 at once
    //   _mm256_min_epi16(a, b)           per lane the smaller: min(max(v, 0), QA) = clamp(v, 0, QA)
    //   _mm256_madd_epi16(a, b)          the 16 products a[i]*b[i] as int32, neighbours added: 8 int32 results
    //                                    (a0*b0 + a1*b1, a2*b2 + a3*b3, ...); int32, so nothing overflows
    //   _mm256_add_epi32(a, b)           8 int32 additions
    //   _mm256_castsi256_si128(a)        the lower 128 bits (4 int32) as a __m128i; costs nothing (only a new view)
    //   _mm256_extracti128_si256(a, 1)   the upper 128 bits (4 int32) as a __m128i
    //   _mm_add_epi32(a, b)              4 int32 additions
    //   _mm_shuffle_epi32(a, imm)        rearrange the 4 int32 lanes: 0x4E = swap the two halves (2, 3, 0, 1),
    //                                    0xB1 = swap neighbours (1, 0, 3, 2)
    //   _mm_cvtsi128_si32(a)             the lowest int32 lane as a normal int
    inline int32_t OutputLayerAvx2(const int16_t* us, const int16_t* them, const int16_t* W2) {
        // three constant registers:
        const __m256i zero = _mm256_setzero_si256();     // 16 x 0   (lower bound of the clamp)
        const __m256i qa = _mm256_set1_epi16(QA);        // 16 x QA  (upper bound of the clamp)
        __m256i sum = _mm256_setzero_si256();            // 8 int32 running sums, all 0

        for (int j = 0; j < H; j += 16) {
            // "us": 16 accumulator values, clamped to 0..QA, times their 16 weights W2[j ..]
            __m256i v = _mm256_loadu_si256((const __m256i*)(us + j));
            v = _mm256_min_epi16(_mm256_max_epi16(v, zero), qa);
            __m256i w = _mm256_load_si256((const __m256i*)(W2 + j));
            sum = _mm256_add_epi32(sum, _mm256_madd_epi16(v, w));

            // "them": the same with the other view and the weights W2[H + j ..]
            v = _mm256_loadu_si256((const __m256i*)(them + j));
            v = _mm256_min_epi16(_mm256_max_epi16(v, zero), qa);
            w = _mm256_load_si256((const __m256i*)(W2 + H + j));
            sum = _mm256_add_epi32(sum, _mm256_madd_epi16(v, w));
        }

        // add the 8 int32 values in `sum` into one number:
        //   Example with the 8 sums [a, b, c, d, e, f, g, h]:
        //     lower half + upper half        -> s = [a+e, b+f, c+g, d+h]             (call these [A, B, C, D])
        //     shuffle 0x4E swaps the halves   -> [C, D, A, B];  add -> [A+C, B+D, A+C, B+D]
        //     shuffle 0xB1 swaps neighbours   -> [B+D, A+C, B+D, A+C];  add -> [A+B+C+D, ...]
        //     _mm_cvtsi128_si32 takes lane 0  -> A+B+C+D = the total of all 8
        __m128i s = _mm_add_epi32(_mm256_castsi256_si128(sum),        // lower 4 int32
                                  _mm256_extracti128_si256(sum, 1));  // + upper 4 int32
        s = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0x4E));              // + the pair swapped: 2 sums left
        s = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0xB1));              // + neighbour swapped: 1 sum left
        return _mm_cvtsi128_si32(s);                                   // the lowest int32
    }
#endif

    // The output layer without b2: the AVX2 version when the compiler may use AVX2 (-mavx2, -march=native on a CPU
    // that has it), otherwise the plain one. Both give exactly the same result.
    inline int32_t OutputLayer(const int16_t* us, const int16_t* them, const int16_t* W2) {
#ifdef __AVX2__
        return OutputLayerAvx2(us, them, W2);
#else
        return OutputLayerScalar(us, them, W2);
#endif
    }

    // The network's evaluation of `st` in centipawns, from WHITE's view (like EvaluateMaterial).
    // Fast version (phase 7): the cached int16 accumulator, updated incrementally; only the output layer is computed.
    // Only call this when a net is loaded.
    inline int NnueEvaluate(const GameState& st) {
        // 1. Update(st): the cache is now correct for this position (both views)
        Update(st);
        // 2. us = the view of the side to move, them = the other view:
        const int16_t* us   = st.nnueAcc[st.whiteToMove ? WHITE : BLACK];
        const int16_t* them = st.nnueAcc[st.whiteToMove ? BLACK : WHITE];
        // 3. the output layer, exactly as in QuantizedEvaluate:
        const QNet& q = *g_qnet;
        const int32_t out = q.b2 + OutputLayer(us, them, q.W2);

        const int64_t sideToMove = (int64_t)out * (int64_t)EVAL_SCALE / (QA * QB);
        const int cp = (int)std::clamp<int64_t>(sideToMove, -20000, 20000);
        // 4. White's view: as it is if White is to move, negated if Black is
        return st.whiteToMove ? cp : -cp;
    }
} // namespace nnue
