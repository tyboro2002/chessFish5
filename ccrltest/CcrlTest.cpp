// ChessFish5 CCRL test: plays your engine against engines with a known CCRL Blitz rating, with a
// real clock, and estimates your engine's CCRL Blitz rating. Build target: ChessFishCCRLTest.
// Settings: settings.hpp. Results: ccrltest/results (open ccrltest/viewer.html to see them).
//
// Your engine is a Git tag/branch/commit built into versions/chessfish-<name> by
// comparetest/build_version.sh (or ref "" = the ChessFish5UCI built with this test). The opponents
// are downloaded and built by ccrltest/build_opponents.sh. Every engine is a UCI program.
// Your own move generator referees: it checks every move, detects mate, stalemate and the draw
// rules, and this program keeps both clocks.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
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

using namespace ccrltest;
namespace fs = std::filesystem;
using Clk = std::chrono::steady_clock;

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

// Can `white`'s side still give mate with what it has? (A pawn, rook or queen, or two minor
// pieces.) A player whose clock runs out only loses if the other side can still mate.
static bool CanMate(const GameState &st, bool white) {
    const Bitboards &b = st.bitboards;
    uint64_t heavy = white ? (b.whitePawns | b.whiteRooks | b.whiteQueens) : (b.blackPawns | b.blackRooks | b.blackQueens);
    if (heavy) return true;
    uint64_t minors = white ? (b.whiteKnights | b.whiteBishops) : (b.blackKnights | b.blackBishops);
    return __builtin_popcountll(minors) >= 2;
}

// ---------------------------------------------------------------- small helpers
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
static std::string FileSafe(std::string s) {
    for (char &c : s) if (!std::isalnum((unsigned char)c) && c != '-' && c != '_' && c != '@' && c != '.') c = '-';
    return s;
}
static std::string Now() {
    std::time_t t = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    return buf;
}
static std::string CsvText(const std::string &s) { std::string q = "\""; for (char c : s) q += (c == '"' ? std::string("\"\"") : std::string(1, c)); return q + "\""; }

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

// 10000 -> "10s", 100 -> "0.1s", 2500 -> "2.5s"
static std::string Secs(int ms) {
    char buf[32];
    if (ms % 1000 == 0) std::snprintf(buf, sizeof buf, "%ds", ms / 1000);
    else { std::snprintf(buf, sizeof buf, "%.3f", ms / 1000.0); std::string s = buf; while (s.back() == '0') s.pop_back(); return s + "s"; }
    return buf;
}
static std::string TcLabel(const Clock &c) { return Secs(c.baseMs) + "+" + Secs(c.incMs); }

// ---------------------------------------------------------------- your engine
struct Prepared {
    std::string name, id, path, ref, commit, label, subject, options;
    bool ok = false;
};

// Same as the compare test: find the commit, build it if needed, return where the program is.
static Prepared PrepareEngine(const Engine &v) {
    Prepared p;
    p.name = v.name.empty() ? (v.ref.empty() ? "working" : v.ref) : v.name;
    p.ref = v.ref; p.label = v.label; p.options = v.options;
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
        std::cerr << "  \"" << v.ref << "\" is not a tag, branch or commit in " << PROJECT_DIR << ".\n";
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
    if (!fs::exists(p.path) || built != commit) {          // same commit built under another name? reuse it
        std::error_code ec;
        for (auto &e : fs::directory_iterator(fs::path(PROJECT_DIR) / "versions", ec)) {
            if (e.path().extension() != ".commit") continue;
            std::string c; { std::ifstream in(e.path()); std::getline(in, c); }
            fs::path bin = e.path(); bin.replace_extension("");
            if (c == commit && fs::exists(bin)) { p.path = bin.string(); built = commit; break; }
        }
    }
    if (!fs::exists(p.path) || built != commit) {
        std::cout << "  Building " << p.name << " from " << v.ref << " (" << commit.substr(0, 7) << ")...\n" << std::flush;
        std::string script = (fs::path(PROJECT_DIR) / "comparetest" / "build_version.sh").string();
        int rc = std::system(("bash " + Quote(script) + " " + Quote(commit) + " " + Quote(p.name) + " > /tmp/chessfish-build.log 2>&1").c_str());
        { std::ifstream in(p.path + ".commit"); std::getline(in, built); }
        if (rc != 0 || built != commit) { std::cerr << "  Building " << p.name << " failed; see /tmp/chessfish-build.log\n"; return p; }
    }
    p.ok = true;
    return p;
}

