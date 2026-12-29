#pragma once

#include <cstdint>
#include <cstdlib>   // std::abs
#include <deque>
#include <limits>
#include <utility>
#include <vector>
#include <algorithm>
#include <tuple>
#include <chrono>
#include <atomic>
#include <cmath>
#include "../Board.h"
#include "../move_generation/General.h"
#include "../moving/General.h"
#include "../nnue/Evaluate.h"
#include "Utils.h"
#include "TranspositionTable.h" // moved TT handling to separate file

static constexpr int RFP_MARGIN = 80;      // reverse futility: centipawns per remaining ply
static constexpr int RFP_MAX_DEPTH = 6;    // only at this depth or less

static constexpr int ASP_DELTA = 25;      // aspiration window: +- centipawns around the previous score
static constexpr int ASP_MIN_DEPTH = 5;   // only from this depth on (the first iterations are unstable)

// ---- Search time control ----
// When g_searchUseDeadline is set, the search checks the clock every 16 nodes and stops as soon
// as the deadline passes (g_searchAborted). Results of an aborted search are thrown away.
static bool g_searchUseDeadline = false;
static bool g_searchAborted = false;
static int g_softLimitMs = -1;   // soft time limit for the next timed search (set by the UCI clock code); -1 = none
static std::chrono::steady_clock::time_point g_searchDeadline;
static uint32_t g_searchNodes = 0;
// Set from another thread (UCI "stop") to end the current search as soon as possible
static std::atomic<bool> g_stopRequested{false};

// Search progress, readable from other threads (shown in the GUI):
// deepest fully searched depth of the current/last search (0 = none), and whether the last
// move came from the opening book.
static std::atomic<int> g_lastCompletedDepth{0};
static std::atomic<bool> g_lastMoveFromBook{false};

// Optional hook called after each finished depth of iterative deepening (used by UCI "info" lines)
static void (*g_searchInfoCallback)(int depth, int scoreForMover, std::pair<int,int> move) = nullptr;

// The network if one is loaded, otherwise PeSTO (both: centipawns, White's view)
static inline int Evaluate(const GameState& st) {
    return nnue::g_net ? nnue::NnueEvaluate(st) : EvaluateMaterial(st);
}

static inline bool SearchTimeUp() {
    if (g_searchAborted) return true;
    if ((++g_searchNodes & 15u) != 0) return false;
    if (g_stopRequested.load(std::memory_order_relaxed)) { g_searchAborted = true; return true; }
    if (!g_searchUseDeadline) return false;
    if (std::chrono::steady_clock::now() >= g_searchDeadline) g_searchAborted = true;
    return g_searchAborted;
}

// MATE_SCORE / MATE_THRESHOLD live in TranspositionTable.h: checkmate scores are
// MATE_SCORE + remaining depth, and |score| > MATE_THRESHOLD means a forced mate was found.

// Score for the side to move having no legal moves: checkmate or stalemate.
// A mate found with more depth remaining is closer to the root, so it scores higher for the winner.
static inline int NoMovesScore(const GameState &st, int depth) {
    if (!IsInCheck(st, st.whiteToMove)) return 0; // stalemate
    return st.whiteToMove ? -(MATE_SCORE + depth) : (MATE_SCORE + depth);
}

// ---- SEE (static exchange evaluation) ----
// What does a capture on `to` win or lose if both sides keep recapturing with their cheapest piece?
static constexpr int SEE_VALUE[6] = { 100, 320, 330, 500, 900, 10000 };   // P N B R Q K (same as PieceValueAt)

