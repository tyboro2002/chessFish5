#pragma once
// The size of the NNUE network's hidden layer, defined once. Everything follows it: the network and the trainer
// (nnue/Network.h, nnue/trainer/), the int16 engine net and the accumulator cache in GameState (Board.h).
//
// To try another size: change H here, rebuild, and train a new net with it. A net file stores its H, and a program
// only loads nets of its own size. So after a change, old nets (and the release net that CMakeLists.txt embeds,
// NNUE_RELEASE_NET) no longer load: give the engine a net of the new size with the UCI option EvalFile, and release
// one before embedding it.
namespace nnue {
    constexpr int H = 256;   // hidden neurons per view: 768 inputs -> H (x2: side to move, other side) -> 1 output
}
