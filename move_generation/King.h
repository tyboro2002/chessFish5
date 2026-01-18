#pragma once
#include <cstdint>
#include <array>

// Precompute king attack masks for all 64 squares at compile time.
static constexpr std::array<uint64_t, 64> KING_ATTACKS = []() constexpr {
	std::array<uint64_t,64> a{};
	for (int i = 0; i < 64; ++i) {
		int r = i >> 3;
		int f = i & 7;
		uint64_t attacks = 0ULL;
		for (int dr = -1; dr <= 1; ++dr) {
			for (int df = -1; df <= 1; ++df) {
				if (dr == 0 && df == 0) continue;
				int rr = r + dr;
				int ff = f + df;
				if (rr >= 0 && rr < 8 && ff >= 0 && ff < 8) {
					attacks |= (1ULL << (rr * 8 + ff));
				}
			}
		}
		a[i] = attacks;
	}
	return a;
}();

// Thin inline accessor (preserves original API)
inline uint64_t KingAttacks(uint8_t sq) {
	return KING_ATTACKS[sq & 63];
}
