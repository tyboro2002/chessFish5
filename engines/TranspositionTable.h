#pragma once

#include <cstdint>
#include <vector>
#include "../Zobrist.h"
#include <cstring>
#include <algorithm>
#include "../Board.h"

// Transposition table: a fixed-size array indexed by the position's Zobrist key.
enum TTFlag { TT_EXACT = 0, TT_LOWER = 1, TT_UPPER = 2 };
struct TTEntry {
	uint64_t key;   // full Zobrist key, to detect index collisions (0 = empty)
	int32_t value;
	int16_t depth;
	uint8_t flag;
	int8_t bestFrom;
	int16_t bestTo;
};

// Mate scores are MATE_SCORE + (remaining depth at the mated position). In the table they are
// stored as "plies until mate from this position" so they stay correct when the same position
// is reached at a different depth or in a later search.
static constexpr int MATE_SCORE = 1000000;
static constexpr int MATE_THRESHOLD = 900000;

static inline int TTValueToStore(int value, int depth) {
	if (value > MATE_THRESHOLD)  return MATE_SCORE - (depth - (value - MATE_SCORE));
	if (value < -MATE_THRESHOLD) return -(MATE_SCORE - (depth - (-value - MATE_SCORE)));
	return value;
}
static inline int TTValueFromStore(int stored, int depth) {
	if (stored > MATE_THRESHOLD)  return MATE_SCORE + depth - (MATE_SCORE - stored);
	if (stored < -MATE_THRESHOLD) return -(MATE_SCORE + depth - (MATE_SCORE + stored));
	return stored;
}

// Number of entries: always a power of two (the index is key & (TT_SIZE - 1)).
// Default 2^20 entries = 24 MB; the UCI option "Hash" changes it with SetHashMB().
static size_t TT_SIZE = size_t(1) << 20;
static constexpr int TT_DEFAULT_MB = 24;
static bool g_useTranspositionTable = false;

static std::vector<TTEntry> &TTTable() {
	static std::vector<TTEntry> table(TT_SIZE);
	return table;
}

// Resize the table to the largest power-of-two number of entries that fits in `mb` megabytes.
// The table starts empty afterwards. Returns the size actually used, in MB.
static double SetHashMB(int mb) {
	if (mb < 1) mb = 1;
	const size_t maxEntries = (size_t)mb * 1024 * 1024 / sizeof(TTEntry);
	size_t n = 1;
	while (n * 2 <= maxEntries) n *= 2;
	TT_SIZE = n;
	std::vector<TTEntry> &t = TTTable();       // (built at the new size if this is its first use)
	if (t.size() != n) {
		std::vector<TTEntry>().swap(t);        // free the old table first, so both never exist at once
		t.resize(n);
	}
	std::fill(t.begin(), t.end(), TTEntry{});  // starts empty
	return (double)n * sizeof(TTEntry) / (1024.0 * 1024.0);
}

static void UseTranspositionTable(bool on) { g_useTranspositionTable = on; }
static void ClearTranspositionTable() { std::fill(TTTable().begin(), TTTable().end(), TTEntry{}); }
static bool TTEnabled() { return g_useTranspositionTable; }

static uint64_t HashGameState(const GameState &st) { 
	if (st.positionHistory.empty()) {
		return ComputeZobrist(st);
	}
	else {
		return st.zobristHash; 
	}
}

// Probe the table. If an exact value is available or probe makes alpha>=beta, return true and set outValue.
// Otherwise, alpha/beta may be tightened and function returns false.
// bestFrom/bestTo (optional) receive the stored best move even when the depth is too shallow
// to use the value, so the search can try that move first.
static bool TTProbe(const GameState &st, int depth, int &alpha, int &beta, int &outValue,
                    int *bestFrom = nullptr, int *bestTo = nullptr) {
	if (!g_useTranspositionTable) return false;
	uint64_t key = HashGameState(st);
	const TTEntry &e = TTTable()[key & (TT_SIZE - 1)];
	if (e.key != key) return false;
	if (bestFrom) *bestFrom = e.bestFrom;
	if (bestTo) *bestTo = e.bestTo;
	if (e.depth < depth) return false;
	int value = TTValueFromStore(e.value, depth);
	if (e.flag == TT_EXACT) {
		outValue = value;
		return true;
	}
	if (e.flag == TT_LOWER) alpha = std::max(alpha, value);
	if (e.flag == TT_UPPER) beta = std::min(beta, value);
	if (alpha >= beta) {
		outValue = value;
		return true;
	}
	return false;
}

// Store an entry. A slot keeps a deeper result for the same position; otherwise it's replaced.
static void TTStore(const GameState &st, int depth, int value, int flag, int bestFrom = -1, int bestTo = -1) {
	if (!g_useTranspositionTable) return;
	uint64_t key = HashGameState(st);
	TTEntry &e = TTTable()[key & (TT_SIZE - 1)];
	if (e.key == key && e.depth > depth) return;
	e.key = key;
	e.depth = (int16_t)depth;
	e.value = TTValueToStore(value, depth);
	e.flag = (uint8_t)flag;
	e.bestFrom = (int8_t)bestFrom;
	e.bestTo = (int16_t)bestTo;
}
