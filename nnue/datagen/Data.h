#pragma once
// NNUE phase 3a: one training example and its line in a data file.
// File format: plain text, one position per line:
//   <fen> | <score> | <result>
//   e.g.  rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1 | 25 | 0.5
// Both numbers are from WHITE's view, so a line means the same whoever is to move:
//   score  = search score in centipawns (+ = good for White)
//   result = how the game ended: 1 = White won, 0.5 = draw, 0 = Black won
#include <stdexcept>
#include <string>
#include "../../Board.h"
#include "../../Fen.h"

namespace nnue {

    struct TrainingPos {
        GameState st;
        int score = 0;        // centipawns, White's view
        float result = 0.5f;  // 1 / 0.5 / 0, White's view
    };

    inline std::string FormatResult(float x) {
        if (x == 0.0f) return "0";
        if (x == 0.5f) return "0.5";
        return "1";
    }

    // The text line for one example (no '\n' at the end).
    inline std::string ToLine(const TrainingPos& p) {
        return ToFen(p.st) + " | " + std::to_string(p.score) + " | " + FormatResult(p.result);
    }

    // Reads one line back. Returns false (and leaves `out` alone) if the line is not valid:
    // not exactly two '|', a number part that is not a number, or a result other than 0, 0.5, 1.
    inline bool FromLine(const std::string& line, TrainingPos& out) {
        // 1. find the two '|' (std::string::find); missing -> false
        const std::size_t p1 = line.find('|');
        if (p1 == std::string::npos) return false;

        const std::size_t p2 = line.find('|', p1 + 1);
        if (p2 == std::string::npos) return false;
        if (line.find('|', p2 + 1) != std::string::npos) return false;   // more than two '|'
        // 2. cut the line in 3 parts (substr), FromFen(part 1)
        std::string fen = line.substr(0, p1);
        std::string score = line.substr(p1 + 1, p2 - p1 - 1);
        std::string result = line.substr(p2 + 1);
        const GameState st = FromFen(fen);
        // 3. The two numbers. stoi/stof skip spaces at the start, read as far as the text looks like a
        //    number, and put in `used` how many characters they read. Anything after that except spaces
        //    (e.g. "25x") means the part was not a clean number. '\r' counts as a space: a file with
        //    Windows line endings, read with std::getline on Linux, ends every line with it.
        auto onlySpacesFrom = [](const std::string& s, std::size_t from) {
            return s.find_first_not_of(" \t\r", from) == std::string::npos;
        };
        int scoreValue = 0;
        float resultValue = 0.0f;
        try {
            std::size_t used = 0;
            scoreValue = std::stoi(score, &used);
            if (!onlySpacesFrom(score, used)) return false;
            resultValue = std::stof(result, &used);
            if (!onlySpacesFrom(result, used)) return false;
        } catch (const std::exception&) {   // no number at all (std::invalid_argument) or too big (std::out_of_range)
            return false;
        }

        // 4. Only the three possible game results. Comparing floats with != is safe here:
        //    0, 0.5 and 1 are stored exactly. ("nan" or "inf" also end up here and are refused.)
        if (resultValue != 0.0f && resultValue != 0.5f && resultValue != 1.0f) return false;

        // 5. only now write into `out`
        out.st = st;
        out.score = scoreValue;
        out.result = resultValue;
        return true;
    }

} // namespace nnue
