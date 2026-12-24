#pragma once
// Positions from text: FEN strings and the standard start position, for everything that needs a
// GameState (UCI, tests, benchmarks). One parser, so all of them read positions the same way.
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>
#include "Board.h"
#include "move_generation/General.h"   // CASTLE_WHITE_K etc.

// The standard start position (white to move, all castling rights, no en passant)
inline GameState StartPosition() {
    GameState s = {};
    s.bitboards.whitePawns   = RANK_2;
    s.bitboards.whiteRooks   = SquareMask(SQ_A1) | SquareMask(SQ_H1);
    s.bitboards.whiteKnights = SquareMask(SQ_B1) | SquareMask(SQ_G1);
    s.bitboards.whiteBishops = SquareMask(SQ_C1) | SquareMask(SQ_F1);
    s.bitboards.whiteQueens  = SquareMask(SQ_D1);
    s.bitboards.whiteKing    = SquareMask(SQ_E1);
    s.bitboards.blackPawns   = RANK_7;
    s.bitboards.blackRooks   = SquareMask(SQ_A8) | SquareMask(SQ_H8);
    s.bitboards.blackKnights = SquareMask(SQ_B8) | SquareMask(SQ_G8);
    s.bitboards.blackBishops = SquareMask(SQ_C8) | SquareMask(SQ_F8);
    s.bitboards.blackQueens  = SquareMask(SQ_D8);
    s.bitboards.blackKing    = SquareMask(SQ_E8);
    s.whiteToMove = true;
    s.castlingRights = CASTLE_WHITE_K | CASTLE_WHITE_Q | CASTLE_BLACK_K | CASTLE_BLACK_Q;
    s.enPassantSquare = 0;
    s.halfmoveClock = 0;
    s.fullmoveNumber = 1;
    s.zobristHash = 0;
    return s;
}

// A square name like "e3" to its index (a1 = 0, h8 = 63)
inline int SquareFromName(const std::string &name, int idx = 0) {
    return (name[idx + 1] - '1') * 8 + (name[idx] - 'a');
}

// Build a GameState from the fields of a FEN: board, side, castling, en passant, halfmove clock,
// fullmove number. Missing fields get their usual defaults; no fields at all gives the start position.
inline GameState FromFen(const std::vector<std::string> &parts) {
    if (parts.empty()) return StartPosition();
    GameState s = {};
    auto &bb = s.bitboards;
    int rank = 7, file = 0;
    for (char c : parts[0]) {
        if (c == '/') { --rank; file = 0; continue; }
        if (c >= '1' && c <= '8') { file += c - '0'; continue; }
        if (rank < 0 || file > 7) break;
        uint64_t m = 1ULL << (rank * 8 + file);
        switch (c) {
            case 'P': bb.whitePawns |= m; break;   case 'p': bb.blackPawns |= m; break;
            case 'N': bb.whiteKnights |= m; break; case 'n': bb.blackKnights |= m; break;
            case 'B': bb.whiteBishops |= m; break; case 'b': bb.blackBishops |= m; break;
            case 'R': bb.whiteRooks |= m; break;   case 'r': bb.blackRooks |= m; break;
            case 'Q': bb.whiteQueens |= m; break;  case 'q': bb.blackQueens |= m; break;
            case 'K': bb.whiteKing |= m; break;    case 'k': bb.blackKing |= m; break;
        }
        ++file;
    }
    s.whiteToMove = (parts.size() < 2 || parts[1] != "b");
    if (parts.size() >= 3) {
        for (char c : parts[2]) {
            if (c == 'K') s.castlingRights |= CASTLE_WHITE_K;
            if (c == 'Q') s.castlingRights |= CASTLE_WHITE_Q;
            if (c == 'k') s.castlingRights |= CASTLE_BLACK_K;
            if (c == 'q') s.castlingRights |= CASTLE_BLACK_Q;
        }
    }
    if (parts.size() >= 4 && parts[3].size() == 2 && parts[3] != "-")
        s.enPassantSquare = (uint8_t)(SquareFromName(parts[3]) + 1); // 1-based, 0 = none
    try { if (parts.size() >= 5) s.halfmoveClock = (uint8_t)std::stoi(parts[4]); } catch (...) {}
    try { s.fullmoveNumber = (parts.size() >= 6) ? (uint16_t)std::stoi(parts[5]) : 1; } catch (...) { s.fullmoveNumber = 1; }
    return s;
}

// The same from one string: "r3k2r/p1ppqpb1/... w KQkq - 0 1"
inline GameState FromFen(const std::string &fen) {
    std::istringstream in(fen);
    std::vector<std::string> parts;
    std::string field;
    while (parts.size() < 6 && (in >> field)) parts.push_back(field);
    return FromFen(parts);
}

// The FEN of a position: the opposite of FromFen (board, side, castling, en passant, clocks)
inline std::string ToFen(const GameState &s) {
    const Bitboards &bb = s.bitboards;
    const std::pair<uint64_t, char> pieces[12] = {
        { bb.whitePawns, 'P' }, { bb.whiteKnights, 'N' }, { bb.whiteBishops, 'B' },
        { bb.whiteRooks, 'R' }, { bb.whiteQueens, 'Q' }, { bb.whiteKing, 'K' },
        { bb.blackPawns, 'p' }, { bb.blackKnights, 'n' }, { bb.blackBishops, 'b' },
        { bb.blackRooks, 'r' }, { bb.blackQueens, 'q' }, { bb.blackKing, 'k' } };
    std::string fen;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            const uint64_t m = 1ULL << (rank * 8 + file);
            char c = 0;
            for (const auto &p : pieces) if (p.first & m) { c = p.second; break; }
            if (!c) { ++empty; continue; }
            if (empty) { fen += char('0' + empty); empty = 0; }
            fen += c;
        }
        if (empty) fen += char('0' + empty);
        if (rank) fen += '/';
    }
    fen += s.whiteToMove ? " w " : " b ";
    std::string castling;
    if (s.castlingRights & CASTLE_WHITE_K) castling += 'K';
    if (s.castlingRights & CASTLE_WHITE_Q) castling += 'Q';
    if (s.castlingRights & CASTLE_BLACK_K) castling += 'k';
    if (s.castlingRights & CASTLE_BLACK_Q) castling += 'q';
    fen += castling.empty() ? "-" : castling;
    if (s.enPassantSquare) {
        const int ep = s.enPassantSquare - 1;
        fen += ' '; fen += char('a' + ep % 8); fen += char('1' + ep / 8);
    } else fen += " -";
    fen += ' ' + std::to_string(s.halfmoveClock) + ' ' + std::to_string(s.fullmoveNumber);
    return fen;
}
