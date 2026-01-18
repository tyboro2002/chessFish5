#include "generate_bishop_magics.h"
#include <cstdint>
#include <random>
#include <iostream>
#include <fstream>
#include <vector>

static const int BISHOP_DIRS[4] = {9,7,-7,-9};

uint64_t random_u64(std::mt19937_64 &rng) {
    return rng();
}

// Helper: generate sliding mask (excluding edge squares)
static uint64_t SlidingMask(uint8_t sq, const int *dirs, int dirCount) {
    uint64_t mask = 0ULL;
    for (int d = 0; d < dirCount; ++d) {
        int dir = dirs[d];
        int s = sq;
        while (true) {
            int next = s + dir;
            if (next < 0 || next >= 64) break;
            int fileS = s & 7;
            int fileNext = next & 7;
            if (fileNext != fileS + 1 && fileNext != fileS - 1) break;
            int rankNext = next >> 3;
            // stop before edge squares (do not include edge squares in mask)
            if (fileNext == 0 || fileNext == 7 || rankNext == 0 || rankNext == 7) break;
            mask |= (1ULL << next);
            s = next;
        }
    }
    return mask;
}

// Helper: sliding attacks considering occupancy (ray generation)
static uint64_t SlidingAttacksOnTheFly(uint8_t sq, uint64_t occ, const int *dirs, int dirCount) {
    uint64_t attacks = 0ULL;
    for (int d = 0; d < dirCount; ++d) {
        int dir = dirs[d];
        int s = sq;
        while (true) {
            int next = s + dir;
            if (next < 0 || next >= 64) break;
            int fileS = s & 7;
            int fileNext = next & 7;
            if (fileNext != fileS + 1 && fileNext != fileS - 1) break;
            attacks |= (1ULL << next);
            if (occ & (1ULL << next)) break;
            s = next;
        }
    }
    return attacks;
}

// Generate mask for bishop relevant bits (same as SlidingMask)
uint64_t bishop_mask(uint8_t sq) {
    return SlidingMask(sq, BISHOP_DIRS, 4);
}

uint64_t bishop_attacks_on_occ(uint8_t sq, uint64_t occ) {
    return SlidingAttacksOnTheFly(sq, occ, BISHOP_DIRS, 4);
}

// Build an occupancy subset from index bits
uint64_t set_occupancy(int index, int bitsCount, const std::vector<int> &bits) {
    uint64_t occ = 0ULL;
    for (int i = 0; i < bitsCount; ++i) {
        if (index & (1 << i)) occ |= (1ULL << bits[i]);
    }
    return occ;
}