// ---------------------------------------------------------------- opponents
struct Opp {
    Opponent o;
    std::string file, path;
    bool ok = false;
};

static Opp PrepareOpponent(const Opponent &o) {
    Opp p; p.o = o;
    p.file = FileSafe(o.name);
    p.path = (fs::path(PROJECT_DIR) / "ccrltest" / "engines" / p.file).string();
    std::string built;
    { std::ifstream in(p.path + ".tag"); std::getline(in, built); }
    const std::string want = o.repo + " " + o.tag;
    if (!fs::exists(p.path) || built != want) {
        std::cout << "  Building " << o.name << " (" << o.repo << " at " << o.tag << ")...\n" << std::flush;
        std::string script = (fs::path(PROJECT_DIR) / "ccrltest" / "build_opponents.sh").string();
        std::string log = "/tmp/ccrl-build-" + p.file + ".log";
        int rc = std::system(("bash " + Quote(script) + " " + Quote(p.file) + " " + Quote(o.repo) + " " + Quote(o.tag) + " "
                              + Quote(o.build) + " " + Quote(o.binary) + " > " + Quote(log) + " 2>&1").c_str());
        { std::ifstream in(p.path + ".tag"); std::getline(in, built); }
        if (rc != 0 || built != want) { std::cerr << "  Building " << o.name << " failed; see " << log << "\n"; return p; }
    }
    p.ok = true;
    return p;
}

// Start-up handshake: learn which options the engine has, then set Hash, Threads and the extras.
static bool SetUpEngine(UciProcess &e, const std::string &extra) {
    e.send("uci");
    std::set<std::string> opts;
    std::string line;
    auto deadline = Clk::now() + std::chrono::seconds(10);
    while (true) {
        int left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clk::now()).count();
        if (left <= 0 || !e.readLine(line, left)) return false;
        if (line.rfind("uciok", 0) == 0) break;
        if (line.rfind("option name ", 0) == 0) {
            size_t t = line.find(" type ");
            opts.insert(line.substr(12, t == std::string::npos ? std::string::npos : t - 12));
        }
    }
    if (opts.count("Hash")) e.send("setoption name Hash value " + std::to_string(HASH_MB));
    if (opts.count("Threads")) e.send("setoption name Threads value 1");
    if (opts.count("Ponder")) e.send("setoption name Ponder value false");
    for (auto &[k, v] : ParseOptions(extra)) e.send("setoption name " + k + " value " + v);
    e.send("isready");
    return !e.waitFor("readyok", 10000).empty();
}

// ---------------------------------------------------------------- one game
enum class Outcome { Win, Draw, Loss };   // from your engine's point of view
struct GameRecord { Outcome outcome; std::string reason; std::vector<std::string> moves; std::vector<double> times; double clockW = 0, clockB = 0; bool youFlagged = false, oppFlagged = false; };
// times: seconds each move took, one per half-move; -1 for the opening moves (they come from the list, not an engine)

