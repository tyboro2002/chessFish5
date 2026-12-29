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

// The net used when nothing else is set: CMake sets this to <project>/nnue/nets/<file> for the engine targets.
#ifndef NNUE_DEFAULT_NET
#define NNUE_DEFAULT_NET ""
#endif

namespace nnue {

    inline std::unique_ptr<Network> g_net;   // empty = no network loaded: the engine uses PeSTO
    inline std::string g_netFile;            // the file it came from (for "info string" messages)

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