// every piece (both colours, within occ) that attacks square sq
static inline uint64_t AttackersTo(const Bitboards& b, int sq, uint64_t occ) {
    const uint64_t s = 1ULL << sq;
    const uint64_t wpFrom = ((s >> 7) & ~FILE_A) | ((s >> 9) & ~FILE_H);   // squares a white pawn attacks sq from
    const uint64_t bpFrom = ((s << 7) & ~FILE_H) | ((s << 9) & ~FILE_A);   // squares a black pawn attacks sq from
    const uint64_t diag = b.whiteBishops | b.blackBishops | b.whiteQueens | b.blackQueens;
    const uint64_t line = b.whiteRooks | b.blackRooks | b.whiteQueens | b.blackQueens;
    return ((wpFrom & b.whitePawns) | (bpFrom & b.blackPawns)
        | (KNIGHT_ATTACKS[sq] & (b.whiteKnights | b.blackKnights))
        | (KING_ATTACKS[sq] & (b.whiteKing | b.blackKing))
        | (bishop_moves_magic((uint8_t)sq, occ) & diag)
        | (rook_moves_magic((uint8_t)sq, occ) & line)) & occ;
}
static inline int See(const GameState& st, int from, int to) {
    const Bitboards& b = st.bitboards;
    const uint64_t white = b.whitePawns | b.whiteKnights | b.whiteBishops | b.whiteRooks | b.whiteQueens | b.whiteKing;
    const uint64_t black = b.blackPawns | b.blackKnights | b.blackBishops | b.blackRooks | b.blackQueens | b.blackKing;
    uint64_t occ = white | black;
    const int victimVal = PieceValueAt(st, (uint8_t)to);           // 0 = empty square
    const int attackerVal = PieceValueAt(st, (uint8_t)from);
    int gain[40], d = 0;
    gain[0] = victimVal ? victimVal : 100;                         // empty target: en passant
    if (!victimVal && attackerVal == 100) occ ^= 1ULL << (st.whiteToMove ? to - 8 : to + 8);
    bool whiteSide = (white >> from) & 1ULL;                       // side making the capture
    occ ^= 1ULL << from;
    uint64_t att = AttackersTo(b, to, occ);
    int lastVal = attackerVal;
    while (true) {
        whiteSide = !whiteSide;                                     // the other side may recapture
        const uint64_t mine = att & (whiteSide ? white : black) & occ;
        if (!mine) break;
        int type = 0; uint64_t pick = 0;
        const uint64_t sets[6] = { whiteSide ? b.whitePawns : b.blackPawns, whiteSide ? b.whiteKnights : b.blackKnights,
                                   whiteSide ? b.whiteBishops : b.blackBishops, whiteSide ? b.whiteRooks : b.blackRooks,
                                   whiteSide ? b.whiteQueens : b.blackQueens, whiteSide ? b.whiteKing : b.blackKing };
        for (type = 0; type < 6; ++type) if (mine & sets[type]) { pick = mine & sets[type]; break; }
        ++d;
        gain[d] = lastVal - gain[d - 1];                            // value if this recapture happens
        if (std::max(-gain[d - 1], gain[d]) < 0 || d >= 38) break;  // neither side wants to go on
        if (type == 5 && (att & (whiteSide ? black : white) & occ & ~pick)) { --d; break; }   // king can't recapture into a defended square
        occ ^= pick & (0 - pick);                                   // remove the cheapest attacker (lowest bit of that type)
        att = AttackersTo(b, to, occ);                              // sliders behind it may now see the square
        lastVal = SEE_VALUE[type];
    }
    while (d > 0) { gain[d - 1] = -std::max(-gain[d - 1], gain[d]); --d; }
    return gain[0];
}

// Order moves: table move, captures (most valuable victim, least valuable attacker), queen
// promotions, killer moves, history; under-promotions last.
static inline void OrderMoves(const GameState& st, int depth, std::vector<std::pair<int, int>>& moves,
                                int ttFrom, int ttTo, int counterMove = -1) {
    const Bitboards &bb = st.bitboards;
    uint64_t pawns = bb.whitePawns | bb.blackPawns;
    // Scores in a fixed array on the stack, at the same index as their move (a position has at most
    // 218 legal moves). No heap allocation, unlike a std::vector.
    int scores[256];
    const size_t n = std::min<size_t>(moves.size(), 256);
    for (size_t i = 0; i < n; ++i) {
        const auto &m = moves[i];
        int from = m.first, to = m.second, toSq = MoveToSq(to);
        bool isPawn = (pawns >> from) & 1ULL;
        int victim = PieceValueAt(st, (uint8_t)toSq);
        if (isPawn && victim == 0 && ((from ^ toSq) & 7)) victim = 100; // en passant
        int score;
        if (from == ttFrom && to == ttTo) score = 10000000;
        else if (to != toSq) score = -1000000;                      // under-promotion
        else if (victim) {
            const int attackerVal = PieceValueAt(st, (uint8_t)from);
            score = 1000000 + victim * 10 - attackerVal / 10;
            // a bigger piece takes a smaller one: does it lose material? Then after the quiet moves
            if (attackerVal > victim && See(st, from, toSq) < 0) score = -500000 + victim * 10 - attackerVal / 10;
        }
        else if (isPawn && (toSq >= 56 || toSq <= 7)) score = 900000; // queen promotion
        else if (IsKillerMove(depth, from, toSq)) score = 800000;
        else if (counterMove >= 0 && from * 64 + toSq == counterMove) score = 750000;
        else score = std::min(GetHistoryScore(from, toSq), 700000);
        scores[i] = score;
    }
    // Insertion sort, highest score first: take each move and shift it left past every move with a
    // LOWER score. Moves with equal scores keep their order (stable, like std::stable_sort), so the
    // search stays exactly the same. Fast for the short lists of a chess position.
    for (size_t i = 1; i < n; ++i) {
        const int sc = scores[i];
        const auto mv = moves[i];
        size_t j = i;
        while (j > 0 && scores[j - 1] < sc) {   // '<' and not '<=': equal scores are not passed
            scores[j] = scores[j - 1];
            moves[j] = moves[j - 1];
            --j;
        }
        scores[j] = sc;
        moves[j] = mv;
    }
}

