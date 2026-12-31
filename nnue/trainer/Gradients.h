#pragma once
// NNUE phase 4b: backpropagation. For one training position: how much does the loss change if a weight goes up
// a tiny bit? That number is the weight's gradient; training moves each weight a small step the OTHER way.
//
// The forward pass, with names used below (j = 0 .. H-1):
//   acc_us   = b1 + sum of W1 rows of the active features of "us"    (side to move)
//   acc_them = b1 + sum of W1 rows of the active features of "them"
//   a_us = clamp(acc_us, 0, 1),  a_them = clamp(acc_them, 0, 1)
//   out  = b2 + sum W2[j] * a_us[j] + sum W2[H+j] * a_them[j]
//   p    = Prediction(out),  t = Target(pos),  loss = (p - t)^2
//
// Backwards ("blame flows back"):
//   1. g            = 2 * (p - t) * p * (1 - p)                  d loss / d out (sigmoid slope = p(1-p))
//   2. db2         += g
//      dW2[j]      += g * a_us[j]          dW2[H+j] += g * a_them[j]
//   3. da_us[j]     = g * W2[j]            da_them[j] = g * W2[H+j]
//   4. dacc_us[j]   = da_us[j]   if 0 < acc_us[j]   < 1, else 0   (clamped: flat, so no blame)
//      dacc_them[j] = da_them[j] if 0 < acc_them[j] < 1, else 0
//   5. db1[j]      += dacc_us[j] + dacc_them[j]                  (b1 is in both accumulators)
//      dW1[f][j]   += dacc_us[j]   for every active feature f of "us"
//      dW1[f][j]   += dacc_them[j] for every active feature f of "them"
// Everything is ADDED (+=) into the gradients, so a batch of positions can collect its gradients in one place.
#include <cstring>
#include "../Network.h"
#include "Loss.h"

namespace nnue {

    // The same shape as Network: one gradient per weight (as big as a Network): create it with std::make_unique.
    struct Gradients {
        float W1[NUM_FEATURES][H];
        float b1[H];
        float W2[2 * H];
        float b2;
    };

    // All gradients to 0 (before each batch).
    inline void Clear(Gradients& g) {
        std::memset(&g, 0, sizeof(Gradients));
    }

    // Forward and backward pass for one position: ADDS this position's gradients into `grads`
    // and returns its loss (so the trainer can show the average loss).
    inline float Backward(const Network& net, const TrainingPos& pos, float lambda, Gradients& grads) {
        // ---- Forward: the same as Forward in Network.h, but every in-between value is kept ----
        // (accUs/accThem = acc_us/acc_them and aUs/aThem = a_us/a_them in the comment at the top)
        const int us = pos.st.whiteToMove ? WHITE : BLACK;   // the side to move: its view goes first
        const int them = 1 - us;

        float accUs[H], accThem[H];                          // first layer, before the clamp (step 4 needs it)
        Accumulate(net, pos.st, us, accUs);
        Accumulate(net, pos.st, them, accThem);

        float aUs[H], aThem[H];                              // after the clamp (step 2 needs it)
        float out = net.b2;
        for (int j = 0; j < H; ++j) {
            aUs[j] = ClippedReLU(accUs[j]);
            aThem[j] = ClippedReLU(accThem[j]);
            out += net.W2[j] * aUs[j] + net.W2[H + j] * aThem[j];
        }

        const float p = Prediction(out);                     // what the net says (win chance, side to move)
        const float t = Target(pos, lambda);                 // what it should say
        const float loss = Loss(p, t);

        // ---- Backward: steps 1 to 5 from the comment at the top ----
        // 1. How the loss changes with `out`: "how wrong" (2(p - t)) times the sigmoid's slope (p(1 - p)).
        const float g = 2.0f * (p - t) * p * (1.0f - p);

        // 2. Output layer: each W2 weight is blamed by how active its neuron was; b2 gets g itself.
        grads.b2 += g;
        float daccUs[H], daccThem[H];
        for (int j = 0; j < H; ++j) {
            grads.W2[j]     += g * aUs[j];
            grads.W2[H + j] += g * aThem[j];               // the "them" half starts at H

            // 3. Back into the neurons: each neuron is blamed by its W2 weight.
            const float daUs = g * net.W2[j];
            const float daThem = g * net.W2[H + j];

            // 4. Through the clamp: only where it isn't flat (0 < acc < 1). A neuron clamped at 0 or 1
            //    doesn't change when its input changes a little, so it gets no blame.
            daccUs[j] = daUs * ClippedReLUSlope(accUs[j]);
            daccThem[j] = daThem * ClippedReLUSlope(accThem[j]);

            // 5a. b1 is in both accumulators, so it collects blame from both.
            grads.b1[j] += daccUs[j] + daccThem[j];
        }

        // 5b. First layer: only the rows of the active features (the pieces on the board) get blame,
        //     each the dacc of the view it belongs to. The other ~700 rows get nothing.
        int featuresUs[MAX_ACTIVE], featuresThem[MAX_ACTIVE];
        const int nUs = ActiveFeatures(pos.st, us, featuresUs);
        const int nThem = ActiveFeatures(pos.st, them, featuresThem);
        for (int k = 0; k < nUs; ++k) {
            float *row = grads.W1[featuresUs[k]];
            for (int j = 0; j < H; ++j) row[j] += daccUs[j];
        }
        for (int k = 0; k < nThem; ++k) {
            float *row = grads.W1[featuresThem[k]];
            for (int j = 0; j < H; ++j) row[j] += daccThem[j];
        }

        return loss;
    }

} // namespace nnue
