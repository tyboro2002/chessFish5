#pragma once
// ============================================================================================
//  Elo test settings: edit this file, rebuild the ChessFishEloTest target, run it.
//
//  Every configuration in SUITE plays GAMES_PER_LEVEL games against Stockfish at each strength
//  in STOCKFISH_ELOS (half with white, half with black; each opening is played with both colours).
//  The Elo of each configuration is estimated from all its games together.
//
//  Stockfish's UCI_Elo scale is calibrated at roughly 60 s + 0.6 s per game (CCRL-like). The
//  numbers are a good yardstick for comparing your settings, not an official rating.
// ============================================================================================
#include <string>
#include <vector>
#include "../engines/General.h" // EngineType

namespace elotest {

// --- Stockfish ------------------------------------------------------------------------------
// Full path to the Stockfish executable.
//   WSL / Linux:  sudo apt install stockfish   ->  "/usr/games/stockfish"
//   Windows:      download from https://stockfishchess.org/download/  ->  "C:/tools/stockfish/stockfish.exe"
inline const std::string STOCKFISH_PATH = "/usr/games/stockfish";

// Stockfish strengths to play against (UCI_Elo). Stockfish accepts 1320..3190.
// Pick levels around where you expect your engine to be: results are most precise when the
// engine scores between 25% and 75% against a level.
inline const std::vector<int> STOCKFISH_ELOS = { 2200, 2500, 2800, 3100 };
//inline const std::vector<int> STOCKFISH_ELOS = { 1320, 1600, 1900 };

// Stockfish's thinking time per move in ms. -1 = the same as the configuration being tested.
//inline constexpr int STOCKFISH_MOVETIME_MS = -1;
inline constexpr int STOCKFISH_MOVETIME_MS = 200;   // fixed, so timed and depth configurations meet the same Stockfish

// --- Games ----------------------------------------------------------------------------------
// Games against EACH Stockfish level, for EACH configuration. Use an even number (colour pairs).
// Rough precision of the final estimate (95%): 30 games/level x 3 levels ~ +-70 Elo,
// 100 games/level x 3 levels ~ +-40 Elo.
inline constexpr int GAMES_PER_LEVEL = 20; 

// A game that reaches this many half-moves is scored as a draw.
inline constexpr int MAX_PLIES = 400;

// Print every finished game (true) or only a summary per Stockfish level (false).
inline constexpr bool VERBOSE = true;

// --- Output files ---------------------------------------------------------------------------
// One games file and one results file per configuration (and parameter value), in a folder
// per test named after ENGINE_VERSION and/or PARAM_NAME, e.g.
//     elotest/results/Isolated-pawn/Depth-3-TT_20_games.txt   (+ Depth-3-TT_20_results.csv)
// RESULTS_CSV and GAMES_LOG are the end of those names; "" = don't write that file.
// RESULTS_CSV: one line per configuration with its Elo.
inline const std::string RESULTS_CSV = "results.csv";
// GAMES_LOG: every game with its moves (UCI notation): the file to drop into viewer.html.
inline const std::string GAMES_LOG   = "games.txt";

// Folder for those files. CMake passes elotest/results of this project, so results land there
// wherever you start ChessFishEloTest from. The folder is created when needed.
// Set your own path to change it, or "" for the folder the program is started from.
#ifdef ELOTEST_RESULTS_DIR
inline const std::string RESULTS_DIR = ELOTEST_RESULTS_DIR;
#else
inline const std::string RESULTS_DIR = "";
#endif

// Stop the test whenever you want (Ctrl+C) and start the same program again later: with
// RESUME on it reads each configuration's games file, skips what is already played and continues
// an interrupted configuration at the next game, in the same file. To start a test over, give it
// a new ENGINE_VERSION (new folder) or delete its folder in elotest/results.
// Changed your engine? Change ENGINE_VERSION too, or the new games are added to the old results.
inline constexpr bool RESUME = true;

// Label for the version of your engine being tested. It is written with every game and result
// line, so elotest/viewer.html can compare versions, even within one results file. Change it
// whenever you change the engine (e.g. "v1 quiescence", "v2 null-move pruning"). "" = no label.
inline const std::string ENGINE_VERSION = "v13 general optimisations";   // engine as it is now

// --- Parameter sweep ------------------------------------------------------------------------
// Runs the whole SUITE once for every value in PARAM_VALUES, to find the best value of one
// parameter of your engine. Before every game, ApplyParameter(value) puts the value into your
// engine. Results are labelled "<PARAM_NAME> <value>" (e.g. "Isolated pawn 15"), so viewer.html
// shows each value as a version and the best value per configuration.
//   PARAM_NAME = ""  ->  no sweep: SUITE is played once, as before.
//
// To make something tunable, turn its constant into a variable in your engine, e.g. in
// engines/Utils.h:   static int g_isolatedPawnPenalty = 10;   and use it instead of the 10.
// Then set it here:  inline void ApplyParameter(int v) { g_isolatedPawnPenalty = v; }
inline const std::string PARAM_NAME = "";
inline const std::vector<int> PARAM_VALUES = { 0, 10, 20, 40 };   // 10 = the current value
inline void ApplyParameter(int value) { 
    //g_isolatedPawnPenalty = value; 
}

// --- Configurations of YOUR engine to test ---------------------------------------------------
struct EngineSettings {
    std::string name;     // label shown in the results
    EngineType type;      // EngineType::MinimaxIterative, Minimax, MonteCarlo, Random
    int maxDepth;         // depth limit (Minimax: fixed depth; MinimaxIterative: maximum depth)
    int moveTimeMs;       // time per move in ms (MinimaxIterative); Stockfish gets the same unless set above
    bool useTT;           // transposition table on/off
    bool useBook;         // your opening book on/off (after the test opening has been played)
    int mcIterations = 200; // MonteCarlo only: playouts per move
};

//inline const std::vector<EngineSettings> SUITE = {
//    // name            type              depth ms  TT    book
//    { "Depth 3 TT",    EngineType::Minimax, 3, 0, true,  false },
//    { "Depth 3 no TT", EngineType::Minimax, 3, 0, false, false },
//    { "Depth 4 TT",    EngineType::Minimax, 4, 0, true,  false },
//    { "Depth 4 no TT", EngineType::Minimax, 4, 0, false, false },
//    { "Depth 5 TT",    EngineType::Minimax, 5, 0, true,  false },
//    { "Depth 5 no TT", EngineType::Minimax, 5, 0, false, false },
//    { "Depth 6 TT",    EngineType::Minimax, 6, 0, true,  false },
//    { "Depth 6 no TT", EngineType::Minimax, 6, 0, false, false },
//};
// Two benchmark suites. Both write to the same results folder (one file per configuration),
// and viewer.html shows them together, so you can run them on different days in any order.
//
// WHILE WORKING - fixed depth 1 to 6, each with and without transposition table. These give the
// same games whether the laptop is busy or not. Roughly 3 h per parameter value, ~12 h for all 4
// values: spread it over a few working days. (Depth 1-2 may lose nearly every game even against
// Stockfish 1320; their Elo will then be rough or missing - that is expected.)
inline const std::vector<EngineSettings> SUITE_DEPTH = {
    // name                type                          depth  ms   TT     book
    { "Depth 1 TT",         EngineType::Minimax,           1,     0, true,  false },
    //{ "Depth 1 no TT",      EngineType::Minimax,           1,     0, false, false },
    { "Depth 2 TT",         EngineType::Minimax,           2,     0, true,  false },
    //{ "Depth 2 no TT",      EngineType::Minimax,           2,     0, false, false },
    { "Depth 3 TT",         EngineType::Minimax,           3,     0, true,  false },
    //{ "Depth 3 no TT",      EngineType::Minimax,           3,     0, false, false },
    { "Depth 4 TT",         EngineType::Minimax,           4,     0, true,  false },
    //{ "Depth 4 no TT",      EngineType::Minimax,           4,     0, false, false },
    { "Depth 5 TT",         EngineType::Minimax,           5,     0, true,  false },
    //{ "Depth 5 no TT",      EngineType::Minimax,           5,     0, false, false },
    { "Depth 6 TT",         EngineType::Minimax,           6,     0, true,  false },
    //{ "Depth 6 no TT",      EngineType::Minimax,           6,     0, false, false },
};

// WHEN THE LAPTOP IS FREE - iterative deepening with 0.1 to 3 s per move, each with and without
// transposition table. Gets weaker when the CPU is busy: run it plugged in, nothing else going on.
// This one is long: roughly 12 h per parameter value (the 2 s and 3 s configurations take most of
// it), ~48 h for all 4 values. Stop and continue whenever you like; it picks up where it stopped.
inline const std::vector<EngineSettings> SUITE_TIMED = {
    // name             type                          depth  ms    TT     book
    { "Timed 0.1s TT",    EngineType::MinimaxIterative, 64,   100, true,  false },
    //{ "Timed 0.1s no TT", EngineType::MinimaxIterative, 64,   100, false, false },
    { "Timed 0.3s TT",    EngineType::MinimaxIterative, 64,   300, true,  false },
    //{ "Timed 0.3s no TT", EngineType::MinimaxIterative, 64,   300, false, false },
    { "Timed 0.5s TT",    EngineType::MinimaxIterative, 64,   500, true,  false },
    //{ "Timed 0.5s no TT", EngineType::MinimaxIterative, 64,   500, false, false },
    { "Timed 1s TT",      EngineType::MinimaxIterative, 64,  1000, true,  false },
    //{ "Timed 1s no TT",   EngineType::MinimaxIterative, 64,  1000, false, false },
};

// >>> The suite that runs: SUITE_DEPTH while working, SUITE_TIMED when the laptop is free. <<<
//inline const std::vector<EngineSettings> &SUITE = SUITE_DEPTH;
inline const std::vector<EngineSettings>& SUITE = SUITE_TIMED;

//inline const std::vector<EngineSettings> SUITE = {
//    // name                         type                          depth  ms    TT     book
//    { "Iterative 200ms",            EngineType::MinimaxIterative, 64,    200,  true,  false },
//    { "Iterative 200ms no TT",      EngineType::MinimaxIterative, 64,    200,  false, false },
//    // { "Iterative 1s",            EngineType::MinimaxIterative, 64,   1000,  true,  false },
//    // { "Fixed depth 4",           EngineType::Minimax,           4,    200,  true,  false },
//};

// --- Openings -------------------------------------------------------------------------------
// Start lines in UCI notation. Each one is played twice per level (your engine as white, then
// as black), cycling through the list. Varied, balanced openings keep the games from repeating.
inline const std::vector<std::string> OPENINGS = {
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6",   // Ruy Lopez
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5",   // Italian
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4",   // Sicilian
    "e2e4 c7c5 g1f3 b8c6 d2d4 c5d4",   // Sicilian, Nc6
    "e2e4 e7e6 d2d4 d7d5 b1c3 f8b4",   // French Winawer
    "e2e4 e7e6 d2d4 d7d5 e4e5 c7c5",   // French Advance
    "e2e4 c7c6 d2d4 d7d5 b1c3 d5e4",   // Caro-Kann
    "e2e4 d7d5 e4d5 d8d5 b1c3 d5a5",   // Scandinavian
    "e2e4 g8f6 e4e5 f6d5 d2d4 d7d6",   // Alekhine
    "e2e4 d7d6 d2d4 g8f6 b1c3 g7g6",   // Pirc
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6",   // Queen's Gambit Declined
    "d2d4 d7d5 c2c4 c7c6 g1f3 g8f6",   // Slav
    "d2d4 d7d5 c2c4 d5c4 g1f3 g8f6",   // Queen's Gambit Accepted
    "d2d4 g8f6 c2c4 g7g6 b1c3 f8g7",   // King's Indian
    "d2d4 g8f6 c2c4 e7e6 b1c3 f8b4",   // Nimzo-Indian
    "d2d4 g8f6 c2c4 e7e6 g1f3 b7b6",   // Queen's Indian
    "d2d4 f7f5 g2g3 g8f6 f1g2 g7g6",   // Dutch
    "d2d4 d7d5 g1f3 g8f6 c1f4 e7e6",   // London
    "c2c4 e7e5 b1c3 g8f6 g1f3 b8c6",   // English
    "g1f3 d7d5 g2g3 g8f6 f1g2 e7e6",   // Reti
};

} // namespace elotest
