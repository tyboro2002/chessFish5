// ChessFish5 Elo test: plays the configurations in settings.hpp against Stockfish and estimates
// an Elo rating for each. Build target: ChessFishEloTest. All settings are in settings.hpp.
//
// Your engine runs inside this program (same code as the GUI/UCI builds); Stockfish runs as a
// separate process. Your own move generator referees the games, and every Stockfish move is
// checked against it, so a disagreement between the two shows up as an error.
#include <cmath>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <regex>
#include <map>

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

// ---------------------------------------------------------------- output files and resume
// One games file and one results file per configuration (and parameter value), in a folder per
// test:  RESULTS_DIR/<ENGINE_VERSION and/or PARAM_NAME>/<configuration>[_<value>]_<GAMES_LOG>.
// No dates in the names: stopping and starting the test again continues in the same files.
static std::string FileSafe(std::string s) {
    for (char &c : s) if (!std::isalnum((unsigned char)c) && c != '-' && c != '_') c = (c == ' ' || c == ',' || c == '.') ? '-' : '_';
    std::string out; for (char c : s) if (!(c == '-' && !out.empty() && out.back() == '-')) out += c;
    while (!out.empty() && (out.back() == '-' || out.back() == '_')) out.pop_back();
    return out;
}
static bool IsSweep() { return !PARAM_NAME.empty() && !PARAM_VALUES.empty(); }
static std::filesystem::path TestFolder() {
    std::string name = ENGINE_VERSION;
    if (IsSweep()) name += (name.empty() ? "" : " ") + PARAM_NAME;
    std::filesystem::path dir = RESULTS_DIR.empty() ? std::filesystem::path(".") : std::filesystem::path(RESULTS_DIR);
    name = FileSafe(name);
    return name.empty() ? dir : dir / name;
}
static std::string RunFile(const std::string &cfgName, bool sweep, int value, const std::string &ending) {
    if (ending.empty()) return "";
    std::filesystem::path dir = TestFolder();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) { std::cerr << "Could not create \"" << dir.string() << "\" (" << ec.message() << ").\n"; return ""; }
    return (dir / (FileSafe(cfgName) + (sweep ? "_" + std::to_string(value) : "") + "_" + ending)).string();
}

// Games already in a configuration's games file, per Stockfish level, so a restarted test can
// skip what is done and continue an interrupted level at the next game.
struct PreviousGames { int games = 0, wins = 0, draws = 0, losses = 0; };
static std::map<int, PreviousGames> CountGames(const std::string &file, const std::string &cfgName) {
    std::map<int, PreviousGames> out;
    if (file.empty()) return out;
    std::ifstream in(file);
    const std::regex header(R"(\[\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\] (.+?) vs Stockfish (\d+) \| (ChessFish5 - Stockfish|Stockfish - ChessFish5) \| (1-0|0-1|1/2-1/2) \(.*)");
    std::string line;
    while (std::getline(in, line)) {
        size_t at = line.rfind("] "), open = at == std::string::npos ? std::string::npos : line.rfind('[', at);
        if (open == std::string::npos) continue;            // (a stopped run can glue a header to the previous line)
        std::smatch m; std::string h = line.substr(open);
        if (!std::regex_match(h, m, header) || m[1].str() != cfgName) continue;
        PreviousGames &p = out[std::stoi(m[2].str())];
        bool engineWhite = m[3].str() == "ChessFish5 - Stockfish";
        const std::string res = m[4].str();
        ++p.games;
        if (res == "1/2-1/2") ++p.draws; else if ((res == "1-0") == engineWhite) ++p.wins; else ++p.losses;
    }
    return out;
}

// ---------------------------------------------------------------- main
static std::string Now() {
    std::time_t t = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    return buf;
}

int main() {
    std::cout << "ChessFish5 Elo test vs Stockfish (" << STOCKFISH_PATH << ")"
              << (ENGINE_VERSION.empty() ? std::string() : ", engine version \"" + ENGINE_VERSION + "\"") << "\n";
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

    std::cout << "Results folder: " << TestFolder().string() << "\n";
    // Parameter sweep: every configuration of SUITE is played once for each value in PARAM_VALUES
    // (all values of one configuration after each other, so the first curves are ready early).
    struct Run { size_t cfg; bool sweep; int value; std::string label; };
    std::vector<Run> runs;
    const bool sweep = IsSweep();
    for (size_t c = 0; c < SUITE.size(); ++c) {
        if (!sweep) { runs.push_back({c, false, 0, ENGINE_VERSION}); continue; }
        for (int v : PARAM_VALUES)
            runs.push_back({c, true, v, (ENGINE_VERSION.empty() ? std::string() : ENGINE_VERSION + ", ") + PARAM_NAME + " " + std::to_string(v)});
    }
    if (sweep) std::cout << "Parameter sweep: " << PARAM_NAME << " = " << [&] { std::string s; for (int v : PARAM_VALUES) s += (s.empty() ? "" : ", ") + std::to_string(v); return s; }()
                         << " (" << runs.size() << " runs of " << STOCKFISH_ELOS.size() * GAMES_PER_LEVEL << " games)\n";

    struct Summary { std::string name, label; bool sweep; int value; std::vector<LevelResult> levels; bool ok; double elo, err; double depth; };
    std::vector<Summary> summaries;
    auto t0 = std::chrono::steady_clock::now();

    for (size_t ri = 0; ri < runs.size(); ++ri) {
        const Run &run = runs[ri];
        const EngineSettings &cfg = SUITE[run.cfg];
        if (run.sweep) ApplyParameter(run.value);
        int sfTime = STOCKFISH_MOVETIME_MS > 0 ? STOCKFISH_MOVETIME_MS : std::max(10, cfg.moveTimeMs);
        std::cout << "\n=== [" << ri + 1 << "/" << runs.size() << "] " << cfg.name << (run.sweep ? "  [" + run.label + "]" : std::string())
                  << "  (" << EngineTypeToString(cfg.type) << ", depth " << cfg.maxDepth << ", " << cfg.moveTimeMs << " ms, TT " << (cfg.useTT ? "on" : "off")
                  << ", book " << (cfg.useBook ? "on" : "off") << "; Stockfish " << sfTime << " ms/move)\n";
        Summary sum{cfg.name, run.label, run.sweep, run.value, {}, false, 0, 0, 0};
        double depthTotal = 0; int depthGames = 0;
        const std::string gamesPath = RunFile(cfg.name, run.sweep, run.value, GAMES_LOG);
        const std::string csvPath = RunFile(cfg.name, run.sweep, run.value, RESULTS_CSV);
        const std::map<int, PreviousGames> previous = RESUME ? CountGames(gamesPath, cfg.name) : std::map<int, PreviousGames>{};
        std::ofstream gamesLog;   // opened when the first new game is written
        bool playedHere = false;

        for (int sfElo : STOCKFISH_ELOS) {
            sf.send("setoption name UCI_Elo value " + std::to_string(sfElo));
            LevelResult lr; lr.sfElo = sfElo;
            int firstGame = 0;
            if (auto it = previous.find(sfElo); it != previous.end()) {
                const PreviousGames &p = it->second;
                lr.wins = p.wins; lr.draws = p.draws; lr.losses = p.losses;
                firstGame = std::min(p.games, GAMES_PER_LEVEL);
                if (firstGame >= GAMES_PER_LEVEL) {
                    std::printf("  vs SF %4d  already played: +%d =%d -%d\n", sfElo, lr.wins, lr.draws, lr.losses);
                    sum.levels.push_back(lr);
                    continue;
                }
                std::printf("  vs SF %4d  continuing at game %d (+%d =%d -%d so far)\n", sfElo, firstGame + 1, lr.wins, lr.draws, lr.losses);
            }
            for (int g = firstGame; g < GAMES_PER_LEVEL; ++g) {
                const std::string &opening = OPENINGS.empty() ? std::string() : OPENINGS[(g / 2) % OPENINGS.size()];
                bool engineWhite = (g % 2 == 0);
                if (run.sweep) ApplyParameter(run.value); // set again before every game, in case anything reset it
                GameRecord r = PlayGame(sf, cfg, sfTime, opening, engineWhite);
                playedHere = true;
                if (!gamesLog.is_open() && !gamesPath.empty()) {
                    gamesLog.open(gamesPath, std::ios::app);
                    if (!gamesLog) std::cerr << "Could not open " << gamesPath << " for writing.\n";
                }
                if (r.outcome == Outcome::EngineWin) ++lr.wins; else if (r.outcome == Outcome::Draw) ++lr.draws; else ++lr.losses;
                if (r.avgDepth > 0) { depthTotal += r.avgDepth; ++depthGames; }

                const char *res = r.outcome == Outcome::Draw ? "1/2-1/2" : ((r.outcome == Outcome::EngineWin) == engineWhite ? "1-0" : "0-1");
                if (VERBOSE) {
                    std::printf("  vs SF %4d  game %3d/%d  %s  %-7s %-22s %3d moves  depth %.1f   [+%d =%d -%d]\n",
                                sfElo, g + 1, GAMES_PER_LEVEL, engineWhite ? "white" : "black", res, r.reason.c_str(),
                                (r.plies + 1) / 2, r.avgDepth, lr.wins, lr.draws, lr.losses);
                    std::fflush(stdout);
                }
                if (gamesLog.is_open()) {
                    gamesLog << "[" << Now() << "] " << cfg.name << " vs Stockfish " << sfElo << " | "
                             << (engineWhite ? "ChessFish5 - Stockfish" : "Stockfish - ChessFish5") << " | " << res << " (" << r.reason << ")"
                             << (run.label.empty() ? std::string() : " | version: " + run.label) << "\n";
                    for (auto &m : r.moves) gamesLog << m << ' ';
                    gamesLog << "\n\n" << std::flush; // write now, so a stopped run keeps every finished game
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

        if (!playedHere) std::printf("  (already complete: nothing new played)\n");
        if (!csvPath.empty() && playedHere) {
            std::ifstream exists(csvPath);
            bool header = !exists.good();
            exists.close();
            std::ofstream csv(csvPath, std::ios::app);
            if (header) csv << "time,name,engine,max_depth,move_ms,tt,book,stockfish_levels,games,wins,draws,losses,elo,elo_low95,elo_high95,avg_depth,version\n";
            int w = 0, d = 0, l = 0; std::string lv;
            for (auto &x : sum.levels) { w += x.wins; d += x.draws; l += x.losses; lv += (lv.empty() ? "" : " ") + std::to_string(x.sfElo); }
            csv << Now() << ",\"" << cfg.name << "\"," << EngineTypeToString(cfg.type) << ',' << cfg.maxDepth << ',' << cfg.moveTimeMs << ','
                << cfg.useTT << ',' << cfg.useBook << ",\"" << lv << "\"," << (w + d + l) << ',' << w << ',' << d << ',' << l << ',';
            if (sum.ok) csv << (long)std::lround(sum.elo) << ',' << (long)std::lround(sum.elo - sum.err) << ',' << (long)std::lround(sum.elo + sum.err);
            else csv << ",,";
            csv << ',' << sum.depth << ",\"" << run.label << "\"\n"; // version: last column
        }
    }
    if (sweep) ApplyParameter(PARAM_VALUES.front()); // leave the engine in a defined state

    double mins = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 60.0;
    std::printf("\n================ Summary (%.1f min) ================\n", mins);
    std::printf("%-28s %-22s %8s %16s %7s %9s\n", "Configuration", sweep ? PARAM_NAME.c_str() : "", "Elo", "95% range", "Games", "Depth");
    for (auto &s : summaries) {
        int n = 0; for (auto &l : s.levels) n += l.wins + l.draws + l.losses;
        std::string val = s.sweep ? std::to_string(s.value) : std::string();
        if (s.ok) std::printf("%-28s %-22s %8.0f %7.0f to %5.0f %7d %9.1f\n", s.name.c_str(), val.c_str(), s.elo, s.elo - s.err, s.elo + s.err, n, s.depth);
        else std::printf("%-28s %-22s %8s %16s %7d %9.1f\n", s.name.c_str(), val.c_str(), "n/a", "", n, s.depth);
    }
    if (sweep) { // best value per configuration (highest estimate; see viewer.html for how sure that is)
        std::printf("\nBest %s per configuration (open viewer.html for error bars and a fitted curve):\n", PARAM_NAME.c_str());
        for (auto &cfg : SUITE) {
            const Summary *best = nullptr;
            for (auto &s : summaries) if (s.name == cfg.name && s.ok && (!best || s.elo > best->elo)) best = &s;
            if (best) std::printf("  %-28s %d  (Elo %.0f +-%.0f)\n", cfg.name.c_str(), best->value, best->elo, best->err);
        }
    }
    std::printf("\nResults are in %s (one games and one results file per configuration).\n"
                "Open elotest/viewer.html and drop that folder's files in to see them.\n", TestFolder().string().c_str());
    return 0;
}