static GameRecord PlayGame(UciProcess &you, UciProcess &opp, const std::string &youName, const std::string &oppName,
                           const std::string &opening, bool youWhite, const Clock &tc) {
    GameRecord rec;
    GameState st = StartPosition();
    for (UciProcess *e : {&you, &opp}) { e->send("ucinewgame"); e->send("isready"); e->waitFor("readyok", 10000); }
    double clock[2] = { (double)tc.baseMs, (double)tc.baseMs };   // [0] = white, [1] = black, in ms

    auto finish = [&](Outcome o, const std::string &why) {
        rec.outcome = o; rec.reason = why; rec.clockW = clock[0] / 1000.0; rec.clockB = clock[1] / 1000.0; return rec;
    };
    auto lost = [&](bool whiteLost) { return (whiteLost == youWhite) ? Outcome::Loss : Outcome::Win; };

    std::istringstream os(opening);
    std::string u;
    while (os >> u) {
        auto m = FromUci(st, u);
        if (m.first < 0) { std::cerr << "  opening move " << u << " is not legal in \"" << opening << "\", skipping the rest\n"; break; }
        rec.moves.push_back(u);
        rec.times.push_back(-1);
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

        const bool white = st.whiteToMove;
        const bool youToMove = (white == youWhite);
        UciProcess &e = youToMove ? you : opp;
        const std::string who = youToMove ? youName : oppName;
        std::string pos = "position startpos moves";
        for (auto &m : rec.moves) pos += " " + m;
        e.send(pos);
        char go[128];
        std::snprintf(go, sizeof go, "go wtime %lld btime %lld winc %d binc %d",
                      std::max(1LL, std::llround(clock[0])), std::max(1LL, std::llround(clock[1])), tc.incMs, tc.incMs);
        const auto t0 = Clk::now();
        e.send(go);
        std::string line = e.waitFor("bestmove", (int)clock[white ? 0 : 1] + TIME_MARGIN_MS + 5000);
        const double used = std::chrono::duration<double, std::milli>(Clk::now() - t0).count();
        double &mine = clock[white ? 0 : 1];
        mine -= used;
        if (mine < -TIME_MARGIN_MS) {                       // out of time
            (youToMove ? rec.youFlagged : rec.oppFlagged) = true;
            if (!CanMate(st, !white)) return finish(Outcome::Draw, who + " lost on time, but the other side can't mate");
            return finish(lost(white), who + " lost on time");
        }
        if (line.empty()) return finish(lost(white), who + " did not answer");
        if (mine < 1) mine = 1;
        mine += tc.incMs;
        std::istringstream ls(line);
        std::string tag, best;
        ls >> tag >> best;
        auto mv = FromUci(st, best);
        if (mv.first < 0) return finish(lost(white), who + " played an illegal move " + best);
        rec.moves.push_back(ToUci(st, mv));
        rec.times.push_back(used / 1000.0);
        MovePiece(st, mv.first, mv.second);
    }
}

// ---------------------------------------------------------------- rating
struct Tally {
    int wins = 0, draws = 0, losses = 0, youFlags = 0, oppFlags = 0;
    int games() const { return wins + draws + losses; }
    double score() const { return games() ? (wins + 0.5 * draws) / games() : 0; }
};

// Maximum-likelihood rating of your engine with the opponents' ratings fixed (the logistic Elo
// model). Returns false when there are no games. `half` = half the 95% range.
static bool FitRating(const std::vector<std::pair<int, Tally>> &data, double &rating, double &half) {
    int n = 0, lo = 4000, hi = 0;
    for (auto &[r, t] : data) if (t.games()) { n += t.games(); lo = std::min(lo, r); hi = std::max(hi, r); }
    if (!n) return false;
    const double k = std::log(10.0) / 400.0;
    double R = (lo + hi) / 2.0, g = 0, h = 0;
    for (int it = 0; it < 200; ++it) {
        g = 0; h = 0;
        for (auto &[r, t] : data) {
            if (!t.games()) continue;
            double p = 1.0 / (1.0 + std::pow(10.0, (r - R) / 400.0));
            g += k * ((t.wins + 0.5 * t.draws) - t.games() * p);
            h -= k * k * t.games() * p * (1 - p);
        }
        double step = h < 0 ? -g / h : 0;
        step = std::clamp(step, -200.0, 200.0);
        R = std::clamp(R + step, lo - 800.0, hi + 800.0);
        if (std::abs(step) < 0.01) break;
    }
    rating = R;
    half = h < 0 ? 1.96 / std::sqrt(-h) : 999;
    return true;
}

// Place on the CCRL list for a rating, from the points in CCRL_LADDER (straight lines in between)
static int LadderPlace(double rating) {
    auto lad = CCRL_LADDER;
    std::sort(lad.begin(), lad.end(), [](auto &a, auto &b) { return a.rating > b.rating; });
    if (lad.empty()) return 0;
    if (rating >= lad.front().rating) return lad.front().place;
    for (size_t i = 1; i < lad.size(); ++i)
        if (rating >= lad[i].rating) {
            double f = (lad[i - 1].rating - rating) / double(lad[i - 1].rating - lad[i].rating);
            return (int)std::lround(lad[i - 1].place + f * (lad[i].place - lad[i - 1].place));
        }
    return lad.back().place;
}

// ---------------------------------------------------------------- files
static fs::path RunDir() {
    std::string folder = RUN_FOLDER.empty() ? ENGINE.name : RUN_FOLDER;
    for (char &c : folder) if (c == '/') c = '-';
    return fs::path(RESULTS_DIR) / folder;
}
static std::string GamesName(const Prepared &you, const Opp &o) { return FileSafe(you.id) + "-vs-" + o.file + "_games.txt"; }