// ---- Move lists without allocating ----
// Every search node needs a move list. A new std::vector per node costs a malloc and a free (and
// more when it grows). Instead, each depth of the recursion reuses its own list: a stack of
// vectors that only grows the first time a depth is reached.
struct MoveListStack {
    std::deque<std::vector<std::pair<int, int>>> lists;   // a deque: adding a list never moves the others
    size_t top = 0;                                       // how many are in use right now
};
static MoveListStack g_moveLists;

// Takes the next list for as long as this node runs, and gives it back automatically at the end
// of the node (the destructor runs at every return, also the early ones).
struct ScopedMoveList {
    std::vector<std::pair<int, int>>& list;
    ScopedMoveList() : list(Take()) {}
    ~ScopedMoveList() { --g_moveLists.top; }
    static std::vector<std::pair<int, int>>& Take() {
        if (g_moveLists.top == g_moveLists.lists.size()) {   // first time at this depth: make a list
            g_moveLists.lists.emplace_back();
            g_moveLists.lists.back().reserve(256);           // room for any position (max 218 moves)
        }
        return g_moveLists.lists[g_moveLists.top++];
    }
};

// LMR table: reduction in plies for a quiet move at this depth and move number (log formula)
struct LmrTable {
    int r[64][256];
    LmrTable() {
        for (int d = 0; d < 64; ++d)
            for (int m = 0; m < 256; ++m)
                r[d][m] = (d < 1 || m < 1) ? 0 : (int)(0.75 + std::log((double)d) * std::log((double)m) / 2.25);
    }
};
static const LmrTable LMR_TABLE;

