#pragma once
// Settings for ChessFishTiming. Change them here and rebuild, or give them on the command line:
// a command-line argument always wins over the value here.
//
//   ChessFishTiming [all|movegen|pieces|eval|search] [--label NAME] [--baseline] [--baseline-from RUN] [--repeats N]
//
// What the results mean and how the comparison works: docs (Timing guide) or timing/TimingTests.h.

namespace timing_settings {

// Which part to measure: "all", "movegen", "pieces", "situations", "squares", "eval" or "search".
// "all" = every part.
//   movegen: perft speed on the test positions, and single move functions on 10,000 positions
//   pieces:  the moves of each piece type separately (pawns, knights, ... king): which one takes the most time
//   situations: the moves per piece type and situation (shortcut, on a line through the own king,
//            in check, en passant, promotion, castling): why a piece is slow
//   squares: the moves per piece type and start square, as heat maps in the viewer: where it is slow
//   eval:    EvaluateMaterial on the same positions
//   search:  fixed-depth searches (nodes per second, and the node count that must not change)
inline const char *PART = "all";

// A label groups runs in their own folder: "battery" saves to timing/results/battery/. Each folder
// has its own baseline and runs are only compared within their folder, so battery runs never get
// mixed up with plugged-in runs. "" = timing/results/ itself.
inline const char *LABEL = "v9.1 speed";

// true: make this run the new baseline (the reference every later run is compared with).
// Set it back to false afterwards, or every run becomes the baseline.
inline const bool SET_BASELINE = false;

// Make an earlier run (in the LABEL folder) the baseline without measuring anything: the start of
// its file name, its date and time, e.g. "2026-12-23_1954". "" = off.
inline const char *BASELINE_FROM_RUN = "";

// How many complete runs in a row (each saved as its own run, as if you started the program
// again): 3 = three runs one after the other, with a summary of how far they lie apart.
// Command line: --runs N
inline const int RUNS = 7;

// Each measurement is repeated this often; the middle value (median) is used.
inline const int REPEATS = 15;

// Seconds of warm-up before measuring: move generation is run and the time thrown away, so the
// CPU is at full speed and the caches are warm when the real measurements start. 0 = no warm-up.
inline const double WARMUP_SECONDS = 5.0;

// Number of positions the single functions and the evaluation are measured on (from random
// games with a fixed seed, so always the same positions).
inline const int POSITIONS = 10000;

// Roughly how long one measurement of a single function takes, in seconds.
inline const double SECONDS_PER_MEASUREMENT = 2.5;

// Search part: depth searched on each position.
inline const int SEARCH_DEPTH = 6;

// A change smaller than this (in %) or than the spread of the repeats counts as noise.
// 8 fits the noise measured on PC-TyboV (two runs of the same code, Dec 2026).
inline const double NOISE_PERCENT = 8.0;

// --- situations part ---------------------------------------------------------------------------
// ~20 groups. 9 repeats x 1 s: about 3 minutes, spread about 1-2%.
inline const int SITUATIONS_REPEATS = 9;
inline const double SITUATIONS_SECONDS = 1.0;

// --- squares part ------------------------------------------------------------------------------
// One measurement per piece type and start square: ~370 of them, so short measurements.
//   7 x 0.3 s: ~14 min (steady)   5 x 0.2 s: ~7 min   3 x 0.1 s: ~2.5 min (rough, for a quick look)
inline const int SQUARES_REPEATS = 3;
inline const double SQUARES_SECONDS = 0.1;
// More positions than the other parts, so rare squares (a king on a5) still get enough calls;
// squares with fewer than 30 calls are left out.
inline const int SQUARES_POSITIONS = 40000;

} // namespace timing_settings
