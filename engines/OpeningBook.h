#pragma once

#include <unordered_map>
#include <vector>
#include "../Board.h"
#include "../moving/General.h"

// Simple opening book: maps position hash to list of good moves with weights
struct BookMove {
    int from, to;
    int weight; // higher weight = more likely to be chosen
};

// Create a simple position hash for opening book lookup
inline uint64_t CreatePositionHash(const GameState &st) {
    uint64_t hash = 0;
    const Bitboards &bb = st.bitboards;
    
    // Hash piece positions (simplified)
    hash ^= bb.whitePawns; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.whiteKnights; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.whiteBishops; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.whiteRooks; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.whiteQueens; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.whiteKing; hash = (hash << 1) | (hash >> 63);
    
    hash ^= bb.blackPawns; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.blackKnights; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.blackBishops; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.blackRooks; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.blackQueens; hash = (hash << 1) | (hash >> 63);
    hash ^= bb.blackKing; hash = (hash << 1) | (hash >> 63);
    
    // Include side to move
    if (st.whiteToMove) hash ^= 0x123456789ABCDEFULL;
    
    // Include castling rights
    hash ^= (uint64_t)st.castlingRights << 32;
    
    return hash;
}

// Initialize opening book with comprehensive opening moves
inline std::unordered_map<uint64_t, std::vector<BookMove>>& GetOpeningBook() {
    static std::unordered_map<uint64_t, std::vector<BookMove>> book;
    static bool initialized = false;
    
    if (!initialized) {
        // Helper to create and add positions
        auto addPosition = [&](const std::vector<std::pair<int,int>>& moves, const std::vector<BookMove>& bookMoves) {
            GameState pos = {};
            // Initialize starting position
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
            
            // Apply the sequence of moves
            for (const auto& move : moves) {
                MovePiece(pos, move.first, move.second);
            }
            
            uint64_t hash = CreatePositionHash(pos);
            book[hash] = bookMoves;
        };
        
        // Starting position - comprehensive opening repertoire
        addPosition({}, {
            {12, 28, 200},  // e2-e4 (King's Pawn)
            {11, 27, 200},  // d2-d4 (Queen's Pawn)
            {6, 21, 120},   // g1-f3 (Reti/King's Indian Attack)
            {1, 18, 100},   // b1-c3 (Van't Kruijs Opening)
            {12, 20, 80},   // e2-e3 (French Defense setup)
            {11, 19, 80},   // d2-d3 (King's Indian Attack)
            {10, 26, 60},   // c2-c4 (English Opening)
            {13, 29, 40},   // f2-f4 (King's Gambit/Dutch setup)
            {1, 16, 30},    // b1-a3 (Durkin Opening)
            {6, 23, 30}     // g1-h3 (Amar Opening)
        });
        
        // After 1.e4 - Black's responses
        addPosition({{12, 28}}, {
            {52, 36, 150},  // e7-e5 (King's Pawn Game)
            {51, 35, 120},  // d7-d5 (Scandinavian Defense)
            {50, 34, 100},  // c7-c5 (Sicilian Defense)
            {52, 44, 80},   // e7-e6 (French Defense)
            {50, 42, 80},   // c7-c6 (Caro-Kann Defense)
            {57, 42, 60},   // b7-b6 (Owen's Defense)
            {48, 40, 40},   // a7-a6 (St. George Defense)
            {62, 45, 100}   // g8-f6 (Alekhine's Defense)
        });
        
        // After 1.d4 - Black's responses  
        addPosition({{11, 27}}, {
            {51, 35, 150},  // d7-d5 (Queen's Gambit)
            {62, 45, 120},  // g8-f6 (Indian Defenses)
            {52, 36, 100},  // e7-e5 (Center Game)
            {50, 34, 80},   // c7-c5 (Benoni Defense)
            {52, 44, 80},   // e7-e6 (Queen's Pawn: Advance Variation)
            {54, 38, 60},   // g7-g6 (Modern Defense)
            {57, 42, 60}    // b7-b6 (Queen's Indian Defense)
        });
        
        // King's Pawn Game: 1.e4 e5
        addPosition({{12, 28}, {52, 36}}, {
            {6, 21, 150},   // Nf3 (King's Knight Opening)
            {5, 26, 120},   // Bc4 (Italian Game setup)
            {13, 29, 100},  // f4 (King's Gambit)
            {1, 18, 80},    // Nc3 (Vienna Game)
            {11, 27, 60},   // d3 (King's Indian Attack)
            {5, 32, 40}     // Be2 (Hungarian Opening)
        });
        
        // Sicilian Defense: 1.e4 c5
        addPosition({{12, 28}, {50, 34}}, {
            {6, 21, 200},   // Nf3 (Open Sicilian)
            {1, 18, 100},   // Nc3 (Closed Sicilian)
            {11, 27, 80},   // d3 (King's Indian Attack)
            {13, 29, 60},   // f4 (Grand Prix Attack)
            {5, 26, 40}     // Bc4 (Italian Attack)
        });
        
        // Queen's Gambit: 1.d4 d5
        addPosition({{11, 27}, {51, 35}}, {
            {10, 26, 150},  // c4 (Queen's Gambit)
            {6, 21, 120},   // Nf3 (Queen's Pawn Game)
            {1, 18, 100},   // Nc3 (Veresov Attack)
            {2, 17, 80},    // Bg5 (Trompowsky Attack)
            {12, 28, 60}    // e3 (Colle System)
        });
        
        // Indian Defense: 1.d4 Nf6
        addPosition({{11, 27}, {62, 45}}, {
            {10, 26, 150},  // c4 (English Opening/Indian systems)
            {6, 21, 120},   // Nf3 (Queen's Pawn: Krause Variation)
            {1, 18, 100},   // Nc3 (Jobava London)
            {2, 17, 80},    // Bg5 (Trompowsky Attack)
            {12, 28, 60}    // e3 (Torre Attack setup)
        });
        
        // Italian Game setup: 1.e4 e5 2.Nf3
        addPosition({{12, 28}, {52, 36}, {6, 21}}, {
            {57, 40, 150},  // Nc6 (main response)
            {62, 45, 120},  // Nf6 (Petrov Defense)
            {51, 35, 80},   // d6 (Philidor Defense)
            {54, 38, 60},   // g6 (Modern Defense)
            {13, 29, 40}    // f5 (Latvian Gambit)
        });
        
        // After 1.e4 e5 2.Nf3 Nc6
        addPosition({{12, 28}, {52, 36}, {6, 21}, {57, 40}}, {
            {5, 26, 150},   // Bc4 (Italian Game)
            {3, 31, 120},   // Bb5 (Spanish Opening/Ruy Lopez)
            {11, 27, 100},  // d4 (Scotch Game)
            {1, 18, 80},    // Nc3 (Four Knights Game)
            {5, 32, 60}     // Be2 (Hungarian Opening)
        });
        
        // Queen's Gambit Accepted: 1.d4 d5 2.c4 dxc4
        addPosition({{11, 27}, {51, 35}, {10, 26}, {35, 26}}, {
            {6, 21, 150},   // Nf3 (main line)
            {12, 28, 120},  // e3 (conservative)
            {12, 20, 100},  // e4 (Center Game)
            {1, 18, 80}     // Nc3 (development)
        });
        
        // French Defense: 1.e4 e6
        addPosition({{12, 28}, {52, 44}}, {
            {11, 27, 150},  // d4 (main line)
            {6, 21, 100},   // Nf3 (King's Indian Attack)
            {1, 18, 80},    // Nc3 (development)
            {11, 19, 60}    // d3 (King's Indian Attack)
        });
        
        // Caro-Kann Defense: 1.e4 c6
        addPosition({{12, 28}, {50, 42}}, {
            {11, 27, 150},  // d4 (main line)
            {6, 21, 100},   // Nf3 (development)
            {1, 18, 80},    // Nc3 (Two Knights)
            {13, 29, 60}    // f4 (fantasy variation)
        });
        
        initialized = true;
    }
    
    return book;
}