// ---- Quiescence search ----
// At the depth limit, keep searching captures and promotions until the position is quiet.
// The side to move may "stand pat" (decline all captures) unless it is in check; in check
// every move (evasion) is searched, so mates at the leaves are still found.
static int Quiescence(const GameState &st, int alpha, int beta, int qply = 0) {
    if (SearchTimeUp()) return 0;
    const bool white = st.whiteToMove;
    const bool inCheck = IsInCheck(st, white);

    // In check (first plies): every move. Otherwise only the moves searched below: captures and
    // promotions. With none of those, the side might still have quiet moves: only then check that.
    ScopedMoveList ml;                                   // this node's list (reused, no malloc)
    std::vector<std::pair<int, int>>& moves = ml.list;
    int best;
    if (inCheck && qply < 8) {
        // in check (first plies): every move, as before
        GenerateAllMoves(st, moves);
        if (moves.empty()) return NoMovesScore(st, 0);
        best = white ? std::numeric_limits<int>::min() / 2 : std::numeric_limits<int>::max() / 2;
    }
    else {
        // Stand pat first: if the evaluation already ends the search here, no capture list is needed,
        // only "is it mate or stalemate?" (a position without any legal move scores that, as before).
        int standPat = Evaluate(st);
        const bool cut = white ? standPat >= beta : standPat <= alpha;
        if (cut || qply >= 32) return HasAnyLegalMove(st) ? standPat : NoMovesScore(st, 0);   // 32: safety cap
        // the search goes on: now the captures and promotions
        GenerateCapturesAndPromotions(st, moves);
        if (moves.empty() && !HasAnyLegalMove(st)) return NoMovesScore(st, 0);
        if (white) alpha = std::max(alpha, standPat); else beta = std::min(beta, standPat);
        best = standPat;
    }
    OrderMoves(st, 0, moves, -1, -1);
    const uint64_t pawns = st.bitboards.whitePawns | st.bitboards.blackPawns;
    const bool searchAll = inCheck && qply < 8;
    for (const auto &mv : moves) {
        int toSq = MoveToSq(mv.second);
        bool isPawn = (pawns >> mv.first) & 1ULL;
        if (!searchAll) {
            bool capture = PieceValueAt(st, (uint8_t)toSq) != 0 || (isPawn && ((mv.first ^ toSq) & 7));
            bool queenPromo = isPawn && (toSq >= 56 || toSq <= 7) && mv.second == toSq;
            if (!capture && !queenPromo) continue;
            if (capture && !queenPromo) {   // a capture that loses material can't help here
                const int victimV = PieceValueAt(st, (uint8_t)toSq);
                if (PieceValueAt(st, (uint8_t)mv.first) > victimV && victimV && See(st, mv.first, toSq) < 0) continue;
            }
        }
        GameState s2 = st;
        MovePiece(s2, mv.first, mv.second);
        int val = Quiescence(s2, alpha, beta, qply + 1);
        if (g_searchAborted) return 0;
        if (white) { if (val > best) best = val; alpha = std::max(alpha, val); }
        else       { if (val < best) best = val; beta  = std::min(beta,  val); }
        if (alpha >= beta) break;
    }
    return best;
}

// Null move: the side to move passes, so the opponent gets two moves in a row. Used by
// null-move pruning in Minimax. Returns a copy; st itself is not changed.
static GameState MakeNullMove(const GameState& st) {
    GameState n = st;                               // copy: same pieces, same castling rights
    n.whiteToMove = !n.whiteToMove;                 // the other side is to move now
    n.enPassantSquare = 0;                          // after a pass, en passant is no longer possible
    n.zobristHash = HashGameState(st)               // start from the hash before the pass
                  ^ ZOBRIST_KEYS.sideToMove         // switch the side-to-move sticker
                  ^ EpKey(st);                      // remove the old en passant sticker (0 if none)
    n.positionHistory.clear();                      // a pass is not a real move: earlier positions can't repeat across it
    n.positionHistory.push_back(n.zobristHash);     // start the history with this position (keeps HashGameState incremental)
    return n;
}

