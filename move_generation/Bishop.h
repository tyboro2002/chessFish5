#pragma once
#include "bishop_magics_generated.h"

inline uint64_t bishop_moves_magic(uint8_t sq, uint64_t occupancy) {
	uint64_t occ = occupancy & BISHOP_MASKS[sq];
	uint64_t index = (occ * BISHOP_MAGICS[sq]) >> BISHOP_SHIFTS[sq];
	return BISHOP_ATTACKS_FLAT[BISHOP_ATTACKS_OFFSETS[sq] + index];
}
