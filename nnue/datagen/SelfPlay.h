#pragma once
// NNUE phase 3b: play one self-play game and collect training examples from it.
// Not started yet: write Data.h (3a) and its test first.
#include <cstdint>
#include <cstdlib>
#include <random>
#include <vector>
#include "Data.h"
#include "../../engines/General.h"
#include "../../move_generation/General.h"
#include "../../moving/General.h"

namespace nnue {

    struct SelfPlaySettings {
        int depth = 8;            // fixed search depth for every move
        int randomPlies = 8;      // first moves played at random, so every game is different
        int maxPlies = 400;       // stop a game that goes on too long (counts as a draw)
    };

    // Is this position worth keeping? Quiet positions only: the score of a position in the middle of a
    // capture sequence or in check says little about the position itself, and the network only sees the pieces.
    // `st` = the position before the best move is played; bestFrom/bestTo = the move the search chose.
    inline bool KeepPosition(const GameState& st, int bestFrom, int bestTo, int scoreWhite) {
        const Bitboards& bb = st.bitboards;
        const bool white = st.whiteToMove;

        // 1. In check: the side to move must answer the check, so the position isn't "quiet".
        if (IsInCheck(st, white)) return false;

        // 2. The best move is tactical: a capture, en passant or a promotion. Then the score depends on
        //    the exchange that is going on, not on what the position is worth when things are calm.
        const uint64_t theirPieces = white
            ? (bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing)
            : (bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing);
        const uint64_t ourPawns = white ? bb.whitePawns : bb.blackPawns;
        const bool pawnMove = (ourPawns >> bestFrom) & 1ULL;
        if ((theirPieces >> bestTo) & 1ULL) return false;                                  // normal capture
        if (pawnMove && st.enPassantSquare && bestTo == st.enPassantSquare - 1) return false; // en passant
        if (pawnMove && (bestTo >= 56 || bestTo < 8)) return false;                         // promotion

        // 3. A mate score ("mate in 5") is not a centipawn value: as a label it would only confuse the network.
        if (std::abs(scoreWhite) > MATE_THRESHOLD) return false;

        // 4. The position already occurred before in this game: the search may have scored it as a draw
        //    because of the repetition, which the network can't see (it only sees the pieces).
        if (IsRepetitionInSearch(st)) return false;

        return true;
    }

    // The score of the last finished depth of the last search, from the side to move's view.
    // g_searchInfoCallback is a plain function pointer (a lambda without captures), so the score
    // comes back through these two variables. One search at a time per program, like the search itself.
    inline int g_selfPlayScore = 0;
    inline bool g_selfPlayHaveScore = false;

    // Plays one game from the start position and appends its kept positions to `out`.
    // Returns how the game ended (for statistics).
    inline EndGameResult PlaySelfPlayGame(const SelfPlaySettings& set, std::mt19937& rng,
                                          std::vector<TrainingPos>& out) {
        // 1. st = StartPosition(); remember where this game's positions start in `out`
        GameState st = StartPosition();
        const std::size_t firstOfGame = out.size();   // this game's positions will be out[firstOfGame ...]
        // 2. Random opening: play set.randomPlies random legal moves, so every game starts differently
        //    (the search itself always picks the same move in the same position). These positions are
        //    not recorded. If the random moves already end the game (a quick mate or stalemate, very rare),
        //    start again from the start position with new random moves.
        std::vector<std::pair<int, int>> moves;
        while (true) {
            st = StartPosition();
            bool over = false;
            for (int ply = 0; ply < set.randomPlies; ++ply) {
                GenerateAllMoves(st, moves);               // all legal moves of the side to move
                if (moves.empty()) { over = true; break; } // mate or stalemate: no move to play
                std::uniform_int_distribution<std::size_t> pick(0, moves.size() - 1);   // every move equally likely
                const auto mv = moves[pick(rng)];
                MovePiece(st, mv.first, mv.second);
            }
            if (!over && GetEndGameResult(st) == EndGameResult::Ongoing) break;   // a playable position: go on
        }
        // 3. Play the rest of the game with the normal search, one move per round: iterative deepening up to
        //    set.depth with all pruning and aspiration windows, the same search as in a real game (the UCI
        //    default, MinimaxIterative). Each position the search finds worth keeping goes into `out`.
        ClearTranspositionTable();                 // a fresh table per game: one game must not influence the next
        UseTranspositionTable(true);
        g_softLimitMs = -1;                        // no clock: always search to set.depth
        auto* const oldCallback = g_searchInfoCallback;   // put back at the end (the UCI code uses it too)
        g_searchInfoCallback = [](int /*depth*/, int score, std::pair<int, int> /*move*/) {
            g_selfPlayScore = score;               // called after every finished depth: the last call is the deepest
            g_selfPlayHaveScore = true;
        };
        int ply = 0;
        while (GetEndGameResult(st) == EndGameResult::Ongoing && ply < set.maxPlies) {
            g_selfPlayHaveScore = false;
            const auto mv = RunEngine(EngineType::MinimaxIterative, st, set.depth, 1 << 30);   // time: "unlimited"
            if (mv.first == -1) break;             // no move found (shouldn't happen in a game that is still going)
            if (g_selfPlayHaveScore) {
                const int scoreWhite = st.whiteToMove ? g_selfPlayScore : -g_selfPlayScore;   // side to move -> White
                if (KeepPosition(st, mv.first, mv.second, scoreWhite))
                    out.push_back({st, scoreWhite, 0.5f});   // the result is filled in when the game is over (step 4)
            }
            MovePiece(st, mv.first, mv.second);
            ++ply;
        }
        g_searchInfoCallback = oldCallback;
        // 4. The game result from White's view, written into every position this game added to `out`
        //    (out[firstOfGame] up to the end; positions of earlier games are left alone).
        //    Careful with the names: "BlackCheckmated" means Black lost, so White won.
        //    Everything else is a draw: stalemate, repetition, 50-move rule, too little material,
        //    and a game stopped at set.maxPlies (still "Ongoing").
        const EndGameResult end = GetEndGameResult(st);
        float resultWhite = 0.5f;
        if (end == EndGameResult::BlackCheckmated) resultWhite = 1.0f;
        else if (end == EndGameResult::WhiteCheckmated) resultWhite = 0.0f;
        for (std::size_t i = firstOfGame; i < out.size(); ++i)
            out[i].result = resultWhite;

        // 5. How the game ended, for statistics. "Ongoing" here means: stopped at set.maxPlies.
        return end;
    }

} // namespace nnue