// Minimax with alpha-beta pruning: returns score from White's perspective
// prevMove: the move that led to this position (from*64+to), -1 = none/unknown (root, after a null move)
static int Minimax(const GameState& st, int depth, int alpha, int beta, bool allowNull = true, int prevMove = -1) {
    if (SearchTimeUp()) return 0; // out of time: value is discarded by the caller

    // Draws by rule come first, so a stored table score can never hide them
    if (IsRepetitionInSearch(st) || st.halfmoveClock >= 100 || IsInsufficientMaterial(st)) return 0;

    // Transposition table probe
    const int originalAlpha = alpha, originalBeta = beta;
    int ttValue = 0, ttFrom = -1, ttTo = -1;
    if (TTEnabled()) {
        if (TTProbe(st, depth, alpha, beta, ttValue, &ttFrom, &ttTo)) return ttValue;
    }

    // Leaf: keep searching captures until the position is quiet (also finds mates when in check)
    if (depth <= 0) return Quiescence(st, alpha, beta);
    const bool pvNode = beta - alpha > 1;   // PV node: full window. Others only ask yes/no and can be pruned harder
    const bool inCheckHere = IsInCheck(st, st.whiteToMove);
    const int staticEval = inCheckHere ? 0 : Evaluate(st);   // static evaluation (white's view)

    // Reverse futility pruning: far past the bound at low depth -> a real search won't come back
    if (!pvNode && !inCheckHere && depth <= RFP_MAX_DEPTH && std::abs(beta) < MATE_THRESHOLD && std::abs(alpha) < MATE_THRESHOLD) {
        const int margin = RFP_MARGIN * depth;
        if (st.whiteToMove ? staticEval - margin >= beta : staticEval + margin <= alpha) return staticEval;
    }
    // Null-move pruning: if passing is still good enough, a real move will be too
    // Only when it is safe:
    //  - not in check (passing while in check is illegal: the king would be captured)
    //  - the side to move still has a knight, bishop, rook or queen. With only king and pawns,
    //    zugzwang is common (moving is worse than passing), and then the null move lies.
    //  - not near mate scores (a cutoff must never return a mate that was not really proven)
    const Bitboards &nb = st.bitboards;
    const uint64_t sidePieces = st.whiteToMove
        ? (nb.whiteKnights | nb.whiteBishops | nb.whiteRooks | nb.whiteQueens)
        : (nb.blackKnights | nb.blackBishops | nb.blackRooks | nb.blackQueens);
    const bool nullEvalOk = st.whiteToMove ? staticEval >= beta : staticEval <= alpha;   // already past the bound?
    const int nullR = 3 + depth / 4;                                                     // deeper search: bigger R
    if (allowNull && depth >= 3 && sidePieces != 0 && nullEvalOk && !inCheckHere) {
        GameState n = MakeNullMove(st);
        if (st.whiteToMove) {
            if (std::abs(beta) < MATE_THRESHOLD) {
                // White passed: is White still >= beta? Narrow window beta - 1, beta; no null move right after this one
                int val = Minimax(n, std::max(0, depth - 1 - nullR), beta - 1, beta, false);   // window: only "is it >= beta?" matters" matters
                if (g_searchAborted) return 0;      // out of time: value is discarded by the caller
                if (val >= beta) return beta;       // even after passing White is too good: cutoff
            }
        } else {
            if (std::abs(alpha) < MATE_THRESHOLD) {
                // Black passed: is Black still <= alpha? Narrow window alpha, alpha + 1; no null move right after this one
                int val = Minimax(n, std::max(0, depth - 1 - nullR), alpha, alpha + 1, false); // window: only "is it <= alpha?" matters
                if (g_searchAborted) return 0;      // out of time: value is discarded by the caller
                if (val <= alpha) return alpha;     // even after passing Black is too good: cutoff
            }
        }
    }

    ScopedMoveList ml;                                   // this node's list (reused, no malloc)
    std::vector<std::pair<int, int>>& moves = ml.list;
    GenerateAllMoves(st, moves);
    if (moves.empty()) {
        int ret = NoMovesScore(st, depth);
        if (TTEnabled()) TTStore(st, depth, ret, TT_EXACT, -1, -1);
        return ret;
    }
    const int counterMove = (prevMove >= 0) ? counterMoves[prevMove] - 1 : -1;
    OrderMoves(st, depth, moves, ttFrom, ttTo, counterMove);

    const bool maximizing = st.whiteToMove;
    const uint64_t occ = st.bitboards.whitePawns | st.bitboards.whiteKnights | st.bitboards.whiteBishops |
                         st.bitboards.whiteRooks | st.bitboards.whiteQueens | st.bitboards.whiteKing |
                         st.bitboards.blackPawns | st.bitboards.blackKnights | st.bitboards.blackBishops |
                         st.bitboards.blackRooks | st.bitboards.blackQueens | st.bitboards.blackKing;
    int best = maximizing ? std::numeric_limits<int>::min() / 2 : std::numeric_limits<int>::max() / 2;
    int bestFrom = -1, bestTo = -1;

    int moveIndex = 0;
    const bool inCheckNode = IsInCheck(st, st.whiteToMove);
    int triedQuiet[256]; int nTriedQuiet = 0;   // quiet moves searched so far (for the history penalty)

    for (const auto &mv : moves) {
        GameState s2 = st;
        MovePiece(s2, mv.first, mv.second);

        // (PVS/LMR): facts about this move, used by the null-window search and LMR below
        const int  toSqM      = MoveToSq(mv.second);   // target square 0..63 (promotion bits removed)
        const int  curMove = mv.first * 64 + toSqM;  // this move as from*64+to
        const bool isPawnMove = ((st.bitboards.whitePawns | st.bitboards.blackPawns) >> mv.first) & 1ULL;   // moving piece is a pawn
        const bool isCapture  = ((occ >> toSqM) & 1ULL)                     // a piece stands on the target square
                             || (isPawnMove && ((mv.first ^ toSqM) & 7));    // or en passant: a pawn changes file onto an empty square
        const bool isPromo    = isPawnMove && (toSqM >= 56 || toSqM <= 7);   // a pawn reaches the last rank
        const bool givesCheck = IsInCheck(s2, s2.whiteToMove);              // after the move: is the opponent (now to move) in check?

        // Late move pruning: at low depth, quiet moves late in the list are skipped
        if (!pvNode && !inCheckNode && depth <= 4 && moveIndex >= 3 + depth * depth
            && !isCapture && !isPromo && !givesCheck && std::abs(best) < MATE_THRESHOLD) {
            if (nTriedQuiet < 256) triedQuiet[nTriedQuiet++] = curMove;   // still counts as a tried quiet move
            continue;
        }

        // LMR (late move reductions): late, quiet moves rarely turn out best, so their null-window
        // search below goes one ply less deep. Never for the first moves, captures, promotions,
        // pawn moves, checks, killer moves or moves with a good history, and never when in check.
        int lmrR = 0;   // LMR: how many plies less deep for this move
        if (depth >= 3 && moveIndex >= (pvNode ? 3 : 2) && !inCheckNode && !isCapture && !isPromo && !givesCheck) {
            lmrR = LMR_TABLE.r[std::min(depth, 63)][std::min(moveIndex, 255)];
            if (!pvNode) ++lmrR;                                          // yes/no node: reduce more
            if (IsKillerMove(depth, mv.first, toSqM)) --lmrR;             // killer: reduce less
            if (GetHistoryScore(mv.first, toSqM) > 0) --lmrR;             // good history: reduce less
            lmrR = std::max(0, std::min(lmrR, depth - 2));                // at least 1 ply left
        }
        const bool reduce = lmrR > 0;

        // PVS (principal variation search): the first move is usually the best (move ordering),
        // so search it normally. For every other move only ask a yes/no question with a window
        // of width 1: "is this move better than the best so far?" (White: above alpha, Black:
        // below beta). Proving "no" needs just one good reply, so it is much cheaper than finding
        // the exact score. Only when the answer is "yes" (rare) search again with the full window
        // to get its real score. Same result as plain alpha-beta, less work.
        int val;
        if (moveIndex == 0) {
            // first move: probably the best, search it normally
            val = Minimax(s2, depth - 1, alpha, beta, true, curMove);
        }
        else if (maximizing) {
            // White: only ask "is this move better than alpha?"
            // - LMR. A late quiet move (reduce == true) is searched (one) ply less deep
            // (depth - 2 instead of depth - 1). That is cheap, and usually enough to see it is not better.
            val = Minimax(s2, depth - 1 - lmrR, alpha, alpha + 1, true, curMove);
            if (!g_searchAborted && reduce && val > alpha)                         // shallow search says "better"?
                val = Minimax(s2, depth - 1, alpha, alpha + 1, true, curMove);                    //   check it at full depth
            if (!g_searchAborted && val > alpha && val < beta)                     // still better: exact score
                val = Minimax(s2, depth - 1, alpha, beta, true, curMove);
        }
        else {
            // Black: only ask "is this move better (lower) than beta?"
            // - LMR, one ply less deep for a late quiet move (see White above).
            val = Minimax(s2, depth - 1 - lmrR, beta - 1, beta, true, curMove);
            if (!g_searchAborted && reduce && val < beta)                         // shallow search says "better"?
                val = Minimax(s2, depth - 1, beta - 1, beta, true, curMove);                    //   check it at full depth
            if (!g_searchAborted && val > alpha && val < beta)                     // still better: exact score
                val = Minimax(s2, depth - 1, alpha, beta, true, curMove);
        }
        ++moveIndex;
        if (g_searchAborted) return 0; // don't store half-searched results

        if (maximizing ? (val > best) : (val < best)) { best = val; bestFrom = mv.first; bestTo = mv.second; }
        if (maximizing) alpha = std::max(alpha, best); else beta = std::min(beta, best);
        if (alpha >= beta) {
            // Cutoff. Remember quiet moves that caused it for move ordering.
            if (!isCapture) {   // isCapture also counts en passant
                UpdateKillerMove(depth, mv.first, toSqM);
                UpdateHistoryScore(mv.first, toSqM, depth);
                for (int k = 0; k < nTriedQuiet; ++k) {
                    PenalizeHistoryScore(triedQuiet[k] >> 6, triedQuiet[k] & 63, depth);
                }
                if (prevMove >= 0) counterMoves[prevMove] = curMove + 1;
            }
            break;
        }
        if (!isCapture && !isPromo && nTriedQuiet < 256) triedQuiet[nTriedQuiet++] = curMove;
    }

    if (TTEnabled()) {
        int flag = TT_EXACT;
        if (best <= originalAlpha) flag = TT_UPPER;      // failed low: true value is at most best
        else if (best >= originalBeta) flag = TT_LOWER;  // failed high: true value is at least best
        TTStore(st, depth, best, flag, bestFrom, bestTo);
    }
    return best;
}


