#pragma once
// ============================================================================================
//  Compare test settings: edit this file, rebuild the ChessFishCompareTest target, run it.
//
//  Plays versions of your engine against each other (one against the rest, or everyone against
//  everyone) and tells you how many Elo each is stronger or weaker. Versions are Git tags,
//  branches or commits; the test builds them itself (see below). Run it under WSL/Linux.
// ============================================================================================
#include <string>
#include <vector>

namespace comparetest {

// --- Which versions play --------------------------------------------------------------------
// Every version is a Git reference: a tag (best: "v7", "pp-1"), a branch ("passed_pawn_bonus",
// "main") or a commit ("c817bcd"). Tags and commits are found from any branch you are on; a
// branch that only exists on GitHub is "origin/<name>".
//
// The test builds each version itself (into versions/chessfish-<name>) the first time, and again
// whenever its tag or branch points to a different commit. Only committed code can be built
// this way: commit (and tag) your change, then put the tag here.
//
// ref = ""  means the code as it is in your folder right now, uncommitted changes included
// (the ChessFish5UCI built together with this test). Handy for a quick check; for results you
// want to keep, use a tag, so the result file says exactly which code played.
struct Version {
    std::string name;   // short ID for output and file names, e.g. "pp". Changing it starts new
                        // result files, so keep it once games are played.
    std::string ref;    // tag, branch or commit; "" = current code in your folder
    std::string label = "";  // optional readable description shown in the viewer, e.g.
                        // "Passed pawn bonus". Safe to change any time. Empty = the commit message.
    std::string options = "";  // optional UCI options for this version, sent before every game,
                        // e.g. "IsolatedPawnPenalty=20" or "Depth=5; UseTT=false" (separate with ;).
                        // Lets one build play with different settings (a parameter sweep): give
                        // each setting its own name. Options an engine doesn't know are ignored.
};

// --- Which versions play which ---------------------------------------------------------------
//   Mode::Gauntlet   : the FIRST version plays each of the others.
//                      A, B, C, D  ->  A-B, A-C, A-D        (test one new version against older ones)
//   Mode::RoundRobin : every version plays every other one once (each match is both colours).
//                      A, B, C, D  ->  A-B, A-C, A-D, B-C, B-D, C-D
// With 3 or more versions the end of the run also shows a ranking: one Elo per version from all
// matches together (comparetest/viewer.html shows it too).
enum class Mode { Gauntlet, RoundRobin };
inline constexpr Mode MODE = Mode::RoundRobin;

//   { name, ref, label, options }   - label and options are optional: { "v7", "v7" } works too
inline const std::vector<Version> VERSIONS = {
    { "h256",  "",      "H=256 net on gen2+gen3+gen4", "EvalFile=/mnt/c/Users/tybov/source/repos/chessFish5/nnue/nets/h256-gen2-3-4-e20.nnue" },
    { "v16.1", "v16.1", "H=128 net on gen2+gen3+gen4" },
    //{ "gen2",   "v16", "v16 code + gen2 net",           "EvalFile=/mnt/c/Users/tybov/source/repos/chessFish5/nnue/nets/gen2-e20.nnue" },
    //{"v16.1", "v16.1", "NNUE gen4"},
    //{ "v16",    "v16", "NNUE gen1" },
    //{ "dev", "", "ASP" },   // the code in your folder right now
    //{ "v15", "v15", "Aspiration windows" },
    //{ "v14", "v14", "Pruning: log LMR, null move R=3+d/4, RFP, LMP, qsearch SEE" },
    //{ "v13", "v13", "Move ordering: history penalty, countermove, SEE" },
    //// { "v12", "v12", "Expect more moves" },    // only increases for games with a clock here its fixed movetime saving time in one doesnt help for another
    //// { "v11", "v11", "Time management + no depth cap" },    // only increases for games with a clock here its fixed movetime saving time in one doesnt help for another
    //{ "v10", "v10", "twofold repetition" },
    //{ "v9", "v9", "Speed: 2.5x faster search" },
    //{ "v8", "v8", "PVS + LMR" },
    //{ "pp", "passed_pawn_bonus", "Passed pawn bonus" },   // in a gauntlet: the one that plays all the others
    //{ "v7", "v7", "Speed: fast legality check" },
    //{ "v6", "v6", "PeSTO evaluation" },
    //{ "v5", "v5", "LMR (late move reductions)" },
    //{ "v4", "v4", "Null-move pruning" },
    //{ "v3", "v3", "Quiescence search" },
};

// --- How both sides play: time controls -----------------------------------------------------
// Both engines always get exactly the same settings. Every match is played at each time control
// in this list, in this order (put the shortest first). Each time control has its own subfolder
// in the results (e.g. results/<RUN_FOLDER>/100ms/), so games at different times are never mixed.
//   { 100 }            100 ms per move, iterative deepening (like Lichess play)
//   { 0, 5 }           fixed depth 5: the same games whether your PC is busy or not
//   { 1000, 0, 200 }   1 s per move, at most 200 games per match here (instead of GAMES)
// Cost: a game at 1000 ms takes about 10 times as long as at 100 ms. A gain often shrinks at
// longer times, so a change that only wins at 100 ms may not be worth keeping.
struct TimeControl {
    int moveTimeMs;     // time per move in ms; 0 = fixed depth
    int depth = 0;      // the fixed depth when moveTimeMs = 0
    int maxGames = 0;   // games per match at this time control; 0 = GAMES
};

inline const int TIME_CONTROL_GAMES = 500; // 1000;

inline const std::vector<TimeControl> TIME_CONTROLS = {
    { 100, 0, TIME_CONTROL_GAMES },   // 100 ms per move, at most TIME_CONTROL_GAMES games per match
    { 200, 0, TIME_CONTROL_GAMES },   // 200 ms per move, at most TIME_CONTROL_GAMES games per match
    // { 300 },
    // { 1000, 0, 200 },
};

// Which matches are played again at the next time control in the list:
//   Continue::All        every match
//   Continue::NotFailed  every match except those that FAILED at the time control before
//   Continue::Passed     only matches that PASSED at the time control before (saves the most time)
// "Passed" means the first version of the match was shown to be better (see SPRT below), so
// this needs USE_SPRT = true; without it every match is played again.
enum class Continue { All, NotFailed, Passed };
inline constexpr Continue CONTINUE_WITH = Continue::All;

// --- Games ----------------------------------------------------------------------------------
// Maximum number of games per match (use an even number: every opening is played twice,
// once with each colour). Rough precision (95%):  200 games ~ +-40 Elo,  800 games ~ +-20 Elo.
// A time control can set its own maximum (see TIME_CONTROLS above).
inline constexpr int GAMES = 400;

// Games played at the same time. Each game uses 2 engine processes, but only one thinks at a
// time, so this can be about the number of CPU cores. More than that makes timed games weaker
// and the results noisier. Fixed-depth games are not affected.
inline constexpr int CONCURRENCY = 4;

// A game that reaches this many half-moves is scored as a draw.
inline constexpr int MAX_PLIES = 400;

// Print every finished game (true) or only the running total every 10 games (false).
inline constexpr bool VERBOSE = true;

// --- Stop early when the answer is clear (SPRT) ------------------------------------------------
// Sequential test: after every game it checks whether the results already show, with the error
// rates below, that the version listed first in the match is
//   better by at least ELO1  ("PASSED")   or   not better than ELO0  ("FAILED"),
// and stops that match as soon as one is clear. Set USE_SPRT = false to always play all GAMES.
// Small improvements (+5 to +20 Elo) can need 1000+ games to be certain.
inline constexpr bool USE_SPRT = true;
inline constexpr double SPRT_ELO0 = 0.0;
inline constexpr double SPRT_ELO1 = 30.0; //10.0;
inline constexpr double SPRT_ALPHA = 0.05; // chance to call an equal version "better"
inline constexpr double SPRT_BETA = 0.05;  // chance to miss a real improvement of ELO1

// --- Output and resume -----------------------------------------------------------------------
// Subfolder of comparetest/results for this bench. Use a new name to keep a bench separate
// (e.g. "2026-12-22 pp vs old versions"), or the same name to continue and add to an earlier one.
// "" = the results folder itself. Load that folder's files into viewer.html to see the bench.
inline const std::string RUN_FOLDER = "v17 H256"; //"general_compares_64"; //"general_compares";

// Every game is written to
//   comparetest/results/<RUN_FOLDER>/<time control>/<name>@<commit>-vs-<name>@<commit>_games.txt
// and a summary line to ..._results.csv (<time control> is e.g. 100ms or depth5). Games played
// before time controls existed stay where they are and are continued there.
// With RESUME on, starting the program again continues where
// it stopped (Ctrl+C is fine). Different code gets a different commit and so a fresh file; to
// replay the same versions from scratch, delete the file. ("working" = ref "", whatever is in
// your folder: change the challenger's name when you change that code.)
inline constexpr bool RESUME = true;
#ifdef COMPARETEST_RESULTS_DIR
inline const std::string RESULTS_DIR = COMPARETEST_RESULTS_DIR;
#else
inline const std::string RESULTS_DIR = "";
#endif
#ifdef COMPARETEST_CURRENT_ENGINE
inline const std::string WORKING_ENGINE = COMPARETEST_CURRENT_ENGINE; // ChessFish5UCI built with this test (ref "")
#else
inline const std::string WORKING_ENGINE = "";
#endif
#ifdef COMPARETEST_PROJECT_DIR
inline const std::string PROJECT_DIR = COMPARETEST_PROJECT_DIR; // project folder: Git repo, versions/, build script
#else
inline const std::string PROJECT_DIR = "";
#endif

// --- Openings -------------------------------------------------------------------------------
// Start lines in UCI notation. Each is played twice (colours swapped), cycling through the list.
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
    "e2e4 e7e5 f2f4 e5f4 g1f3 g7g5",   // King's Gambit
    "e2e4 e7e5 g1f3 g8f6 f3e5 d7d6",   // Petrov
    "e2e4 c7c5 b1c3 b8c6 g2g3 g7g6",   // Closed Sicilian
    "e2e4 e7e5 g1f3 b8c6 d2d4 e5d4",   // Scotch
    "d2d4 g8f6 c2c4 c7c5 d4d5 e7e6",   // Benoni
    "d2d4 g8f6 c1g5 e7e6 e2e4 h7h6",   // Trompowsky
    "c2c4 c7c5 g1f3 g8f6 b1c3 b8c6",   // Symmetrical English
    "e2e4 c7c6 d2d4 d7d5 e4e5 c8f5",   // Caro-Kann Advance
    "d2d4 d7d5 c2c4 e7e6 g1f3 c7c6",   // Semi-Slav
    "e2e4 b7b6 d2d4 c8b7 f1d3 e7e6",   // Owen
};

} // namespace comparetest