// Games already played (by game number) and how they ended, so a restarted run skips them
static std::map<int, std::pair<Outcome, int>> PreviousGames(const fs::path &file, const std::string &youName) {
    std::map<int, std::pair<Outcome, int>> out;   // game -> (outcome, 1 = you flagged / 2 = opponent flagged / 0)
    std::ifstream in(file);
    const std::regex header(R"(\[[^\]]+\] game (\d+) \| (.+) - (.+) \| (1-0|0-1|1/2-1/2) \((.*)\)( \| .*)?)");
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::smatch m;
        if (!std::regex_match(line, m, header)) continue;
        int g = std::stoi(m[1].str());
        bool youWhite = m[2].str() == youName;
        std::string res = m[4].str(), why = m[5].str();
        Outcome o = res == "1/2-1/2" ? Outcome::Draw : ((res == "1-0") == youWhite ? Outcome::Win : Outcome::Loss);
        int flag = 0;
        if (why.find("lost on time") != std::string::npos) flag = why.rfind(youName + " lost on time", 0) == 0 ? 1 : 2;
        out[g] = {o, flag};
    }
    return out;
}

static void WriteRunFiles(const Prepared &you, const std::vector<Opp> &opps) {
    std::error_code ec;
    fs::create_directories(RunDir(), ec);
    {
        std::ofstream f(RunDir() / "run.csv");
        f << "key,value\n"
          << "engine," << CsvText(you.name) << "\nid," << CsvText(you.id) << "\nref," << CsvText(you.ref) << "\ncommit," << CsvText(you.commit)
          << "\nlabel," << CsvText(you.label) << "\nsubject," << CsvText(you.subject) << "\noptions," << CsvText(you.options)
          << "\ngames_per_opponent," << GAMES_PER_OPPONENT << "\nconcurrency," << CONCURRENCY << "\nhash_mb," << HASH_MB
          << "\ntime_margin_ms," << TIME_MARGIN_MS << "\nupdated," << CsvText(Now()) << "\n";
    }
    {
        std::ofstream f(RunDir() / "opponents.csv");
        f << "name,ccrl,repo,tag,file,enabled\n";
        for (auto &o : opps) f << CsvText(o.o.name) << ',' << o.o.ccrl << ',' << CsvText(o.o.repo) << ',' << CsvText(o.o.tag) << ',' << CsvText(o.file) << ',' << (o.o.enabled ? 1 : 0) << '\n';
    }
    {
        std::ofstream f(RunDir() / "ladder.csv");
        f << "rating,place,engine\n";
        for (auto &l : CCRL_LADDER) f << l.rating << ',' << l.place << ',' << CsvText(l.engine) << '\n';
    }
}