// Score from side-to-move's perspective (positive means good for side-to-move)
static int ScoreFromSide(const GameState &st, int depth) {
	const int INF = std::numeric_limits<int>::max() / 4;
	int whiteScore = Minimax(st, depth, -INF, INF);
	return st.whiteToMove ? whiteScore : -whiteScore;
}

// Choose move using plain Minimax. Returns pair<fromSq,toSq>, or {-1,-1} if none.
// outScore: best score from the mover's perspective.
// firstMove: searched first (the best move of the previous iteration).
// If the time limit runs out, returns the best move among the moves searched completely
// (and sets *outPartial), or {-1,-1} if not even the first move finished.
static std::pair<int,int> MinimaxChooseMove(const GameState &st, int depth, int *outScore = nullptr,
            std::pair<int, int> firstMove = { -1, -1 }, bool* outPartial = nullptr,
            int lo = -(std::numeric_limits<int>::max() / 4), int hi = std::numeric_limits<int>::max() / 4) {
	const int INF = std::numeric_limits<int>::max() / 4;
	g_searchAborted = false;
	if (outPartial) *outPartial = false;
	if (depth < 1) depth = 1;

	std::vector<std::pair<int,int>> moves = GenerateAllMoves(st); // (from, encodedTo)
	if (moves.empty()) return {-1,-1};
	OrderMoves(st, depth, moves, firstMove.first, firstMove.second);

	const bool white = st.whiteToMove;
	int bestScore = lo;
	std::pair<int,int> best = {-1, -1};
	for (const auto &mv : moves) {
		GameState s2 = st;
		MovePiece(s2, mv.first, mv.second);
		// PVS at the root too. The first move (the previous iteration's best, searched first) gets the
		// full window. Every other move only gets the yes/no question "better than the best so far?"
		// (a window of width 1) and is searched again with a full window only if the answer is yes.
		int whiteScore;
		if (best.first == -1) {
            whiteScore = white ? Minimax(s2, depth - 1, lo, hi) : Minimax(s2, depth - 1, -hi, -lo);
		} else if (white) {
			whiteScore = Minimax(s2, depth - 1, bestScore, bestScore + 1);       // above bestScore?
			if (!g_searchAborted && whiteScore > bestScore)
				whiteScore = Minimax(s2, depth - 1, bestScore, hi);             // yes: its real score
		} else {
			whiteScore = Minimax(s2, depth - 1, -bestScore - 1, -bestScore);     // below -bestScore (White's view)?
			if (!g_searchAborted && whiteScore < -bestScore)
				whiteScore = Minimax(s2, depth - 1, -hi, -bestScore);           // yes: its real score
		}
		if (g_searchAborted) {
			if (best.first == -1) return {-1, -1};
			if (outPartial) *outPartial = true;
			break;
		}
		int valForMover = white ? whiteScore : -whiteScore;
		if (valForMover > bestScore) {
			bestScore = valForMover;
			best = mv;
            if (bestScore >= hi) break;          // fail high: above the aspiration window
		}
	}

	if (outScore) *outScore = bestScore;
	if (best.first == -1) return moves[0];
	return best;
}