void generate_bishop_magics() {
    std::mt19937_64 rng((unsigned)time(nullptr));

    std::vector<uint64_t> magics(64);
    std::vector<uint64_t> masks(64);
    std::vector<int> shifts(64);
    std::vector<std::vector<uint64_t>> attacks(64);

    for (uint8_t sq = 0; sq < 64; ++sq) {
        uint64_t mask = bishop_mask(sq);
        masks[sq] = mask;
        // collect bits
        std::vector<int> bits;
        for (int i = 0; i < 64; ++i) if (mask & (1ULL << i)) bits.push_back(i);
        int bitsCount = (int)bits.size();
        int occCount = 1 << bitsCount;
        std::vector<uint64_t> occAtt(occCount);
        for (int idx = 0; idx < occCount; ++idx) {
            uint64_t occ = set_occupancy(idx, bitsCount, bits);
            occAtt[idx] = bishop_attacks_on_occ(sq, occ);
        }

        // Find the highest shift that works
        int bestShift = 64 - bitsCount;
        uint64_t bestMagic = 0;
        std::vector<uint64_t> bestAttacks;
        bool found = false;
        int bestTableSize = 0;
        for (int shift = 64; shift >= 64 - bitsCount; --shift) {
            int tableSize = 1 << (64 - shift);
            std::vector<uint64_t> used(tableSize, 0ULL);
            for (int trial = 0; trial < 1000000; ++trial) {
                uint64_t candidate = random_u64(rng) & random_u64(rng) & random_u64(rng);
                std::fill(used.begin(), used.end(), 0ULL);
                bool ok = true;
                for (int idx = 0; idx < occCount; ++idx) {
                    uint64_t occ = set_occupancy(idx, bitsCount, bits);
                    uint64_t index = (occ * candidate) >> shift;
                    if (index >= (uint64_t)tableSize) { ok = false; break; }
                    if (used[index] == 0ULL) used[index] = occAtt[idx];
                    else if (used[index] != occAtt[idx]) { ok = false; break; }
                }
                if (ok) {
                    bestShift = shift;
                    bestMagic = candidate;
                    bestAttacks = used;
                    bestTableSize = tableSize;
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
        if (!found) {
            std::cerr << "Failed to find magic for square " << sq << "\n";
            magics[sq] = 0ULL;
            attacks[sq] = std::vector<uint64_t>();
            shifts[sq] = 64 - bitsCount;
        } else {
            std::cerr << "Found magic for " << sq << " shift=" << bestShift << "\n";
            magics[sq] = bestMagic;
            attacks[sq] = bestAttacks;
            shifts[sq] = bestShift;
        }
    }

    // Validation function
    auto validate_bishop_magics = [&](const std::vector<uint64_t>& magics,
                                      const std::vector<uint64_t>& masks,
                                      const std::vector<int>& shifts,
                                      const std::vector<std::vector<uint64_t>>& attacks) {
        bool all_ok = true;
        for (uint8_t sq = 0; sq < 64; ++sq) {
            uint64_t mask = masks[sq];
            std::vector<int> bits;
            for (int i = 0; i < 64; ++i) if (mask & (1ULL << i)) bits.push_back(i);
            int bitsCount = (int)bits.size();
            int occCount = 1 << bitsCount;
            int tableSize = 1 << (64 - shifts[sq]);
            for (int idx = 0; idx < occCount; ++idx) {
                uint64_t occ = set_occupancy(idx, bitsCount, bits);
                uint64_t index = (occ * magics[sq]) >> shifts[sq];
                if (index >= (uint64_t)tableSize || index >= attacks[sq].size()) {
                    std::cerr << "Validation error: index out of range for square " << sq << "\n";
                    all_ok = false;
                    continue;
                }
                uint64_t expected = bishop_attacks_on_occ(sq, occ);
                uint64_t actual = attacks[sq][index];
                if (expected != actual) {
                    std::cerr << "Validation error: square " << sq << " occ=" << occ << " expected=" << expected << " actual=" << actual << "\n";
                    all_ok = false;
                }
            }
        }
        if (all_ok) std::cerr << "Bishop magics validation PASSED.\n";
        else std::cerr << "Bishop magics validation FAILED.\n";
    };

    validate_bishop_magics(magics, masks, shifts, attacks);

    // Output a header file
    std::ofstream out("../move_generation/bishop_magics_generated.h");
    out << "#pragma once\n\n";
    out << "#include <cstdint>\n\n";
    out << "static const uint64_t BISHOP_MAGICS[64] = {\n";
    for (int i=0;i<64;i++) out << "0x" << std::hex << magics[i] << (i+1<64?",":"") << "\n";
    out << "};\n\n";
    out << std::dec;
    out << "static const uint64_t BISHOP_MASKS[64] = {\n";
    for (int i=0;i<64;i++) out << "0x" << std::hex << masks[i] << (i+1<64?",":"") << "\n";
    out << "};\n\n";
    out << std::dec;
    out << "static const int BISHOP_SHIFTS[64] = {\n";
    for (int i=0;i<64;i++) out << shifts[i] << (i+1<64?",":"") << "\n";
    out << "};\n\n";

    // write per-square attack tables flattened with offsets
    std::vector<int> offsets(64);
    int total = 0;
    for (int i=0;i<64;i++) { offsets[i] = total; total += (int)attacks[i].size(); }
    out << "static const int BISHOP_ATTACKS_OFFSETS[64] = {\n";
    for (int i=0;i<64;i++) out << offsets[i] << (i+1<64?",":"") << "\n";
    out << "};\n\n";
    out << "static const uint64_t BISHOP_ATTACKS_FLAT[] = {\n";
    for (int i=0;i<64;i++) {
        for (size_t j=0;j<attacks[i].size(); ++j) {
            out << "0x" << std::hex << attacks[i][j] << ( (i==63 && j+1==attacks[i].size())?"":",") << "\n";
        }
    }
    out << "};\n";
    out.close();
    std::cerr << "Wrote bishop_magics_generated.h\n";
}