// ---------------------------------------------------------------- one time control
static void PlayTimeControl(const Prepared &you, std::vector<Opp> &opps, const Clock &tc) {
    const fs::path dir = RunDir() / TcLabel(tc);
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::cout << "\n=== " << TcLabel(tc) << " (" << Secs(tc.baseMs) << " per game + " << Secs(tc.incMs) << " per move) ===\n";

    // what was played before, per opponent (opponents that are switched off still count)
    std::vector<Tally> tally(opps.size());
    std::vector<std::set<int>> done(opps.size());
    for (size_t i = 0; i < opps.size(); ++i) {
        if (!RESUME) break;
        for (auto &[g, of] : PreviousGames(dir / GamesName(you, opps[i]), you.name)) {
            done[i].insert(g);
            Tally &t = tally[i];
            (of.first == Outcome::Win ? t.wins : of.first == Outcome::Draw ? t.draws : t.losses)++;
            if (of.second == 1) ++t.youFlags; else if (of.second == 2) ++t.oppFlags;
        }
    }
    // jobs: game 1 against every opponent, then game 2 against every opponent, ... so a run that
    // is stopped early still has about as many games against each of them
    struct Job { size_t opp; int game; };
    std::vector<Job> jobs;
    for (int g = 1; g <= GAMES_PER_OPPONENT; ++g)
        for (size_t i = 0; i < opps.size(); ++i)
            if (opps[i].ok && opps[i].o.enabled && !done[i].count(g)) jobs.push_back({i, g});
    int already = 0;
    for (auto &t : tally) already += t.games();
    if (already) std::cout << "Continuing: " << already << " games already played, " << jobs.size() << " to go.\n";
    else std::cout << jobs.size() << " games to play.\n";

    std::mutex mtx;
    std::atomic<size_t> next{0};
    std::atomic<bool> broken{false};
    int playedNow = 0;
    const auto started = Clk::now();

    auto fitNow = [&](double &r, double &half) {
        std::vector<std::pair<int, Tally>> data;
        for (size_t i = 0; i < opps.size(); ++i) data.push_back({opps[i].o.ccrl, tally[i]});
        return FitRating(data, r, half);
    };
    auto writeSummary = [&]() {
        std::ofstream f(dir / "summary.csv");
        f << "opponent,ccrl,games,wins,draws,losses,score,implied,your_time_losses,their_time_losses\n";
        for (size_t i = 0; i < opps.size(); ++i) {
            const Tally &t = tally[i];
            if (!t.games()) continue;
            double s = t.score();
            f << CsvText(opps[i].o.name) << ',' << opps[i].o.ccrl << ',' << t.games() << ',' << t.wins << ',' << t.draws << ',' << t.losses << ',';
            char b[32]; std::snprintf(b, sizeof b, "%.4f", s); f << b << ',';
            if (s > 0 && s < 1) f << std::lround(opps[i].o.ccrl - 400.0 * std::log10(1.0 / s - 1.0));
            f << ',' << t.youFlags << ',' << t.oppFlags << '\n';
        }
    };

    auto worker = [&]() {
        std::unique_ptr<UciProcess> yourEngine;
        std::map<size_t, std::unique_ptr<UciProcess>> oppEngine;
        auto startYou = [&]() {
            yourEngine.reset(); yourEngine = std::make_unique<UciProcess>(you.path);
            return SetUpEngine(*yourEngine, you.options);
        };
        auto startOpp = [&](size_t i) {
            oppEngine[i].reset(); oppEngine[i] = std::make_unique<UciProcess>(opps[i].path);
            return SetUpEngine(*oppEngine[i], "");
        };
        if (!startYou()) { std::lock_guard<std::mutex> lock(mtx); std::cerr << "  Could not start " << you.path << "\n"; broken = true; return; }
        while (!broken) {
            size_t j = next++;
            if (j >= jobs.size()) break;
            const Job job = jobs[j];
            if (!oppEngine[job.opp] && !startOpp(job.opp)) {
                std::lock_guard<std::mutex> lock(mtx);
                std::cerr << "  Could not start " << opps[job.opp].o.name << " (" << opps[job.opp].path << ")\n";
                broken = true; break;
            }
            const std::string &opening = OPENINGS[((job.game - 1) / 2) % OPENINGS.size()];
            const bool youWhite = (job.game % 2 == 1);
            GameRecord r = PlayGame(*yourEngine, *oppEngine[job.opp], you.name, opps[job.opp].o.name, opening, youWhite, tc);
            if (r.reason.find("did not answer") != std::string::npos) {   // a crashed or stuck program: start it again
                startYou(); startOpp(job.opp);
            }

            std::lock_guard<std::mutex> lock(mtx);
            Tally &t = tally[job.opp];
            (r.outcome == Outcome::Win ? t.wins : r.outcome == Outcome::Draw ? t.draws : t.losses)++;
            if (r.youFlagged) ++t.youFlags;
            if (r.oppFlagged) ++t.oppFlags;
            ++playedNow;
            const char *res = r.outcome == Outcome::Draw ? "1/2-1/2" : ((r.outcome == Outcome::Win) == youWhite ? "1-0" : "0-1");
            const std::string &on = opps[job.opp].o.name;
            {
                std::ofstream log(dir / GamesName(you, opps[job.opp]), std::ios::app);
                char clk[64]; std::snprintf(clk, sizeof clk, "%.2f %.2f", r.clockW, r.clockB);
                log << "[" << Now() << "] game " << job.game << " | " << (youWhite ? you.name + " - " + on : on + " - " + you.name)
                    << " | " << res << " (" << r.reason << ") | clock " << clk << "\n";
                for (auto &m : r.moves) log << m << ' ';
                log << "\ntimes";                       // seconds per half-move, "-" = opening move
                for (double t : r.times) { if (t < 0) log << " -"; else { char b[16]; std::snprintf(b, sizeof b, " %.2f", t); log << b; } }
                log << "\n\n";
            }
            int total = 0; for (auto &x : tally) total += x.games();
            double est = 0, half = 0;
            bool have = fitNow(est, half);
            {
                bool header = !fs::exists(dir / "rating.csv");
                std::ofstream f(dir / "rating.csv", std::ios::app);
                if (header) f << "time,games,estimate,low95,high95,opponent,result\n";
                f << Now() << ',' << total << ',' << (have ? std::to_string(std::lround(est)) : "") << ','
                  << (have ? std::to_string(std::lround(est - half)) : "") << ',' << (have ? std::to_string(std::lround(est + half)) : "")
                  << ',' << CsvText(on) << ',' << (r.outcome == Outcome::Win ? "1" : r.outcome == Outcome::Draw ? "0.5" : "0") << '\n';
            }
            writeSummary();
            if (VERBOSE || playedNow % 10 == 0 || next >= jobs.size()) {
                double secs = std::chrono::duration<double>(Clk::now() - started).count();
                size_t left = jobs.size() > (size_t)playedNow ? jobs.size() - playedNow : 0;
                double eta = playedNow ? secs / playedNow * left / 60.0 : 0;
                int W = 0, D = 0, L = 0;
                for (auto &x : tally) { W += x.wins; D += x.draws; L += x.losses; }
                const char *you3 = r.outcome == Outcome::Win ? "won " : r.outcome == Outcome::Draw ? "draw" : "lost";
                std::printf("  %4d games: %3d won %3d drawn %3d lost | last game: %s vs %-15s %-22s | estimate %s | %zu left, ~%.0f min\n",
                            total, W, D, L, you3, on.c_str(), r.reason.substr(0, 22).c_str(),
                            have ? (std::to_string(std::lround(est)) + " +-" + std::to_string(std::lround(half))).c_str() : "-",
                            left, eta);
                std::fflush(stdout);
            }
        }
    };
    std::vector<std::thread> threads;
    for (int i = 0; i < std::max(1, CONCURRENCY); ++i) threads.emplace_back(worker);
    for (auto &t : threads) t.join();

    // result table
    std::cout << "\n  " << std::string(66, '-') << "\n";
    std::printf("  %-18s %5s %6s %5s %5s %5s %7s %8s %6s\n", "opponent", "CCRL", "games", "W", "D", "L", "score", "implied", "flags");
    for (size_t i = 0; i < opps.size(); ++i) {
        const Tally &t = tally[i];
        if (!t.games()) continue;
        double s = t.score();
        std::string imp = (s > 0 && s < 1) ? std::to_string(std::lround(opps[i].o.ccrl - 400.0 * std::log10(1.0 / s - 1.0))) : "-";
        std::printf("  %-18s %5d %6d %5d %5d %5d %6.1f%% %8s %3d/%-3d\n", opps[i].o.name.c_str(), opps[i].o.ccrl, t.games(),
                    t.wins, t.draws, t.losses, 100 * s, imp.c_str(), t.youFlags, t.oppFlags);
    }
    double est, half;
    if (fitNow(est, half))
        std::printf("\n  => %s: CCRL Blitz about %ld +-%ld (95%%), about place %d on the list\n", you.name.c_str(), std::lround(est), std::lround(half), LadderPlace(est));
    std::cout << "  (flags: losses on time, yours/theirs)\n";
}

