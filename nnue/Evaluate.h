#pragma once
// NNUE phase 5: the network as the engine's evaluation.
// One global network, loaded once (at startup from the default file, or later with the UCI option EvalFile).
// The search asks Evaluate(st) (engines/Minimax.h): the network if one is loaded, otherwise PeSTO (EvaluateMaterial).
//
// The one thing to get right: the network answers for the SIDE TO MOVE (in network units, x EVAL_SCALE = centipawns),
// but the search works with scores from WHITE's view, like EvaluateMaterial. A sign mistake here makes the engine
// play the worst moves it can find; the symmetry test catches it.
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include "Network.h"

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
        return true;
#else
        return false;
#endif
    }

    // Loads `path` into a NEW network and only then replaces g_net: a file that fails to load leaves the
    // current network (or none) as it was. Returns false if the file can't be loaded.
    inline bool LoadEvalFile(const std::string& path) {
        auto net = std::make_unique<Network>();      // 384 KB: on the heap
        if (path.empty() || !Load(*net, path)) return false;   // g_net stays as it was
        g_net = std::move(net);                      // the old network (if any) is freed here
        g_netFile = path;
        return true;
    }

    // The network's evaluation of `st` in centipawns, from WHITE's view (like EvaluateMaterial).
    // Only call this when g_net is set.
    inline int NnueEvaluate(const GameState& st) {
        const float sideToMove = Forward(*g_net, st) * EVAL_SCALE;              // centipawns for the side to move
        const int cp = std::clamp((int)std::lround(sideToMove), -20000, 20000);   // far from the mate scores (900000+)
        return st.whiteToMove ? cp : -cp;                                         // -> White's view
    }

} // namespace nnue
