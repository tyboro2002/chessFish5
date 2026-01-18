#include <cstdint>
#include <iostream>
#include <vector>
#include "../move_generation/rook_magics_generated.h"

static const int ROOK_DIRS[4] = {8, -8, 1, -1};

static uint64_t SlidingAttacksOnTheFly(uint8_t sq, uint64_t occ) {
    uint64_t attacks = 0ULL;
    for (int d = 0; d < 4; ++d) {
        int dir = ROOK_DIRS[d];
        int s = sq;
        while (true) {
            int next = s + dir;
            if (next < 0 || next >= 64) break;
            int fileS = s & 7;
            int fileNext = next & 7;
            int rankS = s >> 3;
            int rankNext = next >> 3;
            if ((dir == 1 || dir == -1) && rankNext != rankS) break;
            attacks |= (1ULL << next);
            if (occ & (1ULL << next)) break;
            s = next;
        }
    }
    return attacks;
}

static uint64_t set_occupancy(int index, int bitsCount, const std::vector<int> &bits) {
    uint64_t occ = 0ULL;
    for (int i = 0; i < bitsCount; ++i) if (index & (1 << i)) occ |= (1ULL << bits[i]);
    return occ;
}

void run_rook_runtime_check() {
    bool ok = true;
    for (uint8_t sq = 0; sq < 64; ++sq) {
        uint64_t mask = ROOK_MASKS[sq];
        std::vector<int> bits;
        for (int i = 0; i < 64; ++i) if (mask & (1ULL << i)) bits.push_back(i);
        int bitsCount = (int)bits.size();
        int occCount = 1 << bitsCount;
        for (int idx = 0; idx < occCount; ++idx) {
            uint64_t occ = set_occupancy(idx, bitsCount, bits);
            uint64_t occ_full = occ; // occupancy restricted to mask
            uint64_t expected = SlidingAttacksOnTheFly(sq, occ_full);
            uint64_t occ_masked = occ_full & ROOK_MASKS[sq];
            uint64_t index = (occ_masked * ROOK_MAGICS[sq]) >> ROOK_SHIFTS[sq];
            int flatIndex = ROOK_ATTACKS_OFFSETS[sq] + index;
            size_t flatSize = sizeof(ROOK_ATTACKS_FLAT)/sizeof(ROOK_ATTACKS_FLAT[0]);
            if (flatIndex >= 0 && (size_t)flatIndex < flatSize) {
                uint64_t actual = ROOK_ATTACKS_FLAT[flatIndex];
                if (expected != actual) {
                    std::cerr << "Mismatch square=" << sq << " occ=0x" << std::hex << occ_full << std::dec
                              << " index=0x" << std::hex << index << std::dec
                              << " flatIndex=" << flatIndex
                              << " expected=0x" << std::hex << expected << " actual=0x" << actual << std::dec << "\n";
                    ok = false;
                }
            } else {
                std::cerr << "flatIndex out of range square=" << sq << " flatIndex=" << flatIndex << "\n";
                ok = false;
            }
        }
    }
    if (ok) std::cout << "Runtime rook lookup validation PASSED\n";
    else std::cout << "Runtime rook lookup validation FAILED\n";
}
