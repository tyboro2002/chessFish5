#include "visuals/GUIEngineGame.h"
#include "engines/General.h"
#include "move_generation/General.h"
#include <iostream>
#include "magicgen/generate_bishop_magics.h"
#include "magicgen/generate_rook_magics.h"
#include "magicgen/test_rook_runtime_check.h"
#include "compare/CompareRunner.h"
#include "engines/TranspositionTable.h"
#include <sstream>
#include "uci/UCIEngine.h" // UCI implementation
#include "timing/TimingTests.h" // Timing tests

//#define RUN_GENERAL_MOVE_TESTS
//#define MAGIC_GEN_BISCHOP
//#define MAGIC_GEN_ROOK
//#define RUN_ROOK_TEST_MAIN
//#define COMPARE
#define DRAW

// Optional: enable to run perft-style move generation tests from main
//#define RUN_GENERAL_MOVE_TESTS
//#define RUN_TIMING_TESTS
#ifdef RUN_GENERAL_MOVE_TESTS
#include "tests/General.h"
#endif

using namespace std;

int main() {
    #ifdef MAGIC_GEN_BISCHOP
        generate_bishop_magics();
    #endif
    #ifdef MAGIC_GEN_ROOK
        generate_rook_magics();
    #endif
    #ifdef RUN_ROOK_TEST_MAIN
        run_rook_runtime_check();
    #endif
    #ifdef RUN_GENERAL_MOVE_TESTS
        run_General_Tests();
    #endif
    #ifdef RUN_TIMING_TESTS
        run_Timing_Tests();
        return 0;
    #endif
    #ifdef COMPARE
        const int nGames = 25;
        // Define groups of engines to compare (paired)
        std::vector<EngineConfig> groupA = {
            // { EngineType::Random, 1, 1000, true, false },
            // { EngineType::Random, 1, 1000, true, false },
            // { EngineType::Minimax, 1, 1000, true, false },
            // { EngineType::MinimaxIterative, 5, 1000, true, false },
            { EngineType::MinimaxIterative, 10, 1000, true, false },
        };
        std::vector<EngineConfig> groupB = {
            // { EngineType::Minimax, 2, 1000, true, false },
            // { EngineType::MinimaxIterative, 5, 1000, true, false },
            // { EngineType::Minimax, 2, 1000, true, false },
            // { EngineType::MinimaxIterative, 5, 1000, true, false },
            { EngineType::MinimaxIterative, 10, 1000, true, true },
        };
        RunCompareBatch(nGames, groupA, groupB);
        return 0;
    #endif
    
    #ifdef UCI
        return RunUCI();
    #endif

    #ifdef DRAW
    Example demo;
    // Increase width to allow space at the right of the board for UI controls
    if (demo.Construct(1300, 984, 1, 1))
        demo.Start();
    # endif
    return 0;
}