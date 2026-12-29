# Released NNUE nets

Nets that a ChessFish5 version uses. This folder is tracked by git: every tag contains exactly the net it was built
with. Training output (every epoch of every run) goes to `nnue/nets/`, which is git-ignored.

Only add a net here when a version uses it: every committed net stays in the git history for good, even if it is
deleted later. Never change or reuse a released file name.

Name: `<version>nnue-<inputs>-2x<hidden>-<outputs>.nnue`, e.g. `v16nnue-768-2x128-1.nnue` =
768 inputs per view, 2 x 128 hidden neurons (side to move + other side), 1 output.

| File | Version | Network | Data | Training | Validation loss | sha256 (first 16) |
|---|---|---|---|---|---|---|
| `v16nnue-768-2x128-1.nnue` | v16 | 768 -> 2x128 -> 1, float, 394,764 bytes | gen1: 34.5 M positions, self-play of v15 (PeSTO eval) at depth 8 | `ChessFishTrainer --name gen1 --epochs 20` (epoch 20, lambda 0.25, lr 0.001 x0.5 every 5) | 0.007028 | `5d4c377798536c92` |
