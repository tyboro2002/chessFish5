#pragma once
// ============================================================================================
//  CCRL test settings: edit this file, rebuild the ChessFishCCRLTest target, run it.
//
//  Estimates where your engine would stand on the CCRL Blitz rating list: it plays a gauntlet
//  against open-source engines that have a CCRL Blitz rating, with a real clock, and fits your
//  engine's rating with the opponents' ratings fixed. Results go to ccrltest/results; open
//  ccrltest/viewer.html and add that folder to see them. Run it under WSL/Linux.
// ============================================================================================
#include <string>
#include <vector>

namespace ccrltest {

// --- Which version of your engine plays ------------------------------------------------------
// Like in the compare test: a Git tag, branch or commit (built into versions/chessfish-<name>
// by comparetest/build_version.sh when needed), or ref "" = the code in your folder right now
// (the ChessFish5UCI built together with this test).
struct Engine {
    std::string name;          // short ID used in file names and the viewer, e.g. "v11"
    std::string ref;           // tag, branch or commit; "" = current code in your folder
    std::string label = "";    // optional readable description for the viewer
    std::string options = "";  // optional UCI options, e.g. "Hash=32" (separate with ;)
};
inline const Engine ENGINE = { "v16.1", "v16.1", "NNUE gen2+gen3+gen4 net (768-2x128-1)" };

// --- The opponents ------------------------------------------------------------------------------
// Engines with a published CCRL Blitz (2'+1") rating. Each one is downloaded from GitHub at its
// release tag and built by ccrltest/build_opponents.sh into ccrltest/engines/<file> the first time
// the test needs it (git, make and a C/C++ compiler are enough for the default list).
//
// Pick opponents around your engine's level: from about 200 below to 300 above. Results against
// an engine more than ~400 Elo away (almost always win or almost always loss) say little.
// To add one: look up its exact version on https://computerchess.org.uk/ccrl/404/ (the "all
// versions" list), find the matching tag on GitHub and how it is built (its README).
struct Opponent {
    std::string name;      // as on the CCRL list, e.g. "Stash 17.0"
    int ccrl;              // its CCRL Blitz rating
    std::string repo;      // GitHub repository (https URL)
    std::string tag;       // Git tag of that version
    std::string build;     // shell command run in the source folder to build it
    std::string binary;    // the program the build makes, relative to the source folder
    bool enabled = true;   // false = skip it (keeps its earlier games in the results)
};

// Ratings read from the CCRL Blitz list ("all versions") on 2026-12-26.
inline const std::vector<Opponent> OPPONENTS = {
    { "Stash 15.3",     2172, "https://github.com/mhouppin/stash-bot", "v15.3",   "cd src && make -j4 ARCH=x86-64-modern EXE=stash", "src/stash", false }, // elo to low in compare with mine
    { "Stash 17.0",     2296, "https://github.com/mhouppin/stash-bot", "v17.0",   "cd src && make -j4 ARCH=x86-64-modern EXE=stash", "src/stash" , false},  // elo to low in compare with mine
    { "Drofa 2.0.0",    2419, "https://github.com/justNo4b/Drofa",    "2.0.0",   "make -j4", "Drofa_dev", false },   // fixed 250 MB hash (no Hash option) and elo to low in compare with mine
    // Cinnamon 2.4 hangs on its first move at 60s (15 of 16 time losses there): replaced by Drofa
    { "Cinnamon 2.4",   2323, "https://github.com/gekomad/Cinnamon",   "v2.4",    "cd src && make -j4 cinnamon64-modern", "src/cinnamon", false },
    { "Stash 19.0",     2472, "https://github.com/mhouppin/stash-bot", "v19.0",   "cd src && make -j4 ARCH=x86-64-modern EXE=stash", "src/stash", false }, // elo to low in compare with mine
    { "Stash 20.0.1",   2510, "https://github.com/mhouppin/stash-bot", "v20.0.1", "cd src && make -j4 ARCH=x86-64-modern EXE=stash", "src/stash", false }, // elo to low in compare with mine
    { "WyldChess 1.51", 2602, "https://github.com/Mk-Chan/WyldChess",  "v1.51",   "cd src && make -j4", "src/wyldchess", false }, // elo to low in compare with mine
    { "Stash 21.0",     2713, "https://github.com/mhouppin/stash-bot", "v21.0",   "cd src && make -j4 ARCH=x86-64-modern EXE=stash", "src/stash", false }, // elo to low in compare with mine
    { "Belette 3.0.0",  2804, "https://github.com/vincentbab/Belette",  "v3.0.0",  "make -j4 release", "build/Release/bin/belette", false }, // elo to low in compare with mine
    { "Weiss 1.0",      2896, "https://github.com/TerjeKir/weiss",            "v1.0",   "cd src && make -j4", "src/weiss" },
    { "Altair 3.0.0",   2999, "https://github.com/Alex2262/AltairChessEngine", "v3.0.0", "make -j4", "Altair" },
    { "Weiss 1.2",      3055, "https://github.com/TerjeKir/weiss",            "v1.2",   "cd src && make -j4", "src/weiss" },
    { "Bit-Genie 9",    3087, "https://github.com/Aryan1508/Bit-Genie",       "v9",     "cd src && make -j4", "src/Bit-Genie" },
    { "Stash 29.0",     3128, "https://github.com/mhouppin/stash-bot",        "v29.0",  "cd src && make -j4 ARCH=x86-64-modern EXE=stash", "src/stash" },
    { "Weiss 1.3",      3138, "https://github.com/TerjeKir/weiss",      "v1.3",  "cd src && make -j4", "src/weiss" },
    { "Stash 30.0",     3153, "https://github.com/mhouppin/stash-bot",  "v30.0", "cd src && make -j4 ARCH=x86-64-modern EXE=stash", "src/stash" },
    { "Stash 31.0",     3208, "https://github.com/mhouppin/stash-bot",  "v31.0", "cd src && make -j4 ARCH=x86-64-modern EXE=stash", "src/stash" },
    // These two need extra compilers in WSL (Go / Rust). Install them first, then set enabled to true.
    { "Blunder 8.5.5",  2662, "https://github.com/algerbrex/blunder",  "v8.5.5",  "go build -o blunder ./blunder", "blunder", false },
    { "Tantabus 2.0.0", 2553, "https://github.com/analog-hors/tantabus", "v2.0.0", "cargo build --release -p tantabus-uci", "target/release/tantabus-uci", false },
};

// --- Time control ---------------------------------------------------------------------------
// A real clock: every engine gets BASE time for the whole game plus INC after each of its moves,
// and loses when its clock runs out. CCRL's own Blitz list plays 2 min + 1 s on a slower
// reference computer; 10 s + 0.1 s is the usual fast stand-in (the same ratio, 12x shorter).
// Every time control gets its own results subfolder (10s+0.1s/, 60s+0.6s/, ...).
struct Clock {
    int baseMs;   // time for the whole game, in milliseconds
    int incMs;    // added after every move
};
inline const std::vector<Clock> TIME_CONTROLS = {
    { 10000, 100 },
    //{ 60000, 500 },       // 6x longer: closer to CCRL's conditions, but 6x the waiting
    
    //{ 120000, 1000 },   // CCRL Blitz: 2 min + 1 s
    //{ 450000, 5000 },   // CCRL 40/15 list's 15 min + 10 s, halved for this faster laptop
};

// Extra time an engine may go over its clock before it loses on time (covers the moment between
// the engine sending its move and this program reading it). Cutechess uses a similar margin.
inline constexpr int TIME_MARGIN_MS = 50;

// Games against EACH opponent per time control (each opening twice, colours swapped).
// 100 per opponent with 6 opponents = 600 games: about +-35 Elo, roughly an hour at 10 s + 0.1 s
// with CONCURRENCY 4.
inline constexpr int GAMES_PER_OPPONENT = 100;

// Games played at the same time. Each game has 2 engine processes, but only one thinks at a time,
// so this can be about the number of CPU cores. More makes everyone play weaker than on CCRL and
// the result less reliable. Don't run other heavy programs (timing, Elo test) at the same time.
inline constexpr int CONCURRENCY = 4;

// Hash table size (MB) given to every engine that has a Hash option, yours included.
inline constexpr int HASH_MB = 256;   // CCRL Blitz rule: 128 or 256 MB, the same for all engines

// A game that reaches this many half-moves is scored as a draw.
inline constexpr int MAX_PLIES = 400;

// Print every finished game (true) or only the running total every 10 games (false).
inline constexpr bool VERBOSE = false;

// --- Output and resume -----------------------------------------------------------------------
// Subfolder of ccrltest/results for this run. "" = ENGINE.name. Keep one folder per version of
// your engine; the viewer puts the folders side by side.
//   ccrltest/results/<RUN_FOLDER>/run.csv                     which engine, which commit, settings
//   ccrltest/results/<RUN_FOLDER>/<time control>/<you>-vs-<opponent>_games.txt   every game
//   ccrltest/results/<RUN_FOLDER>/<time control>/rating.csv   the estimate after every game
//   ccrltest/results/<RUN_FOLDER>/<time control>/summary.csv  per opponent, and the estimate
// With RESUME on, starting the program again continues where it stopped (Ctrl+C is fine).
inline const std::string RUN_FOLDER = "";
inline constexpr bool RESUME = true;

// --- Where you would stand on the list -------------------------------------------------------
// A few points of the CCRL Blitz list (best versions only): rating -> place. Used to turn the
// estimate into a place on the list. Read on 2026-12-26 (the list had about 916 engines; #1 is
// Stockfish 19 at 3805). Update it now and then from https://computerchess.org.uk/ccrl/404/.
struct LadderPoint { int rating; int place; const char *engine; };
inline const std::vector<LadderPoint> CCRL_LADDER = {
    { 3805,   1, "Stockfish 19 64-bit 8CPU" },
    { 3036, 285, "FoxChess 1.2" },
    { 2996, 293, "Godel 7.0 64-bit" },
    { 2899, 319, "Daydreamer 2.0.0-pre2 64-bit" },
    { 2803, 344, "Octochess r5506 64-bit" },
    { 2698, 375, "Amira 1.82 64-bit" },
    { 2600, 406, "Alfil 13.1 64-bit" },
    { 2501, 450, "Green Light Chess 3.01.2.2" },
    { 2446, 464, "Eggnog 6 64-bit" },
    { 2399, 489, "Matacz 1.4" },
    { 2353, 510, "Dragon 4.6" },
    { 2300, 539, "AICE 0.99.2" },
    { 2290, 543, "chai 3.4.0 64-bit" },
    { 2250, 555, "Asterisk 0.6b" },
    { 2201, 572, "Napoleon 1.8 64-bit" },
    {  188, 916, "EasyPeasy 1.0" },
};

// --- Paths (set by CMake; no need to change) -------------------------------------------------
#ifdef CCRLTEST_RESULTS_DIR
inline const std::string RESULTS_DIR = CCRLTEST_RESULTS_DIR;
#else
inline const std::string RESULTS_DIR = "ccrltest/results";
#endif
#ifdef CCRLTEST_CURRENT_ENGINE
inline const std::string WORKING_ENGINE = CCRLTEST_CURRENT_ENGINE;   // ChessFish5UCI (ref "")
#else
inline const std::string WORKING_ENGINE = "";
#endif
#ifdef CCRLTEST_PROJECT_DIR
inline const std::string PROJECT_DIR = CCRLTEST_PROJECT_DIR;          // Git repo, versions/, scripts
#else
inline const std::string PROJECT_DIR = ".";
#endif

// --- Openings -------------------------------------------------------------------------------
// 8 half-moves each, chosen so that Stockfish scores them within +-0.7 pawns (balanced).
// Each opening is played twice against every opponent, colours swapped.
inline const std::vector<std::string> OPENINGS = {
    "b1c3 b8c6 d2d4 d7d5 c1g5 h7h6 g5f4 g7g5",
    "b1c3 e7e5 e2e4 b8c6 g1e2 f8c5 a2a3 d7d6",
    "b1c3 e7e5 e2e4 c7c5 f1c4 d7d6 a2a3 f8e7",
    "c2c3 e7e5 d2d4 e5e4 d1b3 b8c6 h2h4 d7d5",
    "c2c3 g8f6 a2a3 d7d6 g2g3 e7e6 g1f3 f8e7",
    "c2c3 g8f6 g1f3 a7a5 c3c4 c7c6 h2h3 d8c7",
    "c2c4 b8c6 d2d4 g8f6 e2e4 e7e5 d4d5 f8b4",
    "c2c4 c7c5 b2b3 b8c6 g2g3 e7e6 a2a3 f8e7",
    "c2c4 c7c5 e2e4 e7e5 b1c3 g8f6 g2g3 g7g6",
    "c2c4 c7c5 g2g3 g8f6 g1f3 g7g6 b1c3 f8g7",
    "c2c4 c7c6 b1c3 d7d5 g1f3 d5d4 c3a4 b7b5",
    "c2c4 d7d6 b1c3 c7c5 g2g3 c8d7 f1g2 d7c6",
    "c2c4 d7d6 d2d4 b8d7 g1f3 g7g6 b1c3 e7e5",
    "c2c4 d7d6 d2d4 g7g6 e2e4 c7c5 d4c5 d6c5",
    "c2c4 d7d6 d2d4 g7g6 g2g3 f8g7 h2h3 c7c5",
    "c2c4 d7d6 e2e3 f7f5 d2d4 g8f6 f1e2 e7e6",
    "c2c4 d7d6 g1f3 e7e5 b1c3 f8e7 g2g3 g8f6",
    "c2c4 e7e5 b1c3 c7c5 d2d3 g7g6 a1b1 a7a5",
    "c2c4 e7e5 d2d3 d7d6 e2e4 g8e7 f1e2 g7g6",
    "c2c4 e7e5 d2d3 f8b4 c1d2 d8e7 b1c3 a7a5",
    "c2c4 e7e5 e2e3 g8f6 f1e2 d7d5 c4d5 h7h6",
    "c2c4 e7e6 a2a3 c7c5 e2e3 f8e7 b1c3 d7d5",
    "c2c4 e7e6 b1c3 c7c5 g1f3 g8e7 e2e3 b8c6",
    "c2c4 e7e6 e2e4 b8c6 b1c3 e6e5 a2a3 g7g6",
    "c2c4 e7e6 g1f3 d7d5 c4d5 e6d5 d2d4 a7a6",
    "c2c4 e7e6 g2g3 f8e7 b2b3 c7c5 e2e3 g8f6",
    "c2c4 g8f6 a2a3 e7e6 g1f3 c7c6 b1c3 d7d5",
    "c2c4 g8f6 b1c3 d7d5 d2d4 e7e6 c1g5 f8e7",
    "c2c4 g8f6 g2g3 c7c6 g1f3 g7g6 f1g2 a7a5",
    "d2d4 c7c6 c2c4 e7e6 c1f4 d7d5 e2e3 h7h6",
    "d2d4 c7c6 c2c4 e7e6 g2g3 g8f6 b1c3 d7d5",
    "d2d4 c7c6 c2c4 g7g6 e2e3 a7a6 f1d3 d7d5",
    "d2d4 c7c6 e2e4 d7d5 b1c3 d5e4 c3e4 g8f6",
    "d2d4 d7d5 c2c3 b8d7 g1f3 e7e6 e2e3 g8f6",
    "d2d4 d7d5 c2c4 c7c6 c4d5 c6d5 c1f4 e7e6",
    "d2d4 d7d5 c2c4 d5c4 e2e4 e7e5 g1f3 e5d4",
    "d2d4 d7d5 g1f3 c8f5 c1f4 c7c6 e2e3 b8d7",
    "d2d4 d7d5 g1f3 e7e6 a2a3 c8d7 e2e3 a7a5",
    "d2d4 d7d6 h2h3 f7f5 c1f4 e7e6 g1f3 g8f6",
    "d2d4 e7e5 b1c3 d7d6 e2e4 c7c6 h2h4 d8b6",
    "d2d4 e7e5 b1c3 e5d4 d1d4 b8c6 d4c4 f8b4",
    "d2d4 e7e5 c2c3 d7d6 g2g3 e5d4 d1a4 d8d7",
    "d2d4 e7e5 c2c3 e5d4 c3d4 g8f6 c1g5 h7h6",
    "d2d4 e7e5 d4d5 g8f6 a2a3 d7d6 g2g3 c7c6",
    "d2d4 e7e6 e2e3 d7d5 g1f3 a7a6 c2c4 f8e7",
    "d2d4 g7g6 g1f3 g8f6 e2e3 e7e6 h2h3 d7d5",
    "d2d4 g8f6 c1f4 c7c5 d4c5 b8a6 e2e3 a6c5",
    "d2d4 g8f6 c1f4 d7d6 c2c4 b8d7 g1f3 g7g6",
    "d2d4 g8f6 c1g5 c7c5 c2c3 d8b6 d1c1 d7d6",
    "d2d4 g8f6 c1g5 d7d5 g5f6 e7f6 a2a3 g7g6",
    "e2e3 d7d5 d2d4 c7c6 c2c4 g8f6 c4d5 c6d5",
    "e2e3 d7d6 b1c3 b8d7 h2h3 a7a6 e3e4 c7c5",
    "e2e3 e7e5 d2d4 e5e4 c2c4 c7c6 g1e2 d7d5",
    "e2e3 e7e5 f1e2 b8c6 a2a3 d7d5 d2d4 c8e6",
    "e2e3 e7e5 h2h3 d7d5 d2d3 a7a6 b2b3 f8d6",
    "e2e3 e7e6 d2d4 h7h6 g1f3 g8f6 c2c4 b7b6",
    "e2e3 e7e6 f1e2 a7a6 b2b3 b7b6 e2f3 a8a7",
    "e2e3 e7e6 f1e2 c7c5 g1f3 b8c6 a2a3 g8f6",
    "e2e3 e7e6 g1f3 b7b6 f1e2 c7c5 e3e4 d7d5",
    "e2e3 g8f6 a2a3 d7d6 c2c4 a7a6 h2h3 c7c6",
    "e2e3 g8f6 b1c3 g7g6 a2a4 e7e5 e3e4 d7d5",
    "e2e3 g8f6 b2b3 d7d6 c1b2 c7c6 c2c4 c8f5",
    "e2e3 g8f6 h2h3 c7c5 a2a3 e7e6 b2b3 f8e7",
    "e2e4 b8c6 f1b5 g8f6 d2d3 e7e6 b5a4 a8b8",
    "e2e4 b8c6 g1f3 e7e5 f1b5 c6d4 b5c4 g8f6",
    "e2e4 c7c5 a2a3 b8c6 f1e2 a7a6 b2b4 e7e5",
    "e2e4 c7c5 c2c3 g8f6 e4e5 f6d5 d2d4 e7e6",
    "e2e4 c7c5 d2d4 c5d4 g1f3 e7e6 d1d2 b8c6",
    "e2e4 c7c6 c2c3 e7e5 d2d4 e5d4 g1f3 d4c3",
    "e2e4 c7c6 d2d4 h7h6 g1f3 d7d5 f1d3 d5e4",
    "e2e4 c7c6 g1f3 d7d5 e4d5 c6d5 b1c3 e7e6",
    "e2e4 d7d5 e4d5 d8d5 d2d4 c7c5 d4c5 d5c5",
    "e2e4 e7e5 b1c3 b8c6 f2f4 f8c5 g1f3 d7d6",
    "e2e4 e7e5 g1f3 d7d6 d2d4 b8c6 c1e3 g8f6",
    "e2e4 e7e6 d1e2 e6e5 d2d3 d7d6 g1f3 g7g6",
    "e2e4 e7e6 d2d4 h7h6 f1d3 d7d5 e4d5 e6d5",
    "e2e4 e7e6 g1f3 d7d5 d2d3 c7c5 c2c3 h7h6",
    "e2e4 g7g6 h2h3 e7e6 c2c3 d7d6 g2g3 e6e5",
    "g1f3 b8c6 e2e4 e7e5 b1c3 f8b4 d2d4 g8f6",
    "g1f3 c7c5 b1c3 g8f6 d2d4 d7d5 e2e3 c5d4",
    "g1f3 c7c5 c2c4 g8f6 b1c3 e7e6 a2a3 h7h6",
    "g1f3 c7c5 e2e3 b8c6 f1b5 d8c7 d2d3 b7b6",
    "g1f3 c7c6 c2c3 a7a6 h2h4 d7d5 h4h5 h7h6",
    "g1f3 c7c6 e2e3 d7d6 e3e4 e7e5 d2d4 d8c7",
    "g1f3 c7c6 e2e3 g7g6 f1e2 d7d5 e1g1 f8g7",
    "g1f3 c7c6 e2e3 g7g6 f1e2 g8f6 c2c4 a7a5",
    "g1f3 c7c6 e2e4 d7d5 e4e5 c8f5 b1c3 c6c5",
    "g1f3 c7c6 e2e4 d7d5 f1d3 b8d7 d1e2 a7a6",
    "g1f3 d7d5 a2a3 g7g6 a3a4 c7c5 e2e3 c8g4",
    "g1f3 d7d5 c2c4 d5c4 d1c2 b8c6 g2g3 c8e6",
    "g1f3 d7d5 e2e3 b8d7 d2d4 a7a6 f1e2 b7b6",
    "g1f3 d7d6 c2c4 c7c5 b1c3 e7e5 d2d3 g7g6",
    "g1f3 d7d6 d2d4 g7g6 h2h3 f8g7 d1d3 c7c5",
    "g1f3 d7d6 h2h3 c7c5 c2c4 g7g6 e2e3 g8f6",
    "g1f3 e7e6 c2c4 b7b6 g2g3 c8b7 e2e3 g8f6",
    "g1f3 e7e6 e2e4 c7c5 a2a4 b8c6 f1b5 g8e7",
    "g1f3 e7e6 g2g3 a7a5 b1c3 g8f6 e2e4 h7h6",
    "g1f3 e7e6 g2g3 f8e7 d2d3 h7h6 b1d2 a7a5",
    "g1f3 g8f6 c2c3 a7a5 e2e3 g7g6 f1e2 d7d6",
    "g1f3 g8f6 c2c4 c7c6 g2g3 e7e6 b2b3 f8e7",
    "g1f3 g8f6 d2d4 h7h6 g2g3 d7d5 f1g2 c8f5",
    "g1f3 g8f6 g2g3 d7d6 c2c4 g7g6 h2h3 c8e6",
    "g2g3 c7c5 c2c3 g8f6 d2d3 e7e5 g1f3 d8c7",
    "g2g3 c7c6 b2b3 d7d6 f1g2 g7g6 d2d4 d8a5",
    "g2g3 c7c6 c2c3 d7d5 d2d3 b8d7 f1g2 h7h6",
    "g2g3 c7c6 d2d4 g8f6 b1d2 d7d5 c2c3 c6c5",
    "g2g3 c7c6 f1g2 e7e6 e2e4 d7d5 e4e5 c6c5",
    "g2g3 d7d5 d2d4 c7c5 d4c5 g8f6 g1f3 e7e6",
    "g2g3 d7d5 d2d4 g7g6 g1f3 f8g7 a2a4 g8f6",
    "g2g3 d7d5 d2d4 g8f6 f1g2 e7e6 c2c4 f8b4",
    "g2g3 d7d5 f1g2 c7c6 d2d3 e7e5 g1f3 d8a5",
    "g2g3 d7d5 g1f3 g8f6 a2a3 g7g6 f3e5 f8g7",
    "g2g3 e7e5 c2c4 b8c6 d2d3 a7a5 g1f3 f8c5",
    "g2g3 e7e5 c2c4 g8f6 b1c3 c7c6 e2e4 f8e7",
    "g2g3 e7e5 d2d3 f8c5 f1g2 a7a5 c2c4 d7d6",
    "g2g3 e7e5 d2d3 f8e7 c2c4 d7d6 e2e4 h7h5",
    "g2g3 e7e5 f1g2 f8c5 d2d3 d7d5 a2a3 g8f6",
    "g2g3 g7g6 f1g2 c7c6 c2c3 h7h6 e2e4 a7a5",
    "g2g3 g8f6 d2d3 d7d6 g1f3 c7c6 f1g2 b8a6",
    "g2g3 g8f6 d2d4 c7c6 d1d3 e7e6 c2c4 b7b5"
};

} // namespace ccrltest
