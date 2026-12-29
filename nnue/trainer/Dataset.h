#pragma once
// NNUE phase 4d: the training data in memory.
// A TrainingPos holds a whole GameState (about 1.1 KB): 18.8 million of them would need about 21 GB. So every line
// is read ONCE (FromLine) and packed into 32 bytes; during training a packed position is unpacked again when needed
// (cheap: setting 12 bitboards). 18.8 million packed positions = about 600 MB.
//
// PackedPos: which squares are occupied (one bitboard), and for each occupied square, from a1 up, its piece number
// (0-11, the ZobristPiece order: white pawn .. white king, black pawn .. black king) in half a byte each.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>
#include "../../Zobrist.h"        // ZOBRIST_BITBOARD: piece number -> bitboard
#include "../datagen/Data.h"      // TrainingPos, FromLine

namespace nnue {

    struct PackedPos {
        uint64_t occupied;        // bit sq set = a piece on sq (a1 = bit 0)
        uint8_t pieces[16];       // piece numbers in square order, 2 per byte: low half first
        int16_t score;            // centipawns, White's view
        uint8_t result;           // 0 = Black won, 1 = draw, 2 = White won (= result * 2)
        uint8_t whiteToMove;      // 1 or 0
    };
    static_assert(sizeof(PackedPos) == 32, "PackedPos should be 32 bytes");

    // TrainingPos -> PackedPos.
    inline PackedPos Pack(const TrainingPos& p) {
        PackedPos k{};
        // 1. occupied = all 12 bitboards OR'ed together (p.st.bitboards.*ZOBRIST_BITBOARD[i])
        const Bitboards& bb = p.st.bitboards;
        k.occupied = bb.whitePawns | bb.whiteKnights | bb.whiteBishops | bb.whiteRooks | bb.whiteQueens | bb.whiteKing |
                     bb.blackPawns | bb.blackKnights | bb.blackBishops | bb.blackRooks | bb.blackQueens | bb.blackKing;
        // 2. walk the squares 0..63; for each occupied square find which of the 12 bitboards has it -> piece number,
        //    and store it as the n-th half byte: pieces[n / 2], low half (n even) or high half (n odd)
        int n = 0;                                              // how many pieces stored so far
        for (int sq = 0; sq < 64; ++sq) {
            if (!((k.occupied >> sq) & 1ULL)) continue;         // empty square
            if (n == 32) break;                                 // can't happen in a legal position (max 32 pieces)
            int piece = 0;
            while (piece < 12 && !(((bb.*ZOBRIST_BITBOARD[piece]) >> sq) & 1ULL)) ++piece;   // which bitboard has it
            k.pieces[n / 2] |= (uint8_t)(piece << ((n % 2) * 4));                       // low half, then high half
            ++n;
        }
        // 3. score (int -> int16: the data never goes beyond +-32767), result * 2, whiteToMove
        k.score = (int16_t)std::clamp(p.score, -32767, 32767); // safety net normally this is not needed
        k.result = (uint8_t)(p.result * 2.0f + 0.5f);           // 0 / 0.5 / 1 -> 0 / 1 / 2 (+0.5: round, not cut off)
        k.whiteToMove = p.st.whiteToMove ? 1 : 0;
        return k;
    }

    // PackedPos -> TrainingPos (only what the network and Target use: the pieces, side to move, score, result).
    inline TrainingPos Unpack(const PackedPos& k) {
        TrainingPos p;
        p.st = {};
        // The opposite of Pack: walk the occupied squares in the same order (a1 up), read the n-th half byte
        // (the piece number) and set that square's bit in that piece's bitboard.
        Bitboards& bb = p.st.bitboards;
        int n = 0;
        for (int sq = 0; sq < 64 && n < 32; ++sq) {
            if (!((k.occupied >> sq) & 1ULL)) continue;               // empty square
            const int piece = (k.pieces[n / 2] >> ((n % 2) * 4)) & 0xF;   // low half, then high half
            if (piece < 12) bb.*ZOBRIST_BITBOARD[piece] |= 1ULL << sq;    // (12-15 can't come from Pack)
            ++n;
        }
        p.st.whiteToMove = k.whiteToMove != 0;
        p.score = k.score;
        p.result = k.result / 2.0f;                                  // 0 / 1 / 2 -> 0 / 0.5 / 1
        return p;
    }

    struct Dataset {
        std::vector<PackedPos> train;        // what the network learns from
        std::vector<PackedPos> validation;   // held back: never trained on, only to check the network on new positions
    };

    // Reads every line of every file (FromLine), packs it, shuffles everything with `seed`, then moves
    // `validationShare` (e.g. 0.01 = 1%) of it into data.validation. Lines FromLine refuses are skipped and counted
    // in `badLines`. Returns false if a file can't be opened.
    inline bool LoadDataset(const std::vector<std::string>& files, double validationShare, uint32_t seed,
                            Dataset& data, long long& badLines) {
        data.train.clear();
        data.validation.clear();
        badLines = 0;

        // Room for everything at once (a line is about 60 bytes): without this the vector would grow step by step,
        // and while it moves to a bigger block it briefly needs old + new memory (up to about twice 600 MB).
        std::uintmax_t totalBytes = 0;
        for (const std::string& file : files) {
            std::error_code ec;
            const std::uintmax_t size = std::filesystem::file_size(file, ec);
            if (!ec) totalBytes += size;
        }
        data.train.reserve((std::size_t)(totalBytes / 55 + 1000));

        // 1. Every line of every file: read, pack, keep. Lines FromLine refuses are only counted.
        for (const std::string& file : files) {
            std::ifstream in(file);
            if (!in) return false;                      // missing or unreadable file
            std::string line;
            TrainingPos p;
            while (std::getline(in, line)) {
                if (FromLine(line, p)) data.train.push_back(Pack(p));
                else ++badLines;
            }
        }

        // 2. Shuffle: the lines of one game are next to each other in the files, and the validation positions
        //    must come from all games, not only the last ones.
        std::mt19937 rng(seed);
        std::shuffle(data.train.begin(), data.train.end(), rng);

        // 3. The last `validationShare` part becomes the validation set.
        const std::size_t count = (std::size_t)(data.train.size() * validationShare);
        data.validation.assign(data.train.end() - (std::ptrdiff_t)count, data.train.end());
        data.train.resize(data.train.size() - count);
        return true;
    }

} // namespace nnue
