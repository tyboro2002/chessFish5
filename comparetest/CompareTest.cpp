// ChessFish5 compare test: plays one version of your engine against others and estimates the
// Elo difference. Build target: ChessFishCompareTest. Settings: settings.hpp.
//
// Versions are Git tags/branches/commits, built on demand into versions/chessfish-<name> by
// comparetest/build_version.sh. Both sides are UCI programs, so they are treated exactly the same.
// Your own move generator referees: it checks every move, detects mate, stalemate and the draw
// rules, and scores the game. Every match is played at each time control in TIME_CONTROLS; each
// time control has its own results subfolder (100ms/, depth5/, ...).
#include <atomic>
#include <cstdlib>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "../Board.h"
#include "../move_generation/General.h"
#include "../moving/General.h"
#include "../elotest/UciProcess.h"
#include "settings.hpp"

using namespace comparetest;
namespace fs = std::filesystem;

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

// ---------------------------------------------------------------- statistics
struct Tally { int wins = 0, draws = 0, losses = 0; int games() const { return wins + draws + losses; } };

static double ScoreToElo(double s) { return -400.0 * std::log10(1.0 / s - 1.0); }
static double EloToScore(double e) { return 1.0 / (1.0 + std::pow(10.0, -e / 400.0)); }

// Elo difference (current minus opponent) with a 95% range; false if no finite estimate yet
static bool EloDiff(const Tally &t, double &elo, double &lo, double &hi) {
    int n = t.games();
    if (n == 0) return false;
    double m = (t.wins + 0.5 * t.draws) / n;
    if (m <= 0.0 || m >= 1.0) return false;
    double var = (t.wins * (1 - m) * (1 - m) + t.draws * (0.5 - m) * (0.5 - m) + t.losses * m * m) / n;
    double se = std::sqrt(var / n);
    elo = ScoreToElo(m);
    lo = ScoreToElo(std::max(1e-6, m - 1.96 * se));
    hi = ScoreToElo(std::min(1 - 1e-6, m + 1.96 * se));
    return true;
}

// Log-likelihood ratio of "current is ELO1 better" against "current is ELO0 better"
// (normal approximation of the game scores, as used by most engine testing tools)
static double Llr(const Tally &t) {
    int n = t.games();
    if (n < 2) return 0.0;
    double m = (t.wins + 0.5 * t.draws) / n;
    double var = (t.wins * (1 - m) * (1 - m) + t.draws * (0.5 - m) * (0.5 - m) + t.losses * m * m) / n;
    if (var <= 1e-9) {
        // Every game had the same result (e.g. 12 wins out of 12): the spread is zero and the
        // formula can't be used. Add one virtual draw (all wins or all losses) or one virtual win
        // and loss (all draws), so it still gives a finite answer.
        Tally t2 = t;
        if (t.draws == n) { t2.wins++; t2.losses++; } else t2.draws++;
        int n2 = t2.games();
        m = (t2.wins + 0.5 * t2.draws) / n2;
        var = (t2.wins * (1 - m) * (1 - m) + t2.draws * (0.5 - m) * (0.5 - m) + t2.losses * m * m) / n2;
    }
    double s0 = EloToScore(SPRT_ELO0), s1 = EloToScore(SPRT_ELO1);
    return n * (s1 - s0) * (2 * m - s0 - s1) / (2 * var);
}
static double LlrLower() { return std::log(SPRT_BETA / (1 - SPRT_ALPHA)); }
static double LlrUpper() { return std::log((1 - SPRT_BETA) / SPRT_ALPHA); }

static std::string Summary(const Tally &t) {
    char buf[200];
    double elo, lo, hi;
    double score = t.games() ? 100.0 * (t.wins + 0.5 * t.draws) / t.games() : 0.0;
    // very lopsided scores give range ends that mean nothing exact: show them as beyond +-1000
    auto bound = [](double x) { char b[24]; if (std::fabs(x) >= 1000) std::snprintf(b, sizeof b, x > 0 ? "> +1000" : "< -1000"); else std::snprintf(b, sizeof b, "%+.0f", x); return std::string(b); };
    if (EloDiff(t, elo, lo, hi)) {
        if (std::fabs(elo) < 0.5) elo = 0; // no "-0"
        std::snprintf(buf, sizeof buf, "+%d =%d -%d  score %.1f%%  Elo %+.0f (95%%: %s to %s)", t.wins, t.draws, t.losses, score, elo, bound(lo).c_str(), bound(hi).c_str());
    } else
        std::snprintf(buf, sizeof buf, "+%d =%d -%d  score %.1f%%  Elo n/a yet", t.wins, t.draws, t.losses, score);
    std::string s = buf;
    if (USE_SPRT) { std::snprintf(buf, sizeof buf, "  LLR %.2f [%.2f, %.2f]", Llr(t), LlrLower(), LlrUpper()); s += buf; }
    return s;
}

