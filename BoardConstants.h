#pragma once
// Board geometry, shared by move generation and evaluation: one place for every file, rank and square.
// Square numbering: 0 = a1, 1 = b1, ..., 7 = h1, 8 = a2, ..., 63 = h8 (file = sq & 7, rank = sq >> 3).
#include <cstdint>

// ---- Files: all 8 squares of one file ----
static constexpr uint64_t FILE_A = 0x0101010101010101ULL << 0;
static constexpr uint64_t FILE_B = 0x0101010101010101ULL << 1;
static constexpr uint64_t FILE_C = 0x0101010101010101ULL << 2;
static constexpr uint64_t FILE_D = 0x0101010101010101ULL << 3;
static constexpr uint64_t FILE_E = 0x0101010101010101ULL << 4;
static constexpr uint64_t FILE_F = 0x0101010101010101ULL << 5;
static constexpr uint64_t FILE_G = 0x0101010101010101ULL << 6;
static constexpr uint64_t FILE_H = 0x0101010101010101ULL << 7;

// ---- Ranks: all 8 squares of one rank ----
static constexpr uint64_t RANK_1 = 0xFFULL << 0;
static constexpr uint64_t RANK_2 = 0xFFULL << 8;
static constexpr uint64_t RANK_3 = 0xFFULL << 16;
static constexpr uint64_t RANK_4 = 0xFFULL << 24;
static constexpr uint64_t RANK_5 = 0xFFULL << 32;
static constexpr uint64_t RANK_6 = 0xFFULL << 40;
static constexpr uint64_t RANK_7 = 0xFFULL << 48;
static constexpr uint64_t RANK_8 = 0xFFULL << 56;

// ---- Squares: the index of each square (SQ_A1 = 0 ... SQ_H8 = 63) ----
// The SQ_ prefix keeps them apart from other names such as the GUI's function keys F1..F8.
enum Square : int {
    SQ_A1, SQ_B1, SQ_C1, SQ_D1, SQ_E1, SQ_F1, SQ_G1, SQ_H1,
    SQ_A2, SQ_B2, SQ_C2, SQ_D2, SQ_E2, SQ_F2, SQ_G2, SQ_H2,
    SQ_A3, SQ_B3, SQ_C3, SQ_D3, SQ_E3, SQ_F3, SQ_G3, SQ_H3,
    SQ_A4, SQ_B4, SQ_C4, SQ_D4, SQ_E4, SQ_F4, SQ_G4, SQ_H4,
    SQ_A5, SQ_B5, SQ_C5, SQ_D5, SQ_E5, SQ_F5, SQ_G5, SQ_H5,
    SQ_A6, SQ_B6, SQ_C6, SQ_D6, SQ_E6, SQ_F6, SQ_G6, SQ_H6,
    SQ_A7, SQ_B7, SQ_C7, SQ_D7, SQ_E7, SQ_F7, SQ_G7, SQ_H7,
    SQ_A8, SQ_B8, SQ_C8, SQ_D8, SQ_E8, SQ_F8, SQ_G8, SQ_H8,
};

// ---- Helpers ----
static constexpr uint64_t SquareMask(int sq) { return 1ULL << sq; }   // bitboard with only this square
static constexpr int FileOf(int sq) { return sq & 7; }                  // 0 = a ... 7 = h
static constexpr int RankOf(int sq) { return sq >> 3; }                 // 0 = rank 1 ... 7 = rank 8
static constexpr int MakeSquare(int file, int rank) { return rank * 8 + file; }

// Compile-time checks that the numbering is what the rest of the engine expects
static_assert(SQ_A1 == 0 && SQ_H1 == 7 && SQ_A8 == 56 && SQ_H8 == 63, "square numbering");
static_assert(FILE_H == 0x8080808080808080ULL && RANK_8 == 0xFF00000000000000ULL, "file/rank masks");
static_assert(SquareMask(SQ_E4) == (FILE_E & RANK_4), "square = file AND rank");
