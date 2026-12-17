#pragma once

#include <unordered_map>
#include <vector>
#include "../Board.h"
#include "../moving/General.h"
#include "../Zobrist.h"
#include <initializer_list>

// Simple opening book: maps position hash to list of good moves with weights
struct BookMove {
    int from, to;
    int weight; // higher weight = more likely to be chosen
};

// Position key for opening book lookup (same Zobrist key the search uses)
inline uint64_t CreatePositionHash(const GameState &st) {
    return ComputeZobrist(st);
}

// Convert a square name like "e4" to a square index (a1 = 0, h8 = 63)
inline int BookSquare(const char *s) { return (s[1] - '1') * 8 + (s[0] - 'a'); }

struct BookEntryMove { const char *uci; int weight; };

// Initialize opening book. Lines and moves are written in UCI notation ("e2e4") so the
// square numbers can't be mistyped.
inline std::unordered_map<uint64_t, std::vector<BookMove>>& GetOpeningBook() {
    static std::unordered_map<uint64_t, std::vector<BookMove>> book;
    static bool initialized = false;

    if (!initialized) {
        auto addPosition = [&](std::initializer_list<const char*> line, std::initializer_list<BookEntryMove> replies) {
            GameState pos = {};
            pos.bitboards.whitePawns = 0x000000000000FF00ULL;
            pos.bitboards.whiteRooks = 0x0000000000000081ULL;
            pos.bitboards.whiteKnights = 0x0000000000000042ULL;
            pos.bitboards.whiteBishops = 0x0000000000000024ULL;
            pos.bitboards.whiteQueens = 0x0000000000000008ULL;
            pos.bitboards.whiteKing = 0x0000000000000010ULL;
            pos.bitboards.blackPawns = 0x00FF000000000000ULL;
            pos.bitboards.blackRooks = 0x8100000000000000ULL;
            pos.bitboards.blackKnights = 0x4200000000000000ULL;
            pos.bitboards.blackBishops = 0x2400000000000000ULL;
            pos.bitboards.blackQueens = 0x0800000000000000ULL;
            pos.bitboards.blackKing = 0x1000000000000000ULL;
            pos.whiteToMove = true;
            pos.castlingRights = 0x0F;
            pos.enPassantSquare = 0;
            pos.fullmoveNumber = 1;

            for (const char *mv : line) MovePiece(pos, BookSquare(mv), BookSquare(mv + 2));

            std::vector<BookMove> moves;
            for (const auto &r : replies) moves.push_back({BookSquare(r.uci), BookSquare(r.uci + 2), r.weight});
            book[CreatePositionHash(pos)] = moves;
        };

        // 1. White's first move
        addPosition({}, {
            {"e2e4", 200},  // King's Pawn
            {"d2d4", 200},  // Queen's Pawn
            {"g1f3", 120},  // Reti
            {"c2c4", 100},  // English
            {"b1c3", 30}    // Dunst
        });

        // 1.e4 - Black's replies
        addPosition({"e2e4"}, {
            {"e7e5", 150},  // Open Game
            {"c7c5", 150},  // Sicilian
            {"e7e6", 100},  // French
            {"c7c6", 100},  // Caro-Kann
            {"d7d5", 60},   // Scandinavian
            {"g8f6", 40}    // Alekhine
        });

        // 1.d4 - Black's replies
        addPosition({"d2d4"}, {
            {"d7d5", 150},  // Closed Game
            {"g8f6", 150},  // Indian Defences
            {"e7e6", 80},
            {"c7c5", 50},   // Benoni
            {"g7g6", 50}    // Modern
        });

        // 1.e4 e5
        addPosition({"e2e4", "e7e5"}, {
            {"g1f3", 200},  // King's Knight
            {"b1c3", 80},   // Vienna
            {"f1c4", 80},   // Bishop's Opening
            {"f2f4", 30}    // King's Gambit
        });

        // 1.e4 e5 2.Nf3
        addPosition({"e2e4", "e7e5", "g1f3"}, {
            {"b8c6", 200},  // main line
            {"g8f6", 100},  // Petrov
            {"d7d6", 60}    // Philidor
        });

        // 1.e4 e5 2.Nf3 Nc6
        addPosition({"e2e4", "e7e5", "g1f3", "b8c6"}, {
            {"f1b5", 150},  // Ruy Lopez
            {"f1c4", 150},  // Italian
            {"d2d4", 100},  // Scotch
            {"b1c3", 60}    // Four Knights
        });

        // 1.e4 e5 2.Nf3 Nc6 3.Bc4 (Italian)
        addPosition({"e2e4", "e7e5", "g1f3", "b8c6", "f1c4"}, {
            {"f8c5", 150},  // Giuoco Piano
            {"g8f6", 120}   // Two Knights
        });

        // 1.e4 e5 2.Nf3 Nc6 3.Bb5 (Ruy Lopez)
        addPosition({"e2e4", "e7e5", "g1f3", "b8c6", "f1b5"}, {
            {"a7a6", 150},  // Morphy Defence
            {"g8f6", 100}   // Berlin
        });

        // 1.e4 c5 (Sicilian)
        addPosition({"e2e4", "c7c5"}, {
            {"g1f3", 200},  // Open Sicilian
            {"b1c3", 100},  // Closed Sicilian
            {"c2c3", 60},   // Alapin
            {"f2f4", 30}    // Grand Prix
        });

        // 1.e4 c5 2.Nf3
        addPosition({"e2e4", "c7c5", "g1f3"}, {
            {"d7d6", 150},
            {"b8c6", 100},
            {"e7e6", 100}
        });

        // 1.e4 e6 (French)
        addPosition({"e2e4", "e7e6"}, {
            {"d2d4", 200},
            {"d2d3", 40}    // King's Indian Attack
        });

        // 1.e4 c6 (Caro-Kann)
        addPosition({"e2e4", "c7c6"}, {
            {"d2d4", 200},
            {"b1c3", 80},
            {"g1f3", 40}
        });

        // 1.d4 d5
        addPosition({"d2d4", "d7d5"}, {
            {"c2c4", 200},  // Queen's Gambit
            {"g1f3", 120},
            {"c1f4", 100},  // London
            {"e2e3", 60}    // Colle
        });

        // 1.d4 d5 2.c4 (Queen's Gambit)
        addPosition({"d2d4", "d7d5", "c2c4"}, {
            {"e7e6", 150},  // Declined
            {"c7c6", 120},  // Slav
            {"d5c4", 60}    // Accepted
        });

        // 1.d4 d5 2.c4 dxc4 (Queen's Gambit Accepted)
        addPosition({"d2d4", "d7d5", "c2c4", "d5c4"}, {
            {"g1f3", 150},
            {"e2e3", 120},
            {"e2e4", 100}
        });

        // 1.d4 Nf6
        addPosition({"d2d4", "g8f6"}, {
            {"c2c4", 200},
            {"g1f3", 120},
            {"c1f4", 80},   // London
            {"c1g5", 50}    // Trompowsky
        });

        // 1.d4 Nf6 2.c4
        addPosition({"d2d4", "g8f6", "c2c4"}, {
            {"e7e6", 150},  // Nimzo / Queen's Indian
            {"g7g6", 120},  // King's Indian / Grunfeld
            {"c7c5", 40}    // Benoni
        });

        initialized = true;
    }

    return book;
}
