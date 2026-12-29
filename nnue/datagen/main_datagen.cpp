// ChessFishDatagen (NNUE phase 3c): self-play games -> training data for the NNUE trainer.
//
//   ChessFishDatagen [games] [depth] [seed] [file]
//     games  number of games to play                 (default 1000)
//     depth  search depth per move                   (default 8)
//     seed   seed for the random opening moves       (default 1; the same seed gives the same games)
//     file   output file; a name without a folder goes into nnue/data/ of this project
//            (default nnue/data/datagen-d<depth>-s<seed>.txt)
//
// Every kept position becomes one line "<fen> | <score> | <result>" (see Data.h). The lines of a game are
// written as soon as the game is over, and the file is opened for APPENDING: a stopped run loses at most the
// game it was playing, and several runs can go into one file.
// One search at a time per program: to use more cores, start several programs, each with its OWN seed
// (the same seed plays the same games again) and preferably its own file.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "SelfPlay.h"

#ifndef DATAGEN_DATA_DIR
#define DATAGEN_DATA_DIR "nnue/data"
#endif

namespace {

    // A whole number from the command line, or `fallback` if the argument is missing; false if it is not a number > 0.
    bool ArgNumber(int argc, char **argv, int index, long long fallback, long long &value) {
        if (index >= argc) { value = fallback; return true; }
        try {
            std::size_t used = 0;
            value = std::stoll(argv[index], &used);
            return used == std::string(argv[index]).size() && value > 0;
        } catch (const std::exception &) {
            return false;
        }
    }

    std::string Duration(double seconds) {   // e.g. "1h 05m", "4m 10s", "12s"
        const long long s = (long long)seconds;
        char buf[32];
        if (s >= 3600) std::snprintf(buf, sizeof buf, "%lldh %02lldm", s / 3600, (s / 60) % 60);
        else if (s >= 60) std::snprintf(buf, sizeof buf, "%lldm %02llds", s / 60, s % 60);
        else std::snprintf(buf, sizeof buf, "%llds", s);
        return buf;
    }

} // namespace

int main(int argc, char **argv) {
    long long games = 0, depth = 0, seed = 0;
    if (argc > 5 || !ArgNumber(argc, argv, 1, 1000, games) || !ArgNumber(argc, argv, 2, 8, depth) ||
        !ArgNumber(argc, argv, 3, 1, seed) || depth > 64) {
        std::cerr << "usage: ChessFishDatagen [games] [depth] [seed] [file]\n"
                     "       games, depth (1-64) and seed are whole numbers > 0\n";
        return 2;
    }

    // Where the data goes: an argument with a folder is used as given, a bare name goes into nnue/data/.
    namespace fs = std::filesystem;
    fs::path file = argc > 4 ? fs::path(argv[4])
                             : fs::path("datagen-d" + std::to_string(depth) + "-s" + std::to_string(seed) + ".txt");
    if (!file.has_parent_path()) file = fs::path(DATAGEN_DATA_DIR) / file;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream outFile(file, std::ios::app | std::ios::binary);   // append; binary: always '\n' line endings
    if (!outFile) { std::cerr << "cannot open " << file.string() << " for writing\n"; return 1; }

    nnue::SelfPlaySettings set;
    set.depth = (int)depth;
    std::mt19937 rng((uint32_t)seed);
    std::cout << "ChessFishDatagen: " << games << " games, depth " << depth << ", seed " << seed
              << "\n  output: " << file.string() << " (appending)\n" << std::flush;

    std::vector<nnue::TrainingPos> positions;   // one game at a time (a GameState is about 1 KB)
    long long positionsTotal = 0, whiteWins = 0, draws = 0, blackWins = 0, stoppedAtMax = 0;
    const auto start = std::chrono::steady_clock::now();
    auto lastReport = start;

    for (long long g = 1; g <= games; ++g) {
        positions.clear();
        const EndGameResult end = nnue::PlaySelfPlayGame(set, rng, positions);
        for (const nnue::TrainingPos &p : positions) outFile << nnue::ToLine(p) << '\n';
        outFile.flush();                         // this game is safe on disk, even if the program is stopped now
        if (!outFile) { std::cerr << "\nwriting to " << file.string() << " failed (disk full?)\n"; return 1; }

        positionsTotal += (long long)positions.size();
        if (end == EndGameResult::BlackCheckmated) ++whiteWins;
        else if (end == EndGameResult::WhiteCheckmated) ++blackWins;
        else ++draws;
        if (end == EndGameResult::Ongoing) ++stoppedAtMax;

        // Progress: about every 10 seconds, and after the last game.
        const auto now = std::chrono::steady_clock::now();
        if (g == games || now - lastReport >= std::chrono::seconds(10)) {
            lastReport = now;
            const double secs = std::chrono::duration<double>(now - start).count();
            const double perSec = secs > 0 ? positionsTotal / secs : 0.0;
            const double left = secs / g * (games - g);
            std::cout << "  games " << g << "/" << games << "  positions " << positionsTotal
                      << " (" << (long long)perSec << "/s)  W/D/L " << whiteWins << "/" << draws << "/" << blackWins
                      << "  elapsed " << Duration(secs) << (g < games ? ", left about " + Duration(left) : std::string())
                      << "\n" << std::flush;
        }
    }
    std::cout << "done: " << positionsTotal << " positions from " << games << " games ("
              << (games ? positionsTotal / games : 0) << " per game";
    if (stoppedAtMax) std::cout << ", " << stoppedAtMax << " stopped at " << set.maxPlies << " plies";
    std::cout << ")\n";
    return 0;
}
