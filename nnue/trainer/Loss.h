#pragma once
// NNUE phase 4a: what the network SHOULD output for a training position, and how wrong it is.
//
// Everything here is a "win chance" between 0 and 1, from the SIDE TO MOVE's view:
//   - the network's output `out` is in network units (centipawns = out * EVAL_SCALE = out * 400),
//     so its win chance is sigmoid(out)
//   - the search score from the data file (centipawns) becomes sigmoid(score / 400)
//   - the game result is already 1 / 0.5 / 0
// sigmoid(x) = 1 / (1 + e^-x): +400 cp -> 0.73, 0 -> 0.5, -400 cp -> 0.27.
#include <cmath>
#include "../Network.h"           // EVAL_SCALE
#include "../datagen/Data.h"      // TrainingPos (score and result from White's view)

namespace nnue {

    constexpr float DEFAULT_LAMBDA = 0.25f;   // how much the game result counts in the target (0 = only the search score)

    // 1 / (1 + e^-x)
    inline float Sigmoid(float x) {
        return 1.0f / (1.0f + std::exp(-x));
    }

    // The target win chance for `p`, from the side to move's view:
    //   target = (1 - lambda) * sigmoid(score / EVAL_SCALE) + lambda * result
    // The data file stores score and result from White's view: if Black is to move,
    // use -score and 1 - result instead.
    inline float Target(const TrainingPos& p, float lambda = DEFAULT_LAMBDA) {
        float score = p.score;
        float result = p.result;
        if (!p.st.whiteToMove){
            score = -score;
            result = 1.0f - result;
        }
        float fromScore = Sigmoid(score / EVAL_SCALE);
        return (1.0f - lambda) * fromScore + lambda * result;
    }

    // The network's win chance for its output `out` (network units, side to move's view).
    inline float Prediction(float out) {
        return Sigmoid(out);   // no "/ EVAL_SCALE" here: out is already "centipawns / 400"
    }

    // How wrong the prediction is: (prediction - target)^2. Training makes the average of this small.
    inline float Loss(float prediction, float target) {
        const float d = prediction - target;   // how far off; negative = too low, positive = too high
        return d * d;                          // squared: never negative, and big mistakes count much more
    }

} // namespace nnue
