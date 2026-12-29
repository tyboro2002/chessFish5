#pragma once
// NNUE network, simple float version (phase 2):
//   768 -> H (twice: side to move "us" and the other side "them") -> clamp(0,1) -> 2H -> 1
// out is in "network units"; centipawns from the side to move's view = out * EVAL_SCALE.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>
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
        std::memset(&net, 0, sizeof(Network));
    }

    // Random start values (fixed seed = reproducible): W1 uniform in +-1/sqrt(32), W2 in +-1/sqrt(2*H), biases 0.
    // Why these ranges: about 32 inputs are 1, so acc is a sum of ~32 W1 values. With +-1/sqrt(32) that sum
    // lands around -1..1, right where clamp(0,1) bends. The output sums 2H values in 0..1, so +-1/sqrt(2H)
    // keeps it small too. (Same seed = same network with the same compiler; MSVC and GCC may differ.)
    inline void InitRandom(Network& net, uint32_t seed) {
        // The generator: the ONE source of randomness. Each call gives the next raw 32-bit number;
        // the seed fixes that whole sequence, so the same seed always gives the same network.
        std::mt19937 rng(seed);

        const float r1 = 1.0f / std::sqrt(32.0f);     // W1 range: +-0.177
        const float r2 = 1.0f / std::sqrt(2.0f * H);  // W2 range: +-0.0625 (for H = 128)

        // Two distributions (no randomness of their own): each turns rng's next raw number
        // into a float spread evenly over its range. d1 for W1, d2 for W2.
        std::uniform_real_distribution<float> d1(-r1, r1);
        std::uniform_real_distribution<float> d2(-r2, r2);

        // W1: 768 rows of H weights (uses the first 768*H numbers of the sequence).
        for (int f = 0; f < NUM_FEATURES; ++f)
            for (int j = 0; j < H; ++j)
                net.W1[f][j] = d1(rng);

        // W2: the 2H output weights (the next 2H numbers of the same sequence).
        for (int j = 0; j < 2 * H; ++j)
            net.W2[j] = d2(rng);

        // Biases start at 0: training moves them where they are needed.
        std::fill(std::begin(net.b1), std::end(net.b1), 0.0f);
        net.b2 = 0.0f;
    }

    // acc = b1 + sum of the W1 rows of all active features of `st` from `perspective`.
    inline void Accumulate(const Network& net, const GameState& st, int perspective, float acc[H]) {
        std::memcpy(acc, net.b1, sizeof(net.b1)); // copy all 128 values
        int features[MAX_ACTIVE] = {};
        const int n = ActiveFeatures(st, perspective, features);
        for (int k = 0; k < n; ++k) {           // every piece on the board
            const float *row = net.W1[features[k]];   // its row of H weights
            for (int j = 0; j < H; ++j)         // add the row to the accumulator, element by element
                acc[j] += row[j];
        }
    }

    // The activation: clamp(x, 0, 1).
    inline float ClippedReLU(float x) {
        return std::clamp(x, 0.0f, 1.0f);
    }

    // The slope of ClippedReLU: 1 where it passes changes on (0 < x < 1), 0 where it is flat.
    inline float ClippedReLUSlope(float x) {
        return (x > 0.0f && x < 1.0f) ? 1.0f : 0.0f;
    }

    // Network output for `st`, from the side to move's view (not yet multiplied by EVAL_SCALE).
    inline float Forward(const Network& net, const GameState& st) {
        // Accumulate both, activate, out = b2 + sum W2[j]*a_us[j] + sum W2[H+j]*a_them[j]
        const int us = st.whiteToMove ? WHITE : BLACK;
        const int them = 1 - us;
        float accUs[H], accThem[H];
        Accumulate(net, st, us, accUs);
        Accumulate(net, st, them, accThem);
        float out = net.b2;
        for (int j = 0; j < H; j++) {
            out += net.W2[j] * ClippedReLU(accUs[j]); // first H weights belong to us
            out += net.W2[H + j] * ClippedReLU(accThem[j]); // next H weights belong to them
        }
        return out;
    }

    // Save / load: header "CFN1" (4 bytes) + H as int32, then W1, b1, W2, b2 as raw floats.
    // Return false on any error (file not found, wrong header, wrong H, file too short or too long).
    // The file is ChessFish5's own binary format (no standard type); use the extension .nnue, e.g. nnue/nets/cf-001.nnue.
    // Floats are written as raw bytes, little-endian on x86/x64, so a file works on any PC with the same float layout.
    // The file format rules, checked when compiling: on a CPU where they don't hold, the build stops
    // here instead of Save/Load silently writing or reading garbage.
    static_assert(std::endian::native == std::endian::little,
                  "the .nnue format is little-endian: add byte swapping in Save/Load for this CPU");
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
                  "the .nnue format stores 4-byte IEEE 754 floats");

    inline bool Save(const Network& net, const std::string& path) {
        std::ofstream f(path, std::ios::binary);          // binary: no line-ending conversion on Windows
        if (!f) return false;                              // could not create the file (missing folder, no rights)

        const int32_t h = H;
        f.write("CFN1", 4);                                // magic: "ChessFish Network, version 1"
        f.write(reinterpret_cast<const char*>(&h), sizeof(h));
        // Each array is one block in memory, so sizeof gives all its bytes at once (W1: 768*H floats).
        f.write(reinterpret_cast<const char*>(net.W1), sizeof(net.W1));
        f.write(reinterpret_cast<const char*>(net.b1), sizeof(net.b1));
        f.write(reinterpret_cast<const char*>(net.W2), sizeof(net.W2));
        f.write(reinterpret_cast<const char*>(&net.b2), sizeof(net.b2));
        return f.good();                                   // false if any write failed (e.g. disk full)
    }

    // The size of a network file: "CFN1" + H, then W1, b1, W2 and b2 (394,764 bytes for H = 128).
    constexpr std::size_t NET_FILE_BYTES = 4 + sizeof(int32_t) + sizeof(Network::W1) + sizeof(Network::b1) +
                                           sizeof(Network::W2) + sizeof(Network::b2);

    // Reads a network from a block of bytes in the file format above (a file read into memory, or the net that is
    // embedded in the program). Returns false, and leaves `net` unchanged, if the block is not exactly one of our
    // networks: wrong header, wrong H, too short or too long.
    inline bool LoadFromMemory(Network& net, const unsigned char* data, std::size_t size) {
        if (data == nullptr || size != NET_FILE_BYTES) return false;   // too short or too long
        if (std::memcmp(data, "CFN1", 4) != 0) return false;            // not one of our files
        int32_t h = 0;
        std::memcpy(&h, data + 4, sizeof(h));
        if (h != H) return false;                                       // made for another hidden size

        // Copy into a separate network first and only then into `net`: `net` changes only when all checks passed.
        auto tmp = std::make_unique<Network>();                         // too big for the stack
        const unsigned char* p = data + 4 + sizeof(h);
        std::memcpy(tmp->W1, p, sizeof(tmp->W1)); p += sizeof(tmp->W1);
        std::memcpy(tmp->b1, p, sizeof(tmp->b1)); p += sizeof(tmp->b1);
        std::memcpy(tmp->W2, p, sizeof(tmp->W2)); p += sizeof(tmp->W2);
        std::memcpy(&tmp->b2, p, sizeof(tmp->b2));
        net = *tmp;                                                     // success: copy the whole network at once
        return true;
    }

    inline bool Load(Network& net, const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;                              // file not found / not readable
        // The whole file into memory (one byte more than a network, so a file that is too long is noticed),
        // then the same checks as for an embedded net. A failed load leaves `net` unchanged.
        std::vector<unsigned char> bytes(NET_FILE_BYTES + 1);
        f.read(reinterpret_cast<char*>(bytes.data()), (std::streamsize)bytes.size());
        return LoadFromMemory(net, bytes.data(), (std::size_t)f.gcount());
    }

} // namespace nnue