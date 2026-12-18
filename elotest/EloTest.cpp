// ChessFish5 Elo test: plays the configurations in settings.hpp against Stockfish and estimates
// an Elo rating for each. Build target: ChessFishEloTest. All settings are in settings.hpp.
//
// Your engine runs inside this program (same code as the GUI/UCI builds); Stockfish runs as a
// separate process. Your own move generator referees the games, and every Stockfish move is
// checked against it, so a disagreement between the two shows up as an error.
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <chrono>

#include "../Board.h"
#include "../engines/General.h"
#include "../engines/TranspositionTable.h"
#include "../move_generation/General.h"
#include "../moving/General.h"
#include "settings.hpp"
#include "UciProcess.h"

using namespace elotest;

// ---------------------------------------------------------------- positions and moves
static GameState StartPosition() {
    GameState s = {};
    s.bitboards.whitePawns = 0x000000000000FF00ULL;  s.bitboards.blackPawns = 0x00FF000000000000ULL;
    s.bitboards.whiteRooks = 0x0000000000000081ULL;  s.bitboards.blackRooks = 0x8100000000000000ULL;
    s.bitboards.whiteKnights = 0x0000000000000042ULL; s.bitboards.blackKnights = 0x4200000000000000ULL;
    s.bitboards.whiteBishops = 0x0000000000000024ULL; s.bitboards.blackBishops = 0x2400000000000000ULL;
    s.bitboards.whiteQueens = 0x0000000000000008ULL; s.bitboards.blackQueens = 0x0800000000000000ULL;
    s.bitboards.whiteKing = 0x0000000000000010ULL;   s.bitboards.blackKing = 0x1000000000000000ULL;
    s.whiteToMove = true;
    s.castlingRights = 0x0F;
    s.fullmoveNumber = 1;
    return s;
}

static std::string SqName(int sq) { return { char('a' + sq % 8), char('1' + sq / 8) }; }

// Engine move (from, encodedTo) -> UCI text such as "e2e4" or "e7e8q"
static std::string ToUci(const GameState &st, std::pair<int,int> mv) {
    int to = MoveToSq(mv.second);
    std::string s = SqName(mv.first) + SqName(to);
    bool pawn = ((st.bitboards.whitePawns | st.bitboards.blackPawns) >> mv.first) & 1ULL;
    if (pawn && (to >= 56 || to <= 7)) s += MovePromoChar(mv.second);
    return s;
}

// UCI text -> legal move in `st`, or {-1,-1} if it isn't legal by your move generator
static std::pair<int,int> FromUci(const GameState &st, const std::string &u) {
    if (u.size() < 4) return {-1, -1};
    int from = (u[0] - 'a') + 8 * (u[1] - '1');
    int to = (u[2] - 'a') + 8 * (u[3] - '1');
    if (from < 0 || from > 63 || to < 0 || to > 63) return {-1, -1};
    int enc = to;
    if (u.size() >= 5) {
        size_t idx = std::string("qrbn").find((char)std::tolower((unsigned char)u[4]));
        if (idx == std::string::npos) return {-1, -1};
        enc = EncodePromotion(to, (int)idx);
    }
    for (const auto &m : GenerateAllMoves(st)) if (m.first == from && m.second == enc) return m;
    return {-1, -1};
}

// ---------------------------------------------------------------- Elo maths
static double Expected(double diff) { return 1.0 / (1.0 + std::pow(10.0, -diff / 400.0)); }

struct LevelResult { int sfElo = 0, wins = 0, draws = 0, losses = 0; };

// Maximum-likelihood rating against several opponents of known rating: the rating R at which
// the expected score equals the actual score. Returns false if every game was won or lost
// (then there is no finite estimate).
static bool EstimateElo(const std::vector<LevelResult> &lv, double &elo, double &err95) {
    double points = 0, games = 0;
    for (auto &l : lv) { points += l.wins + 0.5 * l.draws; games += l.wins + l.draws + l.losses; }
    if (games == 0 || points <= 0 || points >= games) return false;
    double lo = -1000, hi = 5000;
    for (int i = 0; i < 100; ++i) {
        double mid = (lo + hi) / 2, exp = 0;
        for (auto &l : lv) exp += (l.wins + l.draws + l.losses) * Expected(mid - l.sfElo);
        (exp < points ? lo : hi) = mid;
    }
    elo = (lo + hi) / 2;
    // Standard error from the Fisher information of the logistic model
    double info = 0, k = std::log(10.0) / 400.0;
    for (auto &l : lv) { double p = Expected(elo - l.sfElo); info += (l.wins + l.draws + l.losses) * p * (1 - p) * k * k; }
    err95 = 1.96 / std::sqrt(info);
    return true;
}

// Performance against one level (clamped for 0% / 100%)
static double Performance(const LevelResult &l) {
    int n = l.wins + l.draws + l.losses;
    if (!n) return 0;
    double s = (l.wins + 0.5 * l.draws) / n;
    s = std::min(std::max(s, 0.01), 0.99);
    return l.sfElo - 400.0 * std::log10(1.0 / s - 1.0);
}

// ---------------------------------------------------------------- one game
enum class Outcome { EngineWin, Draw, EngineLoss };

struct GameRecord {
    Outcome outcome;
    std::string reason;
    std::vector<std::string> moves;
    int plies = 0;
    double avgDepth = 0;
};

static GameRecord PlayGame(UciProcess &sf, const EngineSettings &cfg, int sfMoveTime,
                           const std::string &opening, bool engineIsWhite) {
    GameRecord rec;
    GameState st = StartPosition();
    ClearTranspositionTable();
    UseTranspositionTable(cfg.useTT);
    g_stopRequested = false;
    sf.send("ucinewgame");
    sf.send("isready");
    sf.waitFor("readyok", 10000);

    auto finish = [&](Outcome o, const std::string &why) { rec.outcome = o; rec.reason = why; return rec; };
    auto engineLost = [&](bool whiteLost) { return (whiteLost == engineIsWhite) ? Outcome::EngineLoss : Outcome::EngineWin; };

    // Opening moves
    std::istringstream os(opening);
    std::string u;
    while (os >> u) {
        auto m = FromUci(st, u);
        if (m.first < 0) { std::cerr << "  opening move " << u << " is not legal in \"" << opening << "\", skipping the rest\n"; break; }
        rec.moves.push_back(u);
        MovePiece(st, m.first, m.second);
    }

    long depthSum = 0, depthCount = 0;
    while (true) {
        switch (GetEndGameResult(st)) {
            case EndGameResult::WhiteCheckmated: return finish(engineLost(true), "checkmate");
            case EndGameResult::BlackCheckmated: return finish(engineLost(false), "checkmate");
            case EndGameResult::Stalemate: return finish(Outcome::Draw, "stalemate");
            case EndGameResult::FiftyMoveRule: return finish(Outcome::Draw, "50-move rule");
            case EndGameResult::InsufficientMaterial: return finish(Outcome::Draw, "insufficient material");
            case EndGameResult::ThreefoldRepetition: return finish(Outcome::Draw, "threefold repetition");
            default: break;
        }
        if ((int)rec.moves.size() >= MAX_PLIES) return finish(Outcome::Draw, "move limit");
        rec.plies = (int)rec.moves.size();

        std::pair<int,int> mv;
        if (st.whiteToMove == engineIsWhite) {
            GameState copy = st;
            mv = RunEngine(cfg.type, copy, cfg.maxDepth, cfg.moveTimeMs, cfg.useBook, cfg.mcIterations);
            if (mv.first < 0) return finish(engineLost(st.whiteToMove), "your engine returned no move");
            if (FromUci(st, ToUci(st, mv)).first < 0) return finish(engineLost(st.whiteToMove), "your engine played an illegal move " + ToUci(st, mv));
            depthSum += g_lastCompletedDepth; ++depthCount;
        } else {
            std::string pos = "position startpos moves";
            for (auto &m : rec.moves) pos += " " + m;
            sf.send(pos);
            sf.send("go movetime " + std::to_string(sfMoveTime));
            std::string line = sf.waitFor("bestmove", sfMoveTime + 10000);
            if (line.empty()) return finish(engineLost(!engineIsWhite), "Stockfish did not answer");
            std::string best = line.substr(9, line.find(' ', 9) == std::string::npos ? std::string::npos : line.find(' ', 9) - 9);
            mv = FromUci(st, best);
            if (mv.first < 0) {
                std::cerr << "  ! Stockfish played " << best << ", which your move generator says is illegal.\n"
                          << "    Position: " << pos << "\n";
                return finish(Outcome::Draw, "move generator disagreed with Stockfish (" + best + ")");
            }
        }
        rec.moves.push_back(ToUci(st, mv));
        MovePiece(st, mv.first, mv.second);
        rec.plies = (int)rec.moves.size();
        rec.avgDepth = depthCount ? (double)depthSum / depthCount : 0;
    }
}

// ---------------------------------------------------------------- main
static std::string Now() {
    std::time_t t = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    return buf;
}

int main() {
    std::cout << "ChessFish5 Elo test vs Stockfish (" << STOCKFISH_PATH << ")\n";
    if (GAMES_PER_LEVEL % 2) std::cout << "Note: GAMES_PER_LEVEL is odd; the last opening is only played with one colour.\n";

    UciProcess sf(STOCKFISH_PATH);
    sf.send("uci");
    if (sf.waitFor("uciok", 10000).empty()) {
        std::cerr << "Could not start Stockfish at \"" << STOCKFISH_PATH << "\". Set STOCKFISH_PATH in elotest/settings.hpp.\n";
        return 1;
    }
    sf.send("setoption name Threads value 1");
    sf.send("setoption name Hash value 16");
    sf.send("setoption name UCI_LimitStrength value true");

    std::ofstream gamesLog;
    if (!GAMES_LOG.empty()) gamesLog.open(GAMES_LOG, std::ios::app);

    struct Summary { std::string name; std::vector<LevelResult> levels; bool ok; double elo, err; double depth; };
    std::vector<Summary> summaries;
    auto t0 = std::chrono::steady_clock::now();

    for (size_t c = 0; c < SUITE.size(); ++c) {
        const EngineSettings &cfg = SUITE[c];
        int sfTime = STOCKFISH_MOVETIME_MS > 0 ? STOCKFISH_MOVETIME_MS : std::max(10, cfg.moveTimeMs);
        std::cout << "\n=== [" << c + 1 << "/" << SUITE.size() << "] " << cfg.name << "  (" << EngineTypeToString(cfg.type)
                  << ", depth " << cfg.maxDepth << ", " << cfg.moveTimeMs << " ms, TT " << (cfg.useTT ? "on" : "off")
                  << ", book " << (cfg.useBook ? "on" : "off") << "; Stockfish " << sfTime << " ms/move)\n";
        Summary sum{cfg.name, {}, false, 0, 0, 0};
        double depthTotal = 0; int depthGames = 0;

        for (int sfElo : STOCKFISH_ELOS) {
            sf.send("setoption name UCI_Elo value " + std::to_string(sfElo));
            LevelResult lr; lr.sfElo = sfElo;
            for (int g = 0; g < GAMES_PER_LEVEL; ++g) {
                const std::string &opening = OPENINGS.empty() ? std::string() : OPENINGS[(g / 2) % OPENINGS.size()];
                bool engineWhite = (g % 2 == 0);
                GameRecord r = PlayGame(sf, cfg, sfTime, opening, engineWhite);
                if (r.outcome == Outcome::EngineWin) ++lr.wins; else if (r.outcome == Outcome::Draw) ++lr.draws; else ++lr.losses;
                if (r.avgDepth > 0) { depthTotal += r.avgDepth; ++depthGames; }

                const char *res = r.outcome == Outcome::Draw ? "1/2-1/2" : ((r.outcome == Outcome::EngineWin) == engineWhite ? "1-0" : "0-1");
                if (VERBOSE) {
                    std::printf("  vs SF %4d  game %3d/%d  %s  %-7s %-22s %3d moves  depth %.1f   [+%d =%d -%d]\n",
                                sfElo, g + 1, GAMES_PER_LEVEL, engineWhite ? "white" : "black", res, r.reason.c_str(),
                                (r.plies + 1) / 2, r.avgDepth, lr.wins, lr.draws, lr.losses);
                    std::fflush(stdout);
                }
                if (gamesLog) {
                    gamesLog << "[" << Now() << "] " << cfg.name << " vs Stockfish " << sfElo << " | "
                             << (engineWhite ? "ChessFish5 - Stockfish" : "Stockfish - ChessFish5") << " | " << res << " (" << r.reason << ")\n";
                    for (auto &m : r.moves) gamesLog << m << ' ';
                    gamesLog << "\n\n";
                }
            }
            int n = lr.wins + lr.draws + lr.losses;
            std::printf("  -> vs Stockfish %d: +%d =%d -%d, score %.1f%%, performance ~%.0f\n",
                        sfElo, lr.wins, lr.draws, lr.losses, n ? 100.0 * (lr.wins + 0.5 * lr.draws) / n : 0.0, Performance(lr));
            sum.levels.push_back(lr);
        }
        sum.ok = EstimateElo(sum.levels, sum.elo, sum.err);
        sum.depth = depthGames ? depthTotal / depthGames : 0;
        if (sum.ok) std::printf("  => Estimated Elo: %.0f  (95%% range %.0f to %.0f)\n", sum.elo, sum.elo - sum.err, sum.elo + sum.err);
        else std::printf("  => No estimate: every game was won or lost. Add a %s Stockfish level.\n",
                         sum.levels.empty() || sum.levels[0].wins == 0 ? "weaker" : "stronger");
        summaries.push_back(sum);

        if (!RESULTS_CSV.empty()) {
            std::ifstream exists(RESULTS_CSV);
            bool header = !exists.good();
            exists.close();
            std::ofstream csv(RESULTS_CSV, std::ios::app);
            if (header) csv << "time,name,engine,max_depth,move_ms,tt,book,stockfish_levels,games,wins,draws,losses,elo,elo_low95,elo_high95,avg_depth\n";
            int w = 0, d = 0, l = 0; std::string lv;
            for (auto &x : sum.levels) { w += x.wins; d += x.draws; l += x.losses; lv += (lv.empty() ? "" : " ") + std::to_string(x.sfElo); }
            csv << Now() << ",\"" << cfg.name << "\"," << EngineTypeToString(cfg.type) << ',' << cfg.maxDepth << ',' << cfg.moveTimeMs << ','
                << cfg.useTT << ',' << cfg.useBook << ",\"" << lv << "\"," << (w + d + l) << ',' << w << ',' << d << ',' << l << ',';
            if (sum.ok) csv << (long)std::lround(sum.elo) << ',' << (long)std::lround(sum.elo - sum.err) << ',' << (long)std::lround(sum.elo + sum.err);
            else csv << ",,";
            csv << ',' << sum.depth << "\n";
        }
    }

    double mins = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 60.0;
    std::printf("\n================ Summary (%.1f min) ================\n", mins);
    std::printf("%-28s %8s %16s %7s %9s\n", "Configuration", "Elo", "95% range", "Games", "Depth");
    for (auto &s : summaries) {
        int n = 0; for (auto &l : s.levels) n += l.wins + l.draws + l.losses;
        if (s.ok) std::printf("%-28s %8.0f %7.0f to %5.0f %7d %9.1f\n", s.name.c_str(), s.elo, s.elo - s.err, s.elo + s.err, n, s.depth);
        else std::printf("%-28s %8s %16s %7d %9.1f\n", s.name.c_str(), "n/a", "", n, s.depth);
    }
    if (!RESULTS_CSV.empty()) std::printf("\nResults appended to %s", RESULTS_CSV.c_str());
    if (!GAMES_LOG.empty()) std::printf(", games to %s", GAMES_LOG.c_str());
    std::printf("\n");
    return 0;
}
