# ChessFish5

A UCI chess engine written in C++ by Tybo Verslype.

Download the latest version from [Releases](https://github.com/tyboro2002/chessFish5/releases), or build it from source (see below).
It plays in any UCI chess GUI (Cute Chess, Arena, BanksiaGUI, ...) or on Lichess as a bot.

## Strength

v16 brings an NNUE evaluation (a small neural network) and is far stronger than v15: +390 ±73 Elo in self-play
(183 games, 5s+0.05s), and SPRT-passed at 100 and 200 ms per move. Its CCRL-scale rating is still to be measured;
a rough own estimate is about 2900.

Before NNUE, in a gauntlet against CCRL-rated engines (Drofa, Stash, WyldChess) at CCRL-like conditions
(10s+0.1s, 256 MB hash), v13 scored about 2450 and v14 about 2650 (2619–2676, 800 games); v15 gained about
+47 Elo over v14 in self-play.

## Features

**Board and move generation**
- Bitboards with magic bitboards for sliding pieces
- Legal move generation with pin and check detection

**Search**
- Iterative deepening, alpha-beta with principal variation search (PVS)
- Transposition table (Zobrist hashing), configurable size
- Aspiration windows (from depth 5)
- Quiescence search (captures), with SEE pruning of losing captures
- Null move pruning (R = 3 + depth/4)
- Reverse futility pruning (RFP) and late move pruning (LMP) near the leaves
- Late move reductions (LMR), logarithmic in depth and move number
- Draw detection: repetition (2nd occurrence in the search), 50-move rule, insufficient material

**Move ordering**
- Hash move, then captures by MVV-LVA
- Static exchange evaluation (SEE): losing captures are tried after the quiet moves
- Killer moves, countermove heuristic, history heuristic with penalties

**Evaluation**
- NNUE: 768 inputs (piece on square) per side → 2×128 → 1, trained on 34.5 million positions of self-play
  with ChessFish5's own data generator and trainer (C++, no external tools)
- int16 weights and an incrementally updated accumulator; the net is embedded in the program
- `EvalFile` loads another net; without a net the engine falls back to the PeSTO evaluation
  (tapered piece-square tables, isolated pawns, king shelter, endgame mop-up)

**Time management**
- Soft and hard time limits; uses increment and `movestogo`

## UCI options

| Option | Default | Range | Meaning |
|---|---|---|---|
| `Hash` | 24 | 1-4096 | transposition table size in MB |
| `Depth` | 64 | 1-64 | maximum search depth |
| `UseTT` | true | | use the transposition table |
| `Threads` | 1 | 1 | single-threaded |
| `EvalFile` | `<embedded>` | | NNUE net: a `.nnue` file path, `<embedded>` (the built-in net) or `<empty>` (PeSTO evaluation) |

## Downloads

Each release has four stand-alone programs (no DLLs or libraries needed). All four play exactly the same:

| File | For |
|---|---|
| `ChessFish5-<version>-windows-x86-64-v2.exe` | Windows, any 64-bit PC |
| `ChessFish5-<version>-windows-x86-64-v3.exe` | Windows, PCs with AVX2 (Intel 2013+, AMD 2015+) |
| `ChessFish5-<version>-linux-x86-64-v2` | Linux, any 64-bit PC |
| `ChessFish5-<version>-linux-x86-64-v3` | Linux, PCs with AVX2 |

On Linux, make the file executable first: `chmod +x ChessFish5-<version>-linux-x86-64-v2`.

## Building

The project uses CMake and GCC (on Windows: through WSL, e.g. the `WSL-GCC-Release` configuration in Visual Studio).

| Target | What it is |
|---|---|
| `ChessFish5UCI` | the UCI engine |
| `ChessFish5` | the engine with a graphical board |
| `ChessFishTests` | move generation and evaluation tests |
| `ChessFishTiming` | speed benchmarks |
| `ChessFishCompareTest` | matches between engine versions (by Git tag) |
| `ChessFishEloTest` | matches against Stockfish at set strengths |
| `ChessFishCCRLTest` | gauntlet against CCRL-rated engines with real clocks, for a CCRL-scale rating |
| `ChessFishDatagen` | NNUE training data: self-play games → positions with score and result |
| `ChessFishTrainer` | trains an NNUE net on that data (`nnue/trainer/viewer.html` shows the runs) |

Release builds (Windows and Linux, the programs listed under Downloads), in WSL in the project folder:

```bash
sudo apt install g++-mingw-w64-x86-64    # once, for the Windows builds
deploy/build_release.sh                   # -> out/release/
```

## Documentation

Guides for the engine and every test tool are in [`docs/`](docs/README.md).

## Versions

| Version | Change |
|---|---|
| v16 | NNUE evaluation (net `v16nnue-768-2x128-1`, int16, incremental accumulator, embedded) |
| v15 | Aspiration windows |
| v14 | Pruning: logarithmic LMR, stronger null move, RFP, LMP, SEE pruning in quiescence |
| v13 | Move ordering: history penalty, countermove, SEE |
| v12 | Time management: more moves expected early in the game |
| v11 | Time management, no depth cap |
| v10 | A repeated position (2nd time) is a draw in the search |
| v9 | 2.5x faster search |
| v8 | PVS + LMR |
| v7 | Fast legality check |
| v6 | PeSTO evaluation |
| v5 | LMR (late move reductions) |
| v4 | Null-move pruning |
| v3 | Quiescence search |
