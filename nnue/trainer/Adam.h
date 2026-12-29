#pragma once
// NNUE phase 4c: the Adam optimizer. After a batch of positions, Backward has added up a gradient for every
// weight; Adam turns those into a step for each weight, with its own step size per weight.
//
// Per weight w with batch gradient g (the sum from Backward divided by the batch size), at step t = 1, 2, ...:
//   m  = BETA1 * m + (1 - BETA1) * g          running average of the DIRECTION (smooths out jumps)
//   v  = BETA2 * v + (1 - BETA2) * g * g      running average of the SIZE
//   mh = m / (1 - BETA1^t)                     correction: m and v start at 0, so early on they are too small
//   vh = v / (1 - BETA2^t)
//   w -= lr * mh / (sqrt(vh) + EPSILON)        a big step where gradients are steady, a small one where they jump
#include <cmath>
#include "Gradients.h"

namespace nnue {

    constexpr float ADAM_BETA1 = 0.9f;
    constexpr float ADAM_BETA2 = 0.999f;
    constexpr float ADAM_EPSILON = 1e-8f;
    constexpr float ADAM_DEFAULT_LR = 0.001f;   // learning rate: how big the steps are

    // Adam's memory: m and v for every weight (the same shape as the network, so Gradients is reused),
    // plus the number of steps taken. About 770 KB: create it with std::make_unique.
    struct Adam {
        Gradients m;
        Gradients v;
        int t = 0;
    };

    // Before training starts: m and v to 0, no steps taken.
    inline void Clear(Adam& adam) {
        Clear(adam.m);
        Clear(adam.v);
        adam.t = 0;
    }

    // One weight: update its m and v and move it. `correction1/2` = 1 - BETA^t, the same for all weights
    // in one step, so AdamStep works them out once.
    inline void AdamUpdate(float& w, float g, float& m, float& v, float lr, float correction1, float correction2) {
        m = ADAM_BETA1 * m + (1.0f - ADAM_BETA1) * g;       // average direction
        v = ADAM_BETA2 * v + (1.0f - ADAM_BETA2) * g * g;   // average size (squared)
        const float mh = m / correction1;                   // corrected for the start at 0
        const float vh = v / correction2;
        w -= lr * mh / (std::sqrt(vh) + ADAM_EPSILON);      // the step: along mh, smaller where gradients are big
    }

    // One training step: `grads` holds the SUM of the gradients of `batchSize` positions (from Backward).
    // Every weight of `net` moves once.
    inline void AdamStep(Network& net, const Gradients& grads, int batchSize, Adam& adam, float lr = ADAM_DEFAULT_LR) {
        // 1. Count the step FIRST: with t = 0 the corrections would be 1 - BETA^0 = 0 (division by zero).
        ++adam.t;
        const float correction1 = 1.0f - std::pow(ADAM_BETA1, (float)adam.t);
        const float correction2 = 1.0f - std::pow(ADAM_BETA2, (float)adam.t);
        const float scale = 1.0f / (float)batchSize;   // grads holds a SUM: times this = the batch average

        // 2. Every weight once. Rows of W1 whose pieces were not in this batch have gradient 0, but still move a
        //    little: their m still carries the direction of earlier steps (that is normal for Adam).
        for (int f = 0; f < NUM_FEATURES; ++f)
            for (int j = 0; j < H; ++j)
                AdamUpdate(net.W1[f][j], grads.W1[f][j] * scale, adam.m.W1[f][j], adam.v.W1[f][j], lr, correction1, correction2);
        for (int j = 0; j < H; ++j)
            AdamUpdate(net.b1[j], grads.b1[j] * scale, adam.m.b1[j], adam.v.b1[j], lr, correction1, correction2);
        for (int j = 0; j < 2 * H; ++j)
            AdamUpdate(net.W2[j], grads.W2[j] * scale, adam.m.W2[j], adam.v.W2[j], lr, correction1, correction2);
        AdamUpdate(net.b2, grads.b2 * scale, adam.m.b2, adam.v.b2, lr, correction1, correction2);
    }

} // namespace nnue