// ---------------------------------------------------------------- main
int main() {
    std::cout << "ChessFish5 CCRL test\n====================\n";
    Prepared you = PrepareEngine(ENGINE);
    if (!you.ok) return 1;
    std::cout << "Your engine: " << you.id << (you.label.empty() ? "" : "  (" + you.label + ")") << "\n";

    std::vector<Opp> opps;
    for (auto &o : OPPONENTS) {
        Opp p;
        if (o.enabled) p = PrepareOpponent(o);
        else { p.o = o; p.file = FileSafe(o.name); p.path = (fs::path(PROJECT_DIR) / "ccrltest" / "engines" / p.file).string(); }
        if (o.enabled && !p.ok) std::cerr << "  Leaving out " << o.name << ".\n";
        opps.push_back(p);
    }
    int active = 0;
    for (auto &o : opps) if (o.ok && o.o.enabled) { ++active; std::cout << "  vs " << o.o.name << " (CCRL " << o.o.ccrl << ")\n"; }
    if (!active) { std::cerr << "No opponents could be built.\n"; return 1; }
    if (OPENINGS.empty()) { std::cerr << "OPENINGS is empty.\n"; return 1; }

    WriteRunFiles(you, opps);
    std::cout << "Results: " << RunDir().string() << "\n";
    for (auto &tc : TIME_CONTROLS) PlayTimeControl(you, opps, tc);
    WriteRunFiles(you, opps);   // "updated" time
    std::cout << "\nDone. Open ccrltest/viewer.html and add the ccrltest/results folder to see the results.\n";
    return 0;
}
