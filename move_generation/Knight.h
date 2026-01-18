#pragma once

// Knight attack generation using 64-bit bitboards.
// Provides functions to get knight attack mask for a square or for all knights in a bitboard.

#include <cstdint>
#include <array>

static constexpr uint64_t FILE_A = 0x0101010101010101ULL;
static constexpr uint64_t FILE_B = 0x0202020202020202ULL;
static constexpr uint64_t FILE_G = 0x4040404040404040ULL;
static constexpr uint64_t FILE_H = 0x8080808080808080ULL;

constexpr uint64_t computeKnightAttacks(uint8_t sq) {
	uint64_t bb = 1ULL << sq;
	uint64_t attacks = 0ULL;
	attacks |= (bb << 6) & ~(FILE_H | FILE_G);
	attacks |= (bb >> 10) & ~(FILE_H | FILE_G);
	attacks |= (bb << 10) & ~(FILE_A | FILE_B);
	attacks |= (bb >> 6) & ~(FILE_A | FILE_B);
	attacks |= (bb << 15) & ~FILE_H;
	attacks |= (bb >> 17) & ~FILE_H;
	attacks |= (bb << 17) & ~FILE_A;
	attacks |= (bb >> 15) & ~FILE_A;
	return attacks;
}

static constexpr std::array<uint64_t, 64> KNIGHT_ATTACKS = []() constexpr {
	std::array<uint64_t,64> a{};
	for (int i = 0; i < 64; ++i) a[i] = computeKnightAttacks(i);
	return a;
}();

inline uint64_t KnightAttacks(uint8_t sq) {
	return KNIGHT_ATTACKS[sq & 63];
}

