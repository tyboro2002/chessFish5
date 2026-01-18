#pragma once

#include <iostream>
#include <chrono>
#include <vector>
#include <fstream>
#include <unordered_map>
#include <limits>
#include "../move_generation/General.h"
#include "../engines/General.h"

// Function to time the generation of moves for each piece type
inline void run_Timing_Tests(int n = 50'000'000) {
    auto makeStartPosition = [](bool whiteToMove) {
        GameState s = {};
        s.bitboards.whitePawns = 0x000000000000FF00ULL;
        s.bitboards.whiteRooks = 0x0000000000000081ULL;
        s.bitboards.whiteKnights = 0x0000000000000042ULL;
        s.bitboards.whiteBishops = 0x0000000000000024ULL;
        s.bitboards.whiteQueens = 0x0000000000000008ULL;
        s.bitboards.whiteKing = 0x0000000000000010ULL;
        s.bitboards.blackPawns = 0x00FF000000000000ULL;
        s.bitboards.blackRooks = 0x8100000000000000ULL;
        s.bitboards.blackKnights = 0x4200000000000000ULL;
        s.bitboards.blackBishops = 0x2400000000000000ULL;
        s.bitboards.blackQueens = 0x0800000000000000ULL;
        s.bitboards.blackKing = 0x1000000000000000ULL;
        s.whiteToMove = whiteToMove;
        s.castlingRights = 0x0F;
        s.enPassantSquare = 0;
        s.halfmoveClock = 0;
        s.fullmoveNumber = 1;
        return s;
    };

    // Aggregator struct and map: key is "<FunctionBase>|<Color>"
    struct Agg {
        double sumTotal = 0.0;
        double sumMean = 0.0;
        int count = 0;
        double minVal = std::numeric_limits<double>::max();
        double maxVal = 0.0;
    };
    std::unordered_map<std::string, Agg> aggs;

    auto timeFunction = [&](const std::string& name, auto func, std::ofstream &csvFile, const std::string& color) {
        std::vector<double> timings;
        auto totalStart = std::chrono::high_resolution_clock::now(); // Start total timer
        for (int i = 0; i < n; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            func();
            auto end = std::chrono::high_resolution_clock::now();
            std::chrono::duration<double, std::milli> elapsed = end - start;
            timings.push_back(elapsed.count());
        }
        auto totalEnd = std::chrono::high_resolution_clock::now(); // End total timer
        std::chrono::duration<double, std::milli> totalElapsed = totalEnd - totalStart;

        double sum = 0.0;
        double minTime = *std::min_element(timings.begin(), timings.end());
        double maxTime = *std::max_element(timings.begin(), timings.end());
        for (double t : timings) sum += t;
        double meanTime = sum / timings.size();

        std::cout << name << " (" << color << ") - Mean: " << meanTime << " ms, Min: " << minTime << " ms, Max: " << maxTime << " ms ";
        std::cout << name << " (" << color << ") - Total time: " << totalElapsed.count() << " ms\n";

        // Write results to per-call CSV
        csvFile << name << "," << color << "," << meanTime << "," << minTime << "," << maxTime << "," << totalElapsed.count() << "\n";

        // Aggregate into aggs: use base name (strip common suffixes like " for square N", " from X to Y",
        // and also remove embedded color words such as " by White" / " for Black" that may be present in 'name')
        std::string base = name;
        const std::string marker = " for square ";
        size_t pos = base.find(marker);
        if (pos != std::string::npos) {
            base = base.substr(0, pos);
        } else {
            // handle "MovePiece from <sq> to <sq>" and similar patterns that should aggregate under a single base
            const std::string fromMarker = " from ";
            size_t posFrom = base.find(fromMarker);
            if (posFrom != std::string::npos) {
                base = base.substr(0, posFrom);
            }
        }

        // Remove any embedded color keywords like " by <Color>" or " for <Color>" so e.g.
        // "IsSquareAttacked by White" -> "IsSquareAttacked"
        std::string colorBy = std::string(" by ") + color;
        size_t posColorBy = base.find(colorBy);
        if (posColorBy != std::string::npos) {
            base = base.substr(0, posColorBy);
        }
        std::string colorFor = std::string(" for ") + color;
        size_t posColorFor = base.find(colorFor);
        if (posColorFor != std::string::npos) {
            base = base.substr(0, posColorFor);
        }

        // trim trailing spaces (if any)
        while (!base.empty() && base.back() == ' ') base.pop_back();

        std::string key = base + "|" + color;
        Agg &a = aggs[key];
        a.sumTotal += totalElapsed.count();
        a.sumMean += meanTime;
        a.count += 1;
        if (minTime < a.minVal) a.minVal = minTime;
        if (maxTime > a.maxVal) a.maxVal = maxTime;
    };

    std::ofstream csvFile("timing_results.csv");
    csvFile << "Function,Color,Mean (ms),Min (ms),Max (ms),Total (ms)\n";

    std::cout << "Running timing tests...\n";

    // Run tests for white to move
    GameState stateWhite = makeStartPosition(true);
    uint64_t occupancyWhite =
        stateWhite.bitboards.whitePawns | stateWhite.bitboards.whiteRooks |
        stateWhite.bitboards.whiteKnights | stateWhite.bitboards.whiteBishops |
        stateWhite.bitboards.whiteQueens | stateWhite.bitboards.whiteKing |
        stateWhite.bitboards.blackPawns | stateWhite.bitboards.blackRooks |
        stateWhite.bitboards.blackKnights | stateWhite.bitboards.blackBishops |
        stateWhite.bitboards.blackQueens | stateWhite.bitboards.blackKing;

    for (uint8_t sq = 0; sq < 64; ++sq) {
        timeFunction("PawnMoves for square " + std::to_string(sq), [&]() {
            PawnMoves(stateWhite, sq);
        }, csvFile, "White");

        timeFunction("KingAttacks for square " + std::to_string(sq), [&]() {
            KingAttacks(sq);
        }, csvFile, "White");

        timeFunction("KnightAttacks for square " + std::to_string(sq), [&]() {
            KnightAttacks(sq);
        }, csvFile, "White");

        timeFunction("BishopMovesMagic for square " + std::to_string(sq), [&]() {
            bishop_moves_magic(sq, occupancyWhite);
        }, csvFile, "White");

        timeFunction("RookMovesMagic for square " + std::to_string(sq), [&]() {
            rook_moves_magic(sq, occupancyWhite);
        }, csvFile, "White");

        timeFunction("IsSquareAttacked by White for square " + std::to_string(sq), [&]() {
            IsSquareAttacked(stateWhite, sq, true);
        }, csvFile, "White");

        timeFunction("GenerateMovesForSquare for square " + std::to_string(sq), [&]() {
            GenerateMovesForSquare(stateWhite, sq);
        }, csvFile, "White");

        // time MovePiece using a fresh copy of the state so the original isn't mutated.
        {
            int toSq = (sq + 1) % 64;
            timeFunction("MovePiece from " + std::to_string(sq) + " to " + std::to_string(toSq), [&]() {
                GameState tmp = stateWhite;
                MovePiece(tmp, sq, toSq);
            }, csvFile, "White");
        }
    }

    timeFunction("IsInCheck for White", [&]() {
        IsInCheck(stateWhite, true);
    }, csvFile, "White");

    timeFunction("HasAnyLegalMove for White", [&]() {
        HasAnyLegalMove(stateWhite);
    }, csvFile, "White");

    timeFunction("IsInsufficientMaterial for White", [&]() {
        IsInsufficientMaterial(stateWhite);
    }, csvFile, "White");

    timeFunction("IsThreefoldRepetition for White", [&]() {
        IsThreefoldRepetition(stateWhite);
    }, csvFile, "White");

    timeFunction("GetEndGameResult for White", [&]() {
        GetEndGameResult(stateWhite);
    }, csvFile, "White");

    // Run tests for black to move
    GameState stateBlack = makeStartPosition(false);
    uint64_t occupancyBlack =
        stateBlack.bitboards.whitePawns | stateBlack.bitboards.whiteRooks |
        stateBlack.bitboards.whiteKnights | stateBlack.bitboards.whiteBishops |
        stateBlack.bitboards.whiteQueens | stateBlack.bitboards.whiteKing |
        stateBlack.bitboards.blackPawns | stateBlack.bitboards.blackRooks |
        stateBlack.bitboards.blackKnights | stateBlack.bitboards.blackBishops |
        stateBlack.bitboards.blackQueens | stateBlack.bitboards.blackKing;

    for (uint8_t sq = 0; sq < 64; ++sq) {
        timeFunction("PawnMoves for square " + std::to_string(sq), [&]() {
            PawnMoves(stateBlack, sq);
        }, csvFile, "Black");

        timeFunction("KingAttacks for square " + std::to_string(sq), [&]() {
            KingAttacks(sq);
        }, csvFile, "Black");

        timeFunction("KnightAttacks for square " + std::to_string(sq), [&]() {
            KnightAttacks(sq);
        }, csvFile, "Black");

        timeFunction("BishopMovesMagic for square " + std::to_string(sq), [&]() {
            bishop_moves_magic(sq, occupancyBlack);
        }, csvFile, "Black");

        timeFunction("RookMovesMagic for square " + std::to_string(sq), [&]() {
            rook_moves_magic(sq, occupancyBlack);
        }, csvFile, "Black");

        timeFunction("IsSquareAttacked by Black for square " + std::to_string(sq), [&]() {
            IsSquareAttacked(stateBlack, sq, false);
        }, csvFile, "Black");

        timeFunction("GenerateMovesForSquare for square " + std::to_string(sq), [&]() {
            GenerateMovesForSquare(stateBlack, sq);
        }, csvFile, "Black");

        // time MovePiece using a fresh copy of the state so the original isn't mutated.
        {
            int toSq = (sq + 1) % 64;
            timeFunction("MovePiece from " + std::to_string(sq) + " to " + std::to_string(toSq), [&]() {
                GameState tmp = stateBlack;
                MovePiece(tmp, sq, toSq);
            }, csvFile, "Black");
        }
    }

    timeFunction("IsInCheck for Black", [&]() {
        IsInCheck(stateBlack, false);
    }, csvFile, "Black");

    timeFunction("HasAnyLegalMove for Black", [&]() {
        HasAnyLegalMove(stateBlack);
    }, csvFile, "Black");

    timeFunction("IsInsufficientMaterial for Black", [&]() {
        IsInsufficientMaterial(stateBlack);
    }, csvFile, "Black");

    timeFunction("IsThreefoldRepetition for Black", [&]() {
        IsThreefoldRepetition(stateBlack);
    }, csvFile, "Black");

    timeFunction("GetEndGameResult for Black", [&]() {
        GetEndGameResult(stateBlack);
    }, csvFile, "Black");

    csvFile.close();

    // Write aggregated summary CSV
    std::ofstream summaryFile("timing_summary.csv");
    summaryFile << "Function,Color,AvgMean(ms),Min(ms),Max(ms),SumTotal(ms),Count\n";
    for (const auto &p : aggs) {
        const std::string &key = p.first;
        const Agg &a = p.second;
        // split key back to base and color
        size_t sep = key.find('|');
        std::string func = (sep==std::string::npos) ? key : key.substr(0, sep);
        std::string color = (sep==std::string::npos) ? "" : key.substr(sep+1);
        double avgMean = (a.count > 0) ? (a.sumMean / a.count) : 0.0;
        summaryFile << func << "," << color << "," << avgMean << "," << a.minVal << "," << a.maxVal << "," << a.sumTotal << "," << a.count << "\n";
    }
    summaryFile.close();

    // Aggregate across colors (merge entries like "PawnMoves|White" and "PawnMoves|Black" into "PawnMoves")
    {
        std::unordered_map<std::string, Agg> aggsAllColors;
        for (const auto &p : aggs) {
            const std::string &key = p.first; // "Function|Color"
            const Agg &a = p.second;
            size_t sep = key.find('|');
            std::string func = (sep == std::string::npos) ? key : key.substr(0, sep);

            Agg &dst = aggsAllColors[func];
            dst.sumTotal += a.sumTotal;
            dst.sumMean += a.sumMean; // sum of means; will divide by total count later
            dst.count += a.count;
            if (a.minVal < dst.minVal) dst.minVal = a.minVal;
            if (a.maxVal > dst.maxVal) dst.maxVal = a.maxVal;
        }

        std::ofstream allColorsFile("timing_summary_allcolors.csv");
        allColorsFile << "Function,AvgMean(ms),Min(ms),Max(ms),SumTotal(ms),Count\n";
        for (const auto &p : aggsAllColors) {
            const std::string &func = p.first;
            const Agg &a = p.second;
            double avgMean = (a.count > 0) ? (a.sumMean / a.count) : 0.0;
            allColorsFile << func << "," << avgMean << "," << a.minVal << "," << a.maxVal << "," << a.sumTotal << "," << a.count << "\n";
        }
        allColorsFile.close();
    }

    std::cout << "Timing tests completed. Results saved to timing_results.csv, timing_summary.csv and timing_summary_allcolors.csv.\n";
}