// ---------------------------------------------------------------- versions
static std::string RunCapture(const std::string &cmd) {
    std::string out;
    if (FILE *f = popen(cmd.c_str(), "r")) {
        char buf[256];
        while (std::fgets(buf, sizeof buf, f)) out += buf;
        pclose(f);
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.pop_back();
    return out;
}
static std::string Quote(const std::string &s) { std::string q = "'"; for (char c : s) q += (c == '\'' ? std::string("'\\''") : std::string(1, c)); return q + "'"; }

struct Prepared {
    std::string name;   // short ID, e.g. "pp"
    std::string id;     // name@commit, used in file names, e.g. "pp@c817bcd"
    std::string path;   // the program to run
    std::string ref, commit, label, subject; // for versions.csv (shown by the viewer)
    std::string options;                     // UCI options sent before every game
    bool ok = false;
};

// Find the commit a version's ref points to, build it if its binary is missing or was built
// from another commit, and return where it is.
static Prepared PrepareVersion(const Version &v) {
    Prepared p;
    p.name = v.name.empty() ? (v.ref.empty() ? "working" : v.ref) : v.name;
    p.ref = v.ref;
    p.label = v.label;
    p.options = v.options;
    if (v.ref.empty()) {
        p.subject = "Code in the project folder (uncommitted changes included)";
        p.id = p.name + "@working";
        p.path = WORKING_ENGINE;
        p.ok = !p.path.empty() && fs::exists(p.path);
        if (!p.ok) std::cerr << "  The current code's ChessFish5UCI was not found (" << p.path << ").\n";
        return p;
    }
    const std::string git = "git -C " + Quote(PROJECT_DIR) + " ";
    std::string commit = RunCapture(git + "rev-parse --verify --quiet " + Quote(v.ref + "^{commit}") + " 2>/dev/null");
    if (commit.size() < 7) {
        std::cerr << "  \"" << v.ref << "\" is not a tag, branch or commit in " << PROJECT_DIR
                  << " (a branch only on GitHub is \"origin/" << v.ref << "\").\n";
        return p;
    }
    p.id = p.name + "@" + commit.substr(0, 7);
    p.commit = commit;
    p.subject = RunCapture(git + "log -1 --format=%s " + Quote(commit) + " 2>/dev/null");
    std::string file = p.name;
    for (char &c : file) if (c == '/') c = '-';
    p.path = (fs::path(PROJECT_DIR) / "versions" / ("chessfish-" + file)).string();
    std::string built;
    { std::ifstream in(p.path + ".commit"); std::getline(in, built); }
    // Same commit already built under another name (e.g. a parameter sweep of one version)? Reuse it.
    if (!fs::exists(p.path) || built != commit) {
        std::error_code ec;
        for (auto &e : fs::directory_iterator(fs::path(PROJECT_DIR) / "versions", ec)) {
            if (e.path().extension() != ".commit") continue;
            std::string c; { std::ifstream in(e.path()); std::getline(in, c); }
            fs::path bin = e.path(); bin.replace_extension("");
            if (c == commit && fs::exists(bin)) { p.path = bin.string(); built = commit; break; }
        }
    }
    if (!fs::exists(p.path) || built != commit) {
        std::cout << "  Building " << p.name << " from " << v.ref << " (" << commit.substr(0, 7) << ")"
                  << (fs::exists(p.path) ? ": it points to a new commit" : "") << "...\n" << std::flush;
        std::string script = (fs::path(PROJECT_DIR) / "comparetest" / "build_version.sh").string();
        int rc = std::system(("bash " + Quote(script) + " " + Quote(commit) + " " + Quote(p.name) + " > /tmp/chessfish-build.log 2>&1").c_str());
        { std::ifstream in(p.path + ".commit"); std::getline(in, built); }
        if (rc != 0 || built != commit) {
            std::cerr << "  Building " << p.name << " failed; see /tmp/chessfish-build.log\n";
            return p;
        }
    }
    p.ok = true;
    return p;
}

// "A=1; B=two" -> {{"A","1"},{"B","two"}}
static std::vector<std::pair<std::string, std::string>> ParseOptions(const std::string &s) {
    std::vector<std::pair<std::string, std::string>> out;
    std::stringstream ss(s);
    std::string item;
    auto trim = [](std::string x) { size_t a = x.find_first_not_of(" \t"), b = x.find_last_not_of(" \t"); return a == std::string::npos ? std::string() : x.substr(a, b - a + 1); };
    while (std::getline(ss, item, ';')) {
        size_t eq = item.find('=');
        std::string k = trim(item.substr(0, eq)), v = eq == std::string::npos ? "" : trim(item.substr(eq + 1));
        if (!k.empty()) out.push_back({k, v});
    }
    return out;
}

// ---------------------------------------------------------------- time controls
// Folder name of a time control: "100ms" or "depth5"
static std::string TcLabel(const TimeControl &tc) {
    return tc.moveTimeMs > 0 ? std::to_string(tc.moveTimeMs) + "ms" : "depth" + std::to_string(tc.depth);
}
static std::string TcText(const TimeControl &tc) {
    return tc.moveTimeMs > 0 ? std::to_string(tc.moveTimeMs) + " ms per move" : "fixed depth " + std::to_string(tc.depth);
}
static int TcGames(const TimeControl &tc) { return tc.maxGames > 0 ? tc.maxGames : GAMES; }
static TimeControl g_tc{100}; // the time control being played now

// Start an engine process and set it up for the current time control (and its own options)
static bool SetUpEngine(UciProcess &e, const std::string &options) {
    e.send("uci");
    if (e.waitFor("uciok", 10000).empty()) return false;
    if (g_tc.moveTimeMs > 0) {
        e.send("setoption name Engine value MinimaxIterative");
        e.send("setoption name Depth value 64");   // no depth cap: the time per move decides (all versions alike)
    } else {
        e.send("setoption name Engine value Minimax");
        e.send("setoption name Depth value " + std::to_string(g_tc.depth));
    }
    for (auto &[k, v] : ParseOptions(options)) e.send("setoption name " + k + " value " + v); // after the defaults, so they win
    e.send("isready");
    return !e.waitFor("readyok", 10000).empty();
}

static std::string Go() {
    return g_tc.moveTimeMs > 0 ? "go movetime " + std::to_string(g_tc.moveTimeMs) : "go depth " + std::to_string(g_tc.depth);
}
static int MoveTimeout() { return g_tc.moveTimeMs > 0 ? g_tc.moveTimeMs * 3 + 10000 : 300000; }

// ---------------------------------------------------------------- one game
enum class Outcome { CurrentWin, Draw, CurrentLoss };
struct GameRecord { Outcome outcome; std::string reason; std::vector<std::string> moves; };

static GameRecord PlayGame(UciProcess &cur, UciProcess &opp, const std::string &curName, const std::string &oppName,
                           const std::string &opening, bool currentWhite) {
    GameRecord rec;
    GameState st = StartPosition();
    for (UciProcess *e : {&cur, &opp}) { e->send("ucinewgame"); e->send("isready"); e->waitFor("readyok", 10000); }

    auto finish = [&](Outcome o, const std::string &why) { rec.outcome = o; rec.reason = why; return rec; };
    auto lost = [&](bool whiteLost) { return (whiteLost == currentWhite) ? Outcome::CurrentLoss : Outcome::CurrentWin; };

    std::istringstream os(opening);
    std::string u;
    while (os >> u) {
        auto m = FromUci(st, u);
        if (m.first < 0) { std::cerr << "  opening move " << u << " is not legal in \"" << opening << "\", skipping the rest\n"; break; }
        rec.moves.push_back(u);
        MovePiece(st, m.first, m.second);
    }

    while (true) {
        switch (GetEndGameResult(st)) {
            case EndGameResult::WhiteCheckmated: return finish(lost(true), "checkmate");
            case EndGameResult::BlackCheckmated: return finish(lost(false), "checkmate");
            case EndGameResult::Stalemate: return finish(Outcome::Draw, "stalemate");
            case EndGameResult::FiftyMoveRule: return finish(Outcome::Draw, "50-move rule");
            case EndGameResult::InsufficientMaterial: return finish(Outcome::Draw, "insufficient material");
            case EndGameResult::ThreefoldRepetition: return finish(Outcome::Draw, "threefold repetition");
            default: break;
        }
        if ((int)rec.moves.size() >= MAX_PLIES) return finish(Outcome::Draw, "move limit");

        bool currentToMove = (st.whiteToMove == currentWhite);
        UciProcess &e = currentToMove ? cur : opp;
        const std::string who = currentToMove ? curName : oppName;
        std::string pos = "position startpos moves";
        for (auto &m : rec.moves) pos += " " + m;
        e.send(pos);
        e.send(Go());
        std::string line = e.waitFor("bestmove", MoveTimeout());
        if (line.empty()) return finish(lost(st.whiteToMove), who + " did not answer");
        std::istringstream ls(line);
        std::string tag, best;
        ls >> tag >> best;
        auto mv = FromUci(st, best);
        if (mv.first < 0) return finish(lost(st.whiteToMove), who + " played an illegal move " + best);
        rec.moves.push_back(ToUci(st, mv));
        MovePiece(st, mv.first, mv.second);
    }
}

// ---------------------------------------------------------------- files and resume
static std::string FileSafe(std::string s) {
    for (char &c : s) if (!std::isalnum((unsigned char)c) && c != '-' && c != '_' && c != '@') c = '-';
    return s;
}
static std::string Now() {
    std::time_t t = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    return buf;
}
// comparetest/results, or the RUN_FOLDER subfolder of it
static fs::path RunDir() {
    fs::path dir = RESULTS_DIR.empty() ? fs::path(".") : fs::path(RESULTS_DIR);
    return RUN_FOLDER.empty() ? dir : dir / RUN_FOLDER;
}
static std::string PairName(const Prepared &a, const Prepared &b) { return FileSafe(a.id) + "-vs-" + FileSafe(b.id); }

// Time control written in a match's _results.csv (last line), e.g. "100ms"; "" if there is none
static std::string TcInCsv(const fs::path &csv) {
    std::ifstream in(csv);
    std::string line, head, last;
    std::getline(in, head);
    while (std::getline(in, line)) if (!line.empty() && line != "\r") last = line;
    if (last.empty()) return "";
    // columns: time,challenger,opponent,move_ms,depth,...
    std::vector<std::string> f; std::string cur; bool q = false;
    for (char c : last) { if (c == '"') q = !q; else if (c == ',' && !q) { f.push_back(cur); cur.clear(); } else cur += c; }
    f.push_back(cur);
    if (f.size() < 5) return "";
    try {
        int ms = std::stoi(f[3]), depth = std::stoi(f[4]);
        return ms > 0 ? std::to_string(ms) + "ms" : "depth" + std::to_string(depth);
    } catch (...) { return ""; }
}

// The folder for a match's files at the current time control: <RUN_FOLDER>/<time control>/.
// Games played before time controls existed are directly in <RUN_FOLDER>/. Such a match is
// continued there if it was played at this time control: its _results.csv says which one; a
// match without one counts as the first time control in TIME_CONTROLS.
static fs::path MatchDir(const Prepared &a, const Prepared &b, bool *legacyOut = nullptr) {
    const std::string pair = PairName(a, b), label = TcLabel(g_tc);
    fs::path dir = RunDir() / label;
    if (legacyOut) *legacyOut = false;
    if (!fs::exists(dir / (pair + "_games.txt")) && fs::exists(RunDir() / (pair + "_games.txt"))) {
        std::string old = TcInCsv(RunDir() / (pair + "_results.csv"));
        if (old.empty()) old = TcLabel(TIME_CONTROLS.front());
        if (old == label) { dir = RunDir(); if (legacyOut) *legacyOut = true; }
    }
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}
static fs::path ResultsFile(const Prepared &a, const Prepared &b, const std::string &ending) {
    return MatchDir(a, b) / (PairName(a, b) + "_" + ending);
}

// Games already played (by game number), so a restarted test skips them
static std::map<int, Outcome> PreviousGames(const fs::path &file, const std::string &curName) {
    std::map<int, Outcome> out;
    std::ifstream in(file);
    const std::regex header(R"(\[[^\]]+\] game (\d+) \| (.+) - (.+) \| (1-0|0-1|1/2-1/2) .*)");
    std::string line;
    while (std::getline(in, line)) {
        std::smatch m;
        if (!std::regex_match(line, m, header)) continue;
        int g = std::stoi(m[1].str());
        bool currentWhite = m[2].str() == curName;
        std::string res = m[4].str();
        out[g] = res == "1/2-1/2" ? Outcome::Draw : ((res == "1-0") == currentWhite ? Outcome::CurrentWin : Outcome::CurrentLoss);
    }
    return out;
}

// ---------------------------------------------------------------- main
// ---------------------------------------------------------------- one match
// Plays (or continues) one match of up to GAMES games: `chal` against `opp`. Returns the score
// from chal's point of view; `verdict` gets the SPRT outcome.
enum class Verdict { Passed, Failed, Open };
static Tally PlayMatch(const Prepared &chal, const Prepared &opp, std::string &verdict, Verdict &kind) {
    std::cout << "  " << chal.id << " vs " << opp.id << ", " << TcText(g_tc) << "\n";
    bool legacy = false;
    const fs::path dir = MatchDir(chal, opp, &legacy);
    const fs::path gamesPath = dir / (PairName(chal, opp) + "_games.txt");
    const bool csvExisted = fs::exists(dir / (PairName(chal, opp) + "_results.csv"));
    if (legacy) std::cout << "  (continuing the games played before time controls existed, in " << gamesPath.parent_path().string() << ")\n";
    const int maxGames = TcGames(g_tc);
    kind = Verdict::Open;
    std::map<int, Outcome> done = RESUME ? PreviousGames(gamesPath, chal.name) : std::map<int, Outcome>{};
    Tally tally;
    for (auto &[g, o] : done) (o == Outcome::CurrentWin ? tally.wins : o == Outcome::Draw ? tally.draws : tally.losses)++;
    if (!done.empty()) std::cout << "  Continuing: " << done.size() << " games already played: " << Summary(tally) << "\n";

    std::mutex mtx;
    int playedNow = 0; // games played in this run (a rerun that plays nothing writes no summary)
    std::atomic<int> next{0};
    std::atomic<bool> stop{false};
    auto decided = [&]() -> bool {
        if (!USE_SPRT) return false;
        double llr = Llr(tally);
        if (llr >= LlrUpper()) { verdict = "PASSED: " + chal.name + " is better than " + opp.name; kind = Verdict::Passed; return true; }
        if (llr <= LlrLower()) { verdict = "FAILED: " + chal.name + " is not better than " + opp.name; kind = Verdict::Failed; return true; }
        return false;
    };
    if (decided()) stop = true;
    std::ofstream log(gamesPath, std::ios::app);

    auto worker = [&]() {
        UciProcess cur(chal.path), op(opp.path);
        if (!SetUpEngine(cur, chal.options) || !SetUpEngine(op, opp.options)) {
            std::lock_guard<std::mutex> lock(mtx);
            std::cerr << "  Could not start the engines.\n";
            stop = true;
            return;
        }
        while (!stop) {
            int g = next++;
            if (g >= maxGames) break;
            if (done.count(g + 1)) continue;
            const std::string &opening = OPENINGS.empty() ? std::string() : OPENINGS[(g / 2) % OPENINGS.size()];
            bool currentWhite = (g % 2 == 0);
            GameRecord r = PlayGame(cur, op, chal.name, opp.name, opening, currentWhite);

            std::lock_guard<std::mutex> lock(mtx);
            if (stop) break; // decided while this game was running: don't count it
            (r.outcome == Outcome::CurrentWin ? tally.wins : r.outcome == Outcome::Draw ? tally.draws : tally.losses)++;
            ++playedNow;
            const char *res = r.outcome == Outcome::Draw ? "1/2-1/2" : ((r.outcome == Outcome::CurrentWin) == currentWhite ? "1-0" : "0-1");
            log << "[" << Now() << "] game " << g + 1 << " | " << (currentWhite ? chal.name + " - " + opp.name : opp.name + " - " + chal.name)
                << " | " << res << " (" << r.reason << ")\n";
            for (auto &m : r.moves) log << m << ' ';
            log << "\n\n" << std::flush;
            if (VERBOSE || tally.games() % 10 == 0)
                std::printf("  game %4d  %s %-5s %-7s %-24s %3d moves | %s\n", g + 1, chal.name.c_str(), currentWhite ? "white" : "black",
                            res, r.reason.c_str(), (int)(r.moves.size() + 1) / 2, Summary(tally).c_str());
            std::fflush(stdout);
            if (decided()) stop = true;
        }
    };
    std::vector<std::thread> threads;
    for (int i = 0; i < std::max(1, CONCURRENCY); ++i) threads.emplace_back(worker);
    for (auto &t : threads) t.join();

    if (verdict.empty()) verdict = USE_SPRT ? "not decided yet: play more games (raise GAMES) for a clear answer" : "done";
    std::cout << "  => " << Summary(tally) << "\n  => " << verdict << "\n";

    // A rerun that plays nothing writes no summary, except for a match from before time controls
    // without one: that line records which time control its games were played at.
    if (playedNow == 0 && !(legacy && !csvExisted)) return tally;
    fs::path csvPath = dir / (PairName(chal, opp) + "_results.csv");
    bool header = !fs::exists(csvPath);
    std::ofstream csv(csvPath, std::ios::app);
    if (header) csv << "time,challenger,opponent,move_ms,depth,games,wins,draws,losses,elo,elo_low95,elo_high95,verdict\n";
    double elo = 0, lo = 0, hi = 0;
    bool ok = EloDiff(tally, elo, lo, hi);
    csv << Now() << ",\"" << chal.id << "\",\"" << opp.id << "\"," << g_tc.moveTimeMs << ',' << (g_tc.moveTimeMs > 0 ? 0 : g_tc.depth) << ','
        << tally.games() << ',' << tally.wins << ',' << tally.draws << ',' << tally.losses << ',';
    if (ok) csv << std::lround(elo) << ',' << std::lround(lo) << ',' << std::lround(hi);
    else csv << ",,";
    csv << ",\"" << verdict << "\"\n";
    return tally;
}

// ---------------------------------------------------------------- versions.csv
// One line per version that ever played (id, name, ref, commit, label, commit message), so the
// viewer can show readable names. Rows of versions not in this run are kept; rows of versions in
// it are updated (a changed label replaces the old one).
static std::string CsvField(const std::string &s) { std::string o = "\""; for (char c : s) { if (c == '"') o += '"'; if (c != '\n' && c != '\r') o += c; } return o + "\""; }
static std::vector<std::string> CsvSplit(const std::string &line) {
    std::vector<std::string> out; std::string cur; bool q = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (q) { if (c == '"') { if (i + 1 < line.size() && line[i + 1] == '"') { cur += '"'; ++i; } else q = false; } else cur += c; }
        else if (c == '"') q = true;
        else if (c == ',') { out.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    out.push_back(cur);
    return out;
}
static void WriteVersionsCsv(const std::vector<Prepared> &versions) {
    fs::path dir = RunDir();
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::path file = dir / "versions.csv";
    std::map<std::string, std::string> rows; // id -> line
    { std::ifstream in(file); std::string line; bool first = true;
      while (std::getline(in, line)) { if (first) { first = false; continue; } auto f = CsvSplit(line); if (!f.empty() && !f[0].empty()) rows[f[0]] = line; } }
    for (const Prepared &p : versions)
        if (p.ok) rows[p.id] = CsvField(p.id) + "," + CsvField(p.name) + "," + CsvField(p.ref) + "," + CsvField(p.commit) + "," + CsvField(p.label) + "," + CsvField(p.subject) + "," + CsvField(p.options);
    std::ofstream out(file);
    out << "id,name,ref,commit,label,description,options\n";
    for (auto &[id, line] : rows) out << line << "\n";
}

// ---------------------------------------------------------------- ranking
// One Elo per version from all matches together (maximum likelihood, first version = 0).
// Each pair gets one virtual draw so a version that won or lost everything still gets a number.
struct Played { int a, b; Tally t; };
static std::vector<double> Ranking(size_t n, const std::vector<Played> &ms) {
    std::vector<double> r(n, 0.0);
    const double k = std::log(10.0) / 400.0;
    for (int it = 0; it < 2000; ++it) {
        double change = 0;
        for (size_t v = 1; v < n; ++v) {
            double grad = 0, info = 0;
            for (const Played &m : ms) {
                if ((size_t)m.a != v && (size_t)m.b != v) continue;
                double games = m.t.games() + 1, points = m.t.wins + 0.5 * m.t.draws + 0.5;
                if ((size_t)m.b == v) points = games - points;
                double other = r[(size_t)m.a == v ? m.b : m.a];
                double e = EloToScore(r[v] - other);
                grad += points - games * e;
                info += games * e * (1 - e) * k;
            }
            if (info <= 0) continue;
            double step = std::max(-100.0, std::min(100.0, grad / info));
            r[v] += step;
            change = std::max(change, std::fabs(step));
        }
        if (change < 0.01) break;
    }
    return r;
}

// ---------------------------------------------------------------- main
static void PrintRanking(const std::vector<Prepared> &versions, const std::vector<Played> &played) {
    std::vector<double> r = Ranking(versions.size(), played);
    std::vector<int> order;
    for (size_t v = 0; v < versions.size(); ++v) {
        bool any = false; for (auto &p : played) any |= (size_t)p.a == v || (size_t)p.b == v;
        if (any) order.push_back((int)v);
    }
    std::sort(order.begin(), order.end(), [&](int x, int y) { return r[x] > r[y]; });
    std::cout << "Ranking (Elo relative to " << versions[0].name << ", from all matches at this time control):\n";
    for (size_t i = 0; i < order.size(); ++i) {
        int games = 0; for (auto &p : played) if (p.a == order[i] || p.b == order[i]) games += p.t.games();
        std::printf("  %zu. %-12s %+6.0f   (%d games)\n", i + 1, versions[order[i]].name.c_str(), r[order[i]] - r[0], games);
    }
}

int main() {
    if (VERSIONS.size() < 2) { std::cerr << "Put at least two versions in VERSIONS in comparetest/settings.hpp.\n"; return 1; }
    if (TIME_CONTROLS.empty()) { std::cerr << "Put at least one time control in TIME_CONTROLS in comparetest/settings.hpp.\n"; return 1; }
    const bool robin = MODE == Mode::RoundRobin;
    std::cout << "Results folder: " << RunDir().string() << "\n";
    std::string tcs;
    for (size_t i = 0; i < TIME_CONTROLS.size(); ++i)
        tcs += (i ? ", then " : "") + TcText(TIME_CONTROLS[i]) + (TIME_CONTROLS[i].maxGames > 0 ? " (up to " + std::to_string(TIME_CONTROLS[i].maxGames) + " games)" : "");
    std::cout << "ChessFish5 compare test: " << (robin ? "round robin, every version against every other" : "gauntlet, " + VERSIONS[0].name + " against each other version") << "\n"
              << "Time controls: " << tcs << "\n"
              << "Up to " << GAMES << " games per match, " << CONCURRENCY << " at a time"
              << (USE_SPRT ? ", stops early when clear (SPRT " + std::to_string((int)SPRT_ELO0) + " vs " + std::to_string((int)SPRT_ELO1) + " Elo)" : "") << "\n";
    if (TIME_CONTROLS.size() > 1) {
        if (!USE_SPRT || CONTINUE_WITH == Continue::All) std::cout << "Every match is played at every time control.\n";
        else std::cout << "At each next time control only the matches that " << (CONTINUE_WITH == Continue::Passed ? "PASSED" : "did not FAIL") << " at the one before are played.\n";
    }

    // Build or find every version once
    std::vector<Prepared> versions;
    for (const Version &v : VERSIONS) {
        Prepared p = PrepareVersion(v);
        std::cout << "  " << (p.ok ? p.id : v.name + ": not available") << (p.ok && !p.label.empty() ? "  " + p.label : "")
                  << (p.ok && !p.options.empty() ? "  [" + p.options + "]" : "") << "\n";
        for (const Prepared &q : versions)
            if (p.ok && q.ok && q.name == p.name && q.id != p.id)
                std::cerr << "  Warning: two versions are both called \"" << p.name << "\"; give them different names.\n";
        versions.push_back(p);
    }

    WriteVersionsCsv(versions);

    // Matches: gauntlet = first against each other one; round robin = every pair once
    std::vector<std::pair<int,int>> pairs;
    for (size_t a = 0; a < versions.size(); ++a)
        for (size_t b = a + 1; b < versions.size(); ++b)
            if (robin || a == 0) pairs.push_back({(int)a, (int)b});

    // Per time control: the summary lines, the matches played (for the ranking) and each match's
    // verdict and Elo (for deciding what plays at the next time control, and the final table)
    struct TcResult { std::vector<std::string> lines; std::vector<Played> played; std::map<int, Verdict> verdict; std::map<int, std::string> cell; };
    std::vector<TcResult> results(TIME_CONTROLS.size());
    for (size_t t = 0; t < TIME_CONTROLS.size(); ++t) {
        g_tc = TIME_CONTROLS[t];
        std::cout << "\n######## Time control " << t + 1 << "/" << TIME_CONTROLS.size() << ": " << TcText(g_tc)
                  << ", up to " << TcGames(g_tc) << " games per match  (folder " << TcLabel(g_tc) << ")\n";
        TcResult &res = results[t];
        for (size_t m = 0; m < pairs.size(); ++m) {
            const Prepared &a = versions[pairs[m].first], &b = versions[pairs[m].second];
            std::cout << "\n=== [" << m + 1 << "/" << pairs.size() << "] " << a.name << " vs " << b.name << "  (" << TcText(g_tc) << ")\n";
            if (!a.ok || !b.ok) { res.lines.push_back(a.name + " vs " + b.name + ": skipped, " + (a.ok ? b.name : a.name) + " is not available"); continue; }
            if (t > 0 && USE_SPRT && CONTINUE_WITH != Continue::All) {
                auto it = results[t - 1].verdict.find((int)m);
                bool go = it != results[t - 1].verdict.end() &&
                          (CONTINUE_WITH == Continue::Passed ? it->second == Verdict::Passed : it->second != Verdict::Failed);
                if (!go) {
                    std::string why = it == results[t - 1].verdict.end() ? "not played" : it->second == Verdict::Failed ? "FAILED" : "not PASSED";
                    std::cout << "  skipped: " << why << " at " << TcText(TIME_CONTROLS[t - 1]) << "\n";
                    res.lines.push_back(a.name + " vs " + b.name + ": skipped (" + why + " at " + TcText(TIME_CONTROLS[t - 1]) + ")");
                    continue;
                }
            }
            std::string verdict;
            Verdict kind;
            Tally tl = PlayMatch(a, b, verdict, kind);
            res.lines.push_back(a.name + " vs " + b.name + ": " + Summary(tl) + "  -> " + verdict);
            res.played.push_back({pairs[m].first, pairs[m].second, tl});
            res.verdict[(int)m] = kind;
            double elo, lo, hi;
            char buf[64];
            if (EloDiff(tl, elo, lo, hi)) std::snprintf(buf, sizeof buf, "%+.0f %s", std::fabs(elo) < 0.5 ? 0.0 : elo, kind == Verdict::Passed ? "P" : kind == Verdict::Failed ? "F" : " ");
            else std::snprintf(buf, sizeof buf, "n/a %s", kind == Verdict::Passed ? "P" : kind == Verdict::Failed ? "F" : " ");
            res.cell[(int)m] = buf;
        }
    }

    std::cout << "\n================ Summary ================\n";
    for (size_t t = 0; t < TIME_CONTROLS.size(); ++t) {
        if (TIME_CONTROLS.size() > 1) std::cout << "\n--- " << TcText(TIME_CONTROLS[t]) << "\n";
        for (auto &l : results[t].lines) std::cout << l << "\n";
        if (versions.size() > 2 && !results[t].played.empty()) { std::cout << "\n"; PrintRanking(versions, results[t].played); }
    }
    if (TIME_CONTROLS.size() > 1) {
        // one line per match, one column per time control: does the gain hold at longer times?
        std::cout << "\nElo difference per time control (P = PASSED, F = FAILED, - = not played):\n";
        std::printf("  %-22s", "match");
        for (auto &tc : TIME_CONTROLS) std::printf(" %10s", TcLabel(tc).c_str());
        std::printf("\n");
        for (size_t m = 0; m < pairs.size(); ++m) {
            std::string name = versions[pairs[m].first].name + " vs " + versions[pairs[m].second].name;
            std::printf("  %-22s", name.c_str());
            for (size_t t = 0; t < TIME_CONTROLS.size(); ++t) {
                auto it = results[t].cell.find((int)m);
                std::printf(" %10s", it == results[t].cell.end() ? "-" : it->second.c_str());
            }
            std::printf("\n");
        }
    }
    std::cout << "\nGames are in " << RunDir().string() << " (open comparetest/viewer.html and add that folder)\n";
    return 0;
}
