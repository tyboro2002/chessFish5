#include "generate_rook_magics.h"
#include <cstdint>
#include <random>
#include <iostream>
#include <fstream>
#include <vector>

static const int ROOK_DIRS[4] = {8, -8, 1, -1};

static uint64_t random_u64(std::mt19937_64 &rng) {
    return rng();
}

// Helper: generate sliding mask (excluding edge squares)
static uint64_t SlidingMask(uint8_t sq, const int * /*dirs*/, int /*dirCount*/) {
    // For rooks, the mask is all squares along rank/file excluding board edges
    uint64_t mask = 0ULL;
    int rank = sq >> 3;
    int file = sq & 7;
    // North (up): ranks rank+1 to 6 (exclude rank 7)
    for (int r = rank + 1; r <= 6; ++r) mask |= (1ULL << (r * 8 + file));
    // South (down): ranks rank-1 down to 1 (exclude rank 0)
    for (int r = rank - 1; r >= 1; --r) mask |= (1ULL << (r * 8 + file));
    // East (right): files file+1 to 6 (exclude file 7)
    for (int f = file + 1; f <= 6; ++f) mask |= (1ULL << (rank * 8 + f));
    // West (left): files file-1 down to 1 (exclude file 0)
    for (int f = file - 1; f >= 1; --f) mask |= (1ULL << (rank * 8 + f));
    return mask;
}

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
            int rankS = s >> 3;
            int rankNext = next >> 3;
            if ((dir == 1 || dir == -1) && rankNext != rankS) break;
            if ((dir == 8 || dir == -8) && (next < 0 || next >= 64)) break;
            attacks |= (1ULL << next);
            if (occ & (1ULL << next)) break;
            s = next;
        }
    }
    return attacks;
}

uint64_t rook_mask(uint8_t sq) {
    return SlidingMask(sq, ROOK_DIRS, 4);
}

uint64_t rook_attacks_on_occ(uint8_t sq, uint64_t occ) {
    return SlidingAttacksOnTheFly(sq, occ, ROOK_DIRS, 4);
}

static uint64_t set_occupancy(int index, int bitsCount, const std::vector<int> &bits) {
    uint64_t occ = 0ULL;
    for (int i = 0; i < bitsCount; ++i) {
        if (index & (1 << i)) occ |= (1ULL << bits[i]);
    }
    return occ;
}

void generate_rook_magics() {
    std::mt19937_64 rng((unsigned)time(nullptr));
    std::vector<uint64_t> magics(64);
    std::vector<uint64_t> masks(64);
    std::vector<int> shifts(64);
    std::vector<std::vector<uint64_t>> attacks(64);
    for (uint8_t sq = 0; sq < 64; ++sq) {
        uint64_t mask = rook_mask(sq);
        masks[sq] = mask;
        std::vector<int> bits;
        for (int i = 0; i < 64; ++i) if (mask & (1ULL << i)) bits.push_back(i);
        int bitsCount = (int)bits.size();
        int occCount = 1 << bitsCount;
        std::vector<uint64_t> occAtt(occCount);
        for (int idx = 0; idx < occCount; ++idx) {
            uint64_t occ = set_occupancy(idx, bitsCount, bits);
            occAtt[idx] = rook_attacks_on_occ(sq, occ);
        }
        int bestShift = 64 - bitsCount;
        uint64_t bestMagic = 0;
        std::vector<uint64_t> bestAttacks;
        bool found = false;
        int bestTableSize = 0;
        // Pin shift to 64 - bitsCount to ensure perfect mapping table size
        {
            int shift = 64 - bitsCount;
            int tableSize = 1 << bitsCount;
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
    // Output a header file
    std::ofstream out("../move_generation/rook_magics_generated.h");
    out << "#pragma once\n\n";
    out << "#include <cstdint>\n\n";
    out << "static const uint64_t ROOK_MAGICS[64] = {\n";
    for (int i=0;i<64;i++) out << "0x" << std::hex << magics[i] << (i+1<64?",":"") << "\n";
    out << "};\n\n";
    out << std::dec;
    out << "static const uint64_t ROOK_MASKS[64] = {\n";
    for (int i=0;i<64;i++) out << "0x" << std::hex << masks[i] << (i+1<64?",":"") << "\n";
    out << "};\n\n";
    out << std::dec;
    out << "static const int ROOK_SHIFTS[64] = {\n";
    for (int i=0;i<64;i++) out << shifts[i] << (i+1<64?",":"") << "\n";
    out << "};\n\n";
    std::vector<int> offsets(64);
    int total = 0;
    for (int i=0;i<64;i++) { offsets[i] = total; total += (int)attacks[i].size(); }
    out << "static const int ROOK_ATTACKS_OFFSETS[64] = {\n";
    for (int i=0;i<64;i++) out << offsets[i] << (i+1<64?",":"") << "\n";
    out << "};\n\n";
    out << "static const uint64_t ROOK_ATTACKS_FLAT[] = {\n";
    for (int i=0;i<64;i++) {
        for (size_t j=0;j<attacks[i].size(); ++j) {
            out << "0x" << std::hex << attacks[i][j] << ( (i==63 && j+1==attacks[i].size())?"":",") << "\n";
        }
    }
    out << "};\n";
    out.close();
    std::cerr << "Wrote rook_magics_generated.h\n";

    // Validation function
    auto validate_rook_magics = [&](const std::vector<uint64_t>& magics,
                                    const std::vector<uint64_t>& masks,
                                    const std::vector<int>& shifts,
                                    const std::vector<std::vector<uint64_t>>& attacks) {
        // Flatten attacks and build offsets
        std::vector<int> offsets(64);
        int total = 0;
        for (int i = 0; i < 64; ++i) {
            offsets[i] = total;
            total += (int)attacks[i].size();
        }
        std::vector<uint64_t> flat;
        for (int i = 0; i < 64; ++i) {
            for (size_t j = 0; j < attacks[i].size(); ++j) {
                flat.push_back(attacks[i][j]);
            }
        }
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
                int flatIndex = offsets[sq] + index;
                if (index >= (uint64_t)tableSize || flatIndex >= (int)flat.size()) {
                    std::cerr << "Validation error: index out of range for square " << sq << "\n";
                    all_ok = false;
                    continue;
                }
                uint64_t expected = rook_attacks_on_occ(sq, occ);
                uint64_t actual = flat[flatIndex];
                if (expected != actual) {
                        std::cerr << "Validation error: square " << sq << " occ=0x" << std::hex << occ << std::dec
                                  << " index=0x" << std::hex << index << std::dec
                                  << " flatIndex=" << flatIndex
                                  << " tableSize=" << tableSize
                                  << " expected=0x" << std::hex << expected << " actual=0x" << actual << std::dec << "\n";
                    all_ok = false;
                }
            }
        }
        if (all_ok) std::cerr << "Rook magics validation PASSED.\n";
        else std::cerr << "Rook magics validation FAILED.\n";
    };

    validate_rook_magics(magics, masks, shifts, attacks);
}
