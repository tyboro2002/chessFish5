// ChessFishTests: runs every test group without the GUI.
//   move generation: perft on the positions in tests/Moves.h, unique root moves, side flips, HasAnyLegalMove
//   Zobrist hash, special-move bookkeeping, game-end rules, FEN (tests/State.h)
//   evaluation symmetry (tests/Eval.h)
//   search sanity: mates, free queen, stalemate trap, legal moves (tests/Search.h)
//   transposition table (tests/TT.h); UCI and time management (tests/Uci.h)
// Exit code 0 = all passed, 1 = something failed, so it also works with ctest.
#include "Moves.h"
#include "State.h"
#include "Eval.h"
#include "Search.h"
#include "TT.h"
#include "Uci.h"
#include "Nnue.h"

int main() {
    struct Group { const char *name; bool (*run)(); };
    const Group groups[] = {
        { "move generation", RunGeneralMoveTests },
        { "Zobrist hash", RunZobristTests },
        { "special moves", RunSpecialMoveTests },
        { "game-end rules", RunGameEndTests },
        { "FEN", RunFenTests },
        { "evaluation symmetry", RunEvalSymmetryTests },
        { "search sanity", RunSearchTests },
        { "transposition table", RunTTTests },
        { "UCI", RunUciTests },
        { "time management", RunTimeTests },
        { "NNUE features", RunNnueFeatureTests },
        { "NNUE forward", RunNnueForwardTests },
        { "NNUE data", RunNnueDataTests },
        { "NNUE trainer", RunNnueTrainerTests },
        { "NNUE engine", RunNnueEngineTests },
    };
    int failed = 0;
    std::vector<std::string> failedNames;
    for (const Group &g : groups) {
        std::cout << "\n=== " << g.name << " ===\n";
        if (!g.run()) { ++failed; failedNames.push_back(g.name); }
    }
    std::cout << "\n";
    if (!failed) { std::cout << "ChessFishTests: all " << std::size(groups) << " groups passed\n"; return 0; }
    std::cout << "ChessFishTests: " << failed << " of " << std::size(groups) << " groups FAILED:";
    for (const auto &n : failedNames) std::cout << " " << n << ";";
    std::cout << "\n";
    return 1;
}
