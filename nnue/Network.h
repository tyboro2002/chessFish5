#pragma once
// NNUE network, simple float version (phase 2):
//   768 -> H (twice: side to move "us" and the other side "them") -> clamp(0,1) -> 2H -> 1
// out is in "network units"; centipawns from the side to move's view = out * EVAL_SCALE.
#include <cstdint>
#include <string>
#include "Features.h"

namespace nnue {

    constexpr int H = 128;              // hidden size (first layer)
    constexpr float EVAL_SCALE = 400.0f;

    struct Network {
        float W1[NUM_FEATURES][H];      // row per input feature: adding a feature = adding a row
        float b1[H];
        float W2[2 * H];                // first H: "us" (side to move), next H: "them"
        float b2;
    };
    // Note: W1 is 768*128*4 bytes = 384 KB. Allocate a Network with new / std::make_unique,
    // not as a local variable (that would be too big for the stack).

    // Sets every weight and bias to 0.
    inline void Clear(Network& net) {
        // TODO
    }

    // Random start values (fixed seed = reproducible): W1 uniform in +-1/sqrt(32), W2 in +-1/sqrt(2*H), biases 0.
    inline void InitRandom(Network& net, uint32_t seed) {
        // TODO (std::mt19937 + std::uniform_real_distribution<float>)
    }

    // acc = b1 + sum of the W1 rows of all active features of `st` from `perspective`.
    inline void Accumulate(const Network& net, const GameState& st, int perspective, float acc[H]) {
        // TODO: use ActiveFeatures
    }

    // The activation: clamp(x, 0, 1).
    inline float ClippedReLU(float x) {
        // TODO
    }

    // Network output for `st`, from the side to move's view (not yet multiplied by EVAL_SCALE).
    inline float Forward(const Network& net, const GameState& st) {
        // TODO: us = side to move, them = the other side;
        //       Accumulate both, activate, out = b2 + sum W2[j]*a_us[j] + sum W2[H+j]*a_them[j]
    }

    // Save / load: header "CFN1" (4 bytes) + H as int32, then W1, b1, W2, b2 as raw floats.
    // Return false on any error (file not found, wrong header, wrong H, file too short).
    inline bool Save(const Network& net, const std::string& path) {
        // TODO (std::ofstream, binary)
    }
    inline bool Load(Network& net, const std::string& path) {
        // TODO (std::ifstream, binary; check header and H)
    }

} // namespace nnue