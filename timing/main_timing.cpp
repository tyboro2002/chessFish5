// ChessFishTiming: how fast are move generation, the evaluation and the search?
// Settings: timing/settings.hpp. Command-line arguments override them:
//   ChessFishTiming [all|movegen|eval|search] [--label NAME] [--baseline] [--baseline-from RUN] [--repeats N]
// Results: timing/results/ or timing/results/<label>/ (one CSV per run, compared with that folder's
// baseline and previous run). To look at them: open timing/viewer.html and add the results folder.
#include "TimingTests.h"

int main(int argc, char **argv) { return run_Timing_Tests(argc, argv); }
