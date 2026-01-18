#pragma once
#include "rook_magics_generated.h"

inline uint64_t rook_moves_magic(uint8_t sq, uint64_t occupancy) {
    uint64_t occ = occupancy & ROOK_MASKS[sq];
    uint64_t index = (occ * ROOK_MAGICS[sq]) >> ROOK_SHIFTS[sq];
    return ROOK_ATTACKS_FLAT[ROOK_ATTACKS_OFFSETS[sq] + index];
}