// Iterative deepening: searches depth 1, 2, 3, ... and returns the best move of the deepest
// depth reached within timeMillis. The clock is checked inside the search, so it never runs
// much past the limit. If time runs out partway through a depth, the best move among the moves
// that depth finished is used (the previous best is always searched first).
// timeMillis = hard limit: the search is aborted there.
// softMillis = soft limit: after a finished depth, don't start the next one once this much time is used
//              (the next depth costs about twice as much, so it would mostly be aborted). -1 = no soft limit:
//              then everything works as before (fixed time per move, Elo test, compare test).
static std::pair<int,int> MinimaxChooseMoveIterative(const GameState &st, int maxDepth = 10, int timeMillis = 5000, int softMillis = -1) {
	using clock = std::chrono::steady_clock;
	auto startTime = clock::now();
	if (maxDepth < 1) maxDepth = 1;
	if (timeMillis < 1) timeMillis = 1;
	std::pair<int,int> bestMove = {-1, -1};
	ResetSearchHeuristics();
	g_lastCompletedDepth = 0;

	g_searchDeadline = startTime + std::chrono::milliseconds(timeMillis);
	g_searchUseDeadline = true;
	if (softMillis > 0) {   // only one legal move: nothing to think about, keep the time for later
		std::vector<std::pair<int,int>> legal = GenerateAllMoves(st);
		if (legal.size() == 1) { g_searchUseDeadline = false; return legal[0]; }
	}
	int bestChanges = 0;                     // how often the best move changed lately (halves every depth)
	int prevScore = 0;                       // score of the previous finished depth
	std::pair<int,int> lastDepthMove = {-1, -1};
	for (int depth = 1; depth <= maxDepth; ++depth) {
		int score = 0;
		bool partial = false;
        // Aspiration window: bet that this depth's score lies close to the previous depth's score,
        // and search with a narrow window (prevScore - delta, prevScore + delta). Inside it alpha-beta
        // cuts off more, so the depth finishes faster. If the bet is wrong, widen and search again.
        std::pair<int, int> move;
        if (depth >= ASP_MIN_DEPTH && std::abs(prevScore) < MATE_THRESHOLD) {   // not at low depth (scores still jump) or near mate
            const int FULL = std::numeric_limits<int>::max() / 4;   // "infinity", the same value the search uses
            int delta = ASP_DELTA;                                   // half the window width; doubles after every miss
            int lo = prevScore - delta, hi = prevScore + delta;     // e.g. previous score 40 -> window (15, 65)
            std::pair<int, int> first = bestMove;                    // search the previous best move first
            while (true) {                                           // search this depth until the score fits the window
                move = MinimaxChooseMove(st, depth, &score, first, &partial, lo, hi);
                if (move.first == -1 || partial) break;              // no move, or out of time: handled below as before
                if (score <= lo && lo > -FULL) {             // fail low: every move is <= lo, the real score is lower
                    delta *= 2; lo = delta > 1000 ? -FULL : score - delta;   // widen downwards (past 1000: no lower limit)
                }
                else if (score >= hi && hi < FULL) {       // fail high: a move is >= hi, the real score is higher
                    delta *= 2; hi = delta > 1000 ? FULL : score + delta; first = move;   // widen upwards, try that move first
                }
                else break;                                // inside the window: the score is exact, done
            }
        }
        else {
            move = MinimaxChooseMove(st, depth, &score, bestMove, &partial);   // full window, as before
        }
		if (move.first == -1) break; // no legal moves, or out of time before the first move finished
		bestMove = move;
		if (partial) break;          // out of time partway through this depth
		g_lastCompletedDepth = depth;
		const bool changed = depth > 1 && move != lastDepthMove;
		bestChanges = bestChanges / 2 + (changed ? 2 : 0);
		const int drop = depth > 1 ? (st.whiteToMove ? prevScore - score : score - prevScore) : 0; // got worse for us
		lastDepthMove = move;
		prevScore = score;
		if (g_searchInfoCallback) g_searchInfoCallback(depth, score, move);
		if (score > MATE_THRESHOLD || score < -MATE_THRESHOLD) break; // forced mate found
		if (softMillis > 0) {
			double scale = 1.0 + 0.25 * std::min(bestChanges, 4);   // best move keeps changing: up to 2x time
			if (drop > 30) scale *= 1.3;                                // score fell: think a bit longer
			const double used = std::chrono::duration<double, std::milli>(clock::now() - startTime).count();
			if (used >= softMillis * scale) break;                      // next depth wouldn't fit: stop here
		}
	}
	g_searchUseDeadline = false;
	g_searchAborted = false;

	// Always return a move, even if not even depth 1 fit in the time limit
	if (bestMove.first == -1) bestMove = MinimaxChooseMove(st, 1);
	return bestMove;
}
