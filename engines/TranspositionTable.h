#pragma once

#include <cstdint>
#include <unordered_map>
#include <cstring>
#include <algorithm>
#include "../Board.h"

// Transposition table types & control
enum TTFlag { TT_EXACT = 0, TT_LOWER = 1, TT_UPPER = 2 };
struct TTEntry {
	uint64_t key;
	int depth;
	int value;
	int flag;
	int bestFrom;
	int bestTo;
};

static std::unordered_map<uint64_t, TTEntry> g_transpositionTable;
static bool g_useTranspositionTable = false;

static void UseTranspositionTable(bool on) { g_useTranspositionTable = on; }
static void ClearTranspositionTable() { g_transpositionTable.clear(); }
static bool TTEnabled() { return g_useTranspositionTable; }

// Simple raw-memory FNV-1a 64-bit hash for GameState (replace with Zobrist if available)
static uint64_t HashGameState(const GameState &st) {
	const uint8_t *data = reinterpret_cast<const uint8_t*>(&st);
	size_t len = sizeof(GameState);
	const uint64_t FNV_OFFSET = 1469598103934665603ULL;
	const uint64_t FNV_PRIME  = 1099511628211ULL;
	uint64_t h = FNV_OFFSET;
	for (size_t i = 0; i < len; ++i) {
		h ^= (uint64_t)data[i];
		h *= FNV_PRIME;
	}
	return h;
}

// Probe the table. If an exact value is available or probe makes alpha>=beta, return true and set outValue.
// Otherwise, alpha/beta may be tightened and function returns false.
static bool TTProbe(const GameState &st, int depth, int &alpha, int &beta, int &outValue) {
	if (!g_useTranspositionTable) return false;
	uint64_t key = HashGameState(st);
	auto it = g_transpositionTable.find(key);
	if (it == g_transpositionTable.end()) return false;
	const TTEntry &e = it->second;
	if (e.depth < depth) return false;
	if (e.flag == TT_EXACT) {
		outValue = e.value;
		return true;
	}
	if (e.flag == TT_LOWER) alpha = std::max(alpha, e.value);
	if (e.flag == TT_UPPER) beta = std::min(beta, e.value);
	if (alpha >= beta) {
		outValue = e.value;
		return true;
	}
	return false;
}

// Store an entry (overwrites existing entry for that key)
static void TTStore(const GameState &st, int depth, int value, int flag, int bestFrom = -1, int bestTo = -1) {
	if (!g_useTranspositionTable) return;
	uint64_t key = HashGameState(st);
	TTEntry ent;
	ent.key = key;
	ent.depth = depth;
	ent.value = value;
	ent.flag = flag;
	ent.bestFrom = bestFrom;
	ent.bestTo = bestTo;
	g_transpositionTable[key] = ent;
}
