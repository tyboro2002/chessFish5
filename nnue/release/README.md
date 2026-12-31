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
| `v16.1nnue-768-2x128-1.nnue` | v16.1 | 768 -> 2x128 -> 1, float, 394,764 bytes | gen2 + gen3 + gen4: 83.7 M positions (46 files), self-play at depth 8 scored by the v16 net (gen2, 27.8 M), the gen2 net (gen3, 20.9 M) and the gen2+gen3 net (gen4, 35.0 M) | `ChessFishTrainer --name gen2-4 --epochs 20` (renamed gen2-3-4; epoch 20, lambda 0.25, lr 0.001 x0.5 every 5) | 0.007985 | `4dbfc29a3cf2efd8` |
