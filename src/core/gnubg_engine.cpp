#include "core/gnubg_engine.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <sstream>
#include <vector>

extern "C" {
#include "eval.h"
void ComputeBearoff1(void);  // bearoff1.c
}
#include "analyze.h"
#include "equities.h"
#include "player.h"

#include "core/ai.h"
#include "core/met_kazaross_xg2.h"

namespace bg::gnubg {
namespace {
std::atomic<bool> g_ready{false};
std::mutex g_initMutex;
Player* g_player = nullptr;
bool g_match = false;  // a match score is set: judge plays by match winning chances
MatchContext g_ctx;    // last setMatch: the rules GNU's library leaves to the caller
int g_xSide = 0;       // our side plays as GNU's "X"

// GNU's analysis board (see Analyze::set), X = g_xSide: O positive with O's point q at
// index 25-q, X negative with X's point q at index q, [0] O's bar, [25] X's bar.
void toPrint(const Board& b, Analyze::PrintMatchBoard pm) {
    const int x = g_xSide, o = 1 - g_xSide;
    for (int i = 0; i < 26; ++i) pm[i] = 0;
    for (int q = 1; q <= 24; ++q) {
        if (b.p[o][q]) pm[25 - q] = short(b.p[o][q]);
        if (b.p[x][q]) pm[q] = short(-b.p[x][q]);
    }
    pm[0] = short(b.p[o][kBar]);
    pm[25] = short(-b.p[x][kBar]);
}

// Our board: p[side][1..24] points counted from that side's home, [kBar], [kOff].
// gnubg: anBoard[s][0..23] = points 1..24 of player s, [24] = bar; anBoard[1] is on roll.
void toGnubg(const Board& b, int onRoll, int an[2][25]) {
    for (int s = 0; s < 2; ++s) {
        int side = s == 1 ? onRoll : 1 - onRoll;
        for (int i = 0; i < 24; ++i) an[s][i] = b.p[side][i + 1];
        an[s][24] = b.p[side][kBar];
    }
}

double utility(const float a[NUM_OUTPUTS]) {
    return a[OUTPUT_WIN] * 2.0 - 1.0 + a[OUTPUT_WINGAMMON] + a[OUTPUT_WINBACKGAMMON] - a[OUTPUT_LOSEGAMMON] -
           a[OUTPUT_LOSEBACKGAMMON];
}

// Equity (money) or match winning chances (match) for `mover` right after moving.
double afterProbs(float ar[NUM_OUTPUTS], int mover) {
    InvertEvaluation(ar);
    return g_match ? Equities::mwc(ar, mover == g_xSide) : utility(ar);
}
double afterMove(const Board& b, int mover, int plies) {
    int an[2][25];
    toGnubg(b, 1 - mover, an);
    float ar[NUM_OUTPUTS];
    bool moverIsX = mover == g_xSide;
    if (EvaluatePosition(an, ar, plies, 0, g_match ? !moverIsX : 1, nullptr, 0, nullptr)) return -3;
    return afterProbs(ar, mover);
}
}  // namespace

bool init(const std::string& weightsPath) {
    std::lock_guard<std::mutex> lock(g_initMutex);  // may run on a background thread at start-up
    if (g_ready) return true;
    ComputeBearoff1();
    bool ok = Analyze::init(weightsPath.c_str(), false) != nullptr;  // networks + match equity tables
    if (ok && !g_player) g_player = new Player;
    g_ready = ok;  // only now may the UI thread use the engine
    return ok;
}

bool ready() { return g_ready; }

Eval evaluate(const Board& b, int sideOnRoll, int plies) {
    Eval e;
    if (!g_ready) return e;
    int an[2][25];
    toGnubg(b, sideOnRoll, an);
    float ar[NUM_OUTPUTS];
    if (EvaluatePosition(an, ar, plies, 0, 0, nullptr, 0, nullptr)) return e;
    e.win = ar[OUTPUT_WIN];
    e.winGammon = ar[OUTPUT_WINGAMMON];
    e.winBackgammon = ar[OUTPUT_WINBACKGAMMON];
    e.loseGammon = ar[OUTPUT_LOSEGAMMON];
    e.loseBackgammon = ar[OUTPUT_LOSEBACKGAMMON];
    e.equity = utility(ar);
    return e;
}

void setMoney() {
    if (!g_ready) return;
    g_player->setScore(0, 0);
    g_match = false;
}

void setMatch(const MatchContext& m) {
    if (!g_ready) return;
    if (m.length <= 0) { setMoney(); return; }
    g_xSide = 0;
    g_player->setScore(unsigned(m.away[0]), unsigned(m.away[1]));
    g_player->crawford(m.crawford);
    g_player->setCube(unsigned(m.cube), m.owner == 0);
    g_ctx = m;
    g_match = true;
}

void setLongMatch(int owner) {
    MatchContext c;
    c.length = c.away[0] = c.away[1] = 25;
    c.cube = owner < 0 ? 1 : 2;
    c.owner = owner;
    setMatch(c);
}

std::string scoreText() {
    const MatchContext c = g_match ? g_ctx : MatchContext{};
    std::ostringstream o;
    o << c.length << ' ' << c.away[0] << ' ' << c.away[1] << ' ' << c.cube << ' ' << c.owner << ' ' << c.crawford;
    return o.str();
}

bool setScore(std::istream& in) {
    MatchContext c;
    if (!(in >> c.length >> c.away[0] >> c.away[1] >> c.cube >> c.owner >> c.crawford)) return false;
    setMatch(c);
    return true;
}

CubeAdvice cubeAdvice(const Board& b, int side, int plies) {
    CubeAdvice a;
    if (!g_ready || !g_match) return a;
    Analyze::PrintMatchBoard pm;
    toPrint(b, pm);
    Analyze::nPliesToDouble = unsigned(std::min(plies, 2));  // (3-ply: only where 2-ply sees a double near)
    Analyze::nPliesToDoubleVerify = unsigned(std::max(plies, 2));
    const bool isX = side == g_xSide;
    Analyze::R1 r = g_player->rollOrDouble(pm, isX, 0.5, true, false, nullptr);
    a.shouldDouble = r.actionDouble;
    a.tooGood = r.tooGood;
    a.opponentShouldTake = r.actionTake;
    a.mwcNoDouble = r.matchProbNoDouble;
    a.mwcDoubleTake = r.matchProbDoubleTake;
    a.mwcDoublePass = r.matchProbDoubleDrop;
    // GNU's library doesn't enforce these: no cube in the Crawford game, and only the
    // owner of a turned cube may redouble
    if (g_ctx.crawford || (g_ctx.owner >= 0 && g_ctx.owner != side)) a.shouldDouble = a.tooGood = false;
    return a;
}

bool shouldTake(const Board& b, int doubler, int plies) {
    if (!g_ready || !g_match) return true;
    Analyze::PrintMatchBoard pm;
    toPrint(b, pm);
    Analyze::R1 r;
    return g_player->accept(pm, doubler == g_xSide, unsigned(plies), 0.5, r);
}

// ------------------------------------------------------------------ cube rollouts
namespace {
uint64_t mix64(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// MWC for `side` when the game ends now with `winner` winning `points` (cube x kind).
double terminalMwc(const MatchContext& c, int winner, int points, int side) {
    int aw[2] = {c.away[0], c.away[1]};
    aw[winner] -= points;
    if (aw[winner] <= 0) return winner == side ? 1.0 : 0.0;
    // the next game is the Crawford game if this one makes someone 1-away for the first time
    bool crawfordNext = !c.crawford && c.away[0] > 1 && c.away[1] > 1;
    double p = Equities::prob(aw[side], aw[1 - side], crawfordNext);
    return p;
}

// MWC for `forSide` with `onRoll` about to roll: GNU's 0-ply probabilities turned into
// match winning chances for the current score and cube (its cube-aware market-window model).
double leafMwc(const Board& b, int onRoll, int forSide) {
    int an[2][25];
    toGnubg(b, onRoll, an);
    float ar[NUM_OUTPUTS];
    bool onRollIsX = onRoll == g_xSide;
    if (EvaluatePosition(an, ar, 0, 0, onRollIsX, nullptr, 0, nullptr)) return 0.5;
    // Equities::mwc gives the side on roll's match equity, -1..1; as a probability:
    double v = (Equities::mwc(ar, onRollIsX) + 1.0) / 2.0;
    return onRoll == forSide ? v : 1.0 - v;
}

int kindOf(const Board& b, int winner) {
    int loser = 1 - winner;
    if (b.off(loser) > 0) return 1;
    if (b.p[loser][kBar] > 0) return 3;
    for (int q = 19; q <= 24; ++q)  // loser's checkers in the winner's home board
        if (b.p[loser][q] > 0) return 3;
    return 2;
}

// One branch: the doubler rolls first in `b` under match context `c`; `trials` games of
// `horizon` half-moves with 0-ply play, the same dice for every branch (trial index).
std::vector<double> rolloutBranch(const Board& b, int doubler, const MatchContext& c, int trials, int horizon,
                                  uint64_t seed) {
    setMatch(c);
    std::vector<double> out(static_cast<size_t>(trials));
    for (int t = 0; t < trials; ++t) {
        Board x = b;
        int side = doubler;
        double v = -1;
        for (int ply = 0; ply < horizon; ++ply) {
            Roll r;
            if (ply == 0) {  // stratified first roll: every one of the 36 rolls equally often
                r = Roll{t % 36 / 6 + 1, t % 6 + 1};
            } else {
                uint64_t h = mix64(seed ^ mix64(uint64_t(t) * 1000 + uint64_t(ply)));
                r = Roll{int(h % 6) + 1, int((h >> 20) % 6) + 1};
            }
            Play p = bestPlay(x, side, r, 0);
            if (!p.moves.empty()) x = p.result;
            if (x.off(side) == 15) {
                v = terminalMwc(c, side, c.cube * kindOf(x, side), doubler);
                break;
            }
            side = 1 - side;
        }
        if (v < 0) v = leafMwc(x, side, doubler);
        out[size_t(t)] = v;
    }
    return out;
}
}  // namespace

CubeRollout cubeRollout(const Board& b, int doubler, int trials, int horizon) {
    CubeRollout r;
    if (!g_ready || !g_match) return r;
    MatchContext base = g_ctx;
    trials = std::max(36, trials / 36 * 36);
    uint64_t seed = 0;
    for (int s = 0; s < 2; ++s)
        for (int i = 0; i <= 25; ++i)  // as the doubler sees it: mirrored seats get the same dice
            seed = mix64(seed ^ uint64_t(b.p[s == 0 ? doubler : 1 - doubler][i] + 16 * i + 512 * s));
    MatchContext taken = base;
    taken.cube = base.cube * 2;
    taken.owner = 1 - doubler;
    taken.crawford = false;
    std::vector<double> nd = rolloutBranch(b, doubler, base, trials, horizon, seed);
    std::vector<double> dt = rolloutBranch(b, doubler, taken, trials, horizon, seed);
    setMatch(base);
    double sNd = 0, sDt = 0, sD = 0, sD2 = 0;
    for (int t = 0; t < trials; ++t) {
        sNd += nd[size_t(t)];
        sDt += dt[size_t(t)];
        double d = dt[size_t(t)] - nd[size_t(t)];
        sD += d;
        sD2 += d * d;
    }
    r.trials = trials;
    r.nd = sNd / trials;
    r.dt = sDt / trials;
    double md = sD / trials;
    r.seDiff = std::sqrt(std::max(0.0, sD2 / trials - md * md) / trials);
    r.dp = terminalMwc(base, doubler, base.cube, doubler);
    return r;
}

CubeDecision cubeDecision(const Board& b, int doubler, int trials, int horizon, double margin) {
    CubeDecision d;
    if (!g_ready || !g_match) return d;
    CubeAdvice a = cubeAdvice(b, doubler, 2);
    d.doubleIt = a.shouldDouble;
    d.take = shouldTake(b, doubler, 2);
    bool mayDouble = !g_ctx.crawford && (g_ctx.owner < 0 || g_ctx.owner == doubler);
    if (trials <= 0 || !mayDouble) return d;
    double best = std::min(a.mwcDoubleTake, a.mwcDoublePass);
    bool closeDouble = std::fabs(best - a.mwcNoDouble) < margin;
    bool closeTake = std::fabs(a.mwcDoubleTake - a.mwcDoublePass) < margin;
    if (!closeDouble && !closeTake) return d;
    CubeRollout r = cubeRollout(b, doubler, trials, horizon);
    if (r.trials == 0) return d;
    d.rolledOut = true;
    if (closeTake) d.take = r.dt <= r.dp;  // doubler's chances: the taker takes when DT is lower
    d.doubleIt = (d.take ? r.dt : r.dp) >= r.nd - 1e-9;  // a tie (cashing a sure win) doubles
    return d;
}

double valueAfterMove(const Board& after, int mover, int plies) {
    if (!g_ready) return 0;
    double v = afterMove(after, mover, plies);
    return g_match ? (v + 1) / 2 : v;  // Equities::mwc is on the -1..1 scale
}

namespace {
PlayInfo g_playInfo;
}
const PlayInfo& lastPlayInfo() { return g_playInfo; }

Play bestPlay(const Board& b, int side, Roll r, int plies) {
    std::vector<Play> plays = legalPlays(b, side, r);
    if (plays.empty() || !g_ready) return plays.empty() ? Play{} : plays[0];
    // distinct results only
    std::vector<size_t> uniq;
    for (size_t i = 0; i < plays.size(); ++i) {
        bool dup = false;
        for (size_t j : uniq)
            if (plays[j].result == plays[i].result) { dup = true; break; }
        if (!dup) uniq.push_back(i);
    }
    std::vector<std::pair<double, size_t>> ranked;
    for (size_t i : uniq) ranked.push_back({afterMove(plays[i].result, side, 0), i});
    std::sort(ranked.begin(), ranked.end(), [](auto& x, auto& y) { return x.first > y.first; });
    double gain = 0;
    if (plies > 0 && ranked.size() > 1) {
        // Deeper look at the candidates close to the best (as GNU Backgammon's move filter does).
        double cut = ranked[0].first - (g_match ? 0.06 : 0.16);  // MWC is on a smaller scale
        size_t n = 0;
        while (n < ranked.size() && n < 8 && (n < 2 || ranked[n].first >= cut)) ++n;
        auto lookAt = [&](int depth) {
            for (size_t k = 0; k < n; ++k) ranked[k].first = afterMove(plays[ranked[k].second].result, side, depth);
            std::sort(ranked.begin(), ranked.begin() + n, [](auto& x, auto& y) { return x.first > y.first; });
        };
        lookAt(std::min(plies, 2));
        if (plies > 2) {  // some 20 times the work: only for plays that 2-ply finds close
            cut = ranked[0].first - (g_match ? 0.03 : 0.08);
            size_t close = 1;
            while (close < n && close < 4 && ranked[close].first >= cut) ++close;
            n = close;
            const size_t before = ranked[0].second;
            const double point = g_match ? 2 * pointValue() : 1;
            const auto gained = [&] {
                for (size_t k = 0; k < n; ++k)
                    if (ranked[k].second == before) gain = (ranked[0].first - ranked[k].first) / point;
            };
            if (n > 1) lookAt(plies);
            gained();
        }
    }
    ++g_playInfo.seq;
    g_playInfo.gain = gain;
    g_playInfo.plays = int(ranked.size());
    g_playInfo.plies = plies;
    g_playInfo.best = ranked[0].first;
    g_playInfo.second = ranked.size() > 1 ? ranked[1].first : ranked[0].first;
    return plays[ranked[0].second];
}

namespace {
float g_metOrigPre[25][25], g_metOrigPost[25];
bool g_metSaved = false;
int g_met = 0;
}  // namespace

void useMet(int which) {
    if (!g_ready || which == g_met) return;
    if (!g_metSaved) {
        for (int i = 0; i < 25; ++i) {
            for (int j = 0; j < 25; ++j) g_metOrigPre[i][j] = Equities::prob(i + 1, j + 1);
            g_metOrigPost[i] = Equities::probPost(i + 1);
        }
        g_metSaved = true;
    }
    for (int i = 0; i < 25; ++i) {
        for (int j = 0; j < 25; ++j)
            Equities::set(uint(i + 1), uint(j + 1), which == 1 ? met::kazarossPre[i][j] : g_metOrigPre[i][j]);
        Equities::set(uint(i + 1), 0u, which == 1 ? met::kazarossPost[i] : g_metOrigPost[i]);
    }
    g_met = which;
    if (g_match) setMatch(g_ctx);
}

int currentMet() { return g_met; }

double pointValue() {
    if (!g_ready || !g_match) return 1;
    return (terminalMwc(g_ctx, 0, g_ctx.cube, 0) - terminalMwc(g_ctx, 1, g_ctx.cube, 0)) / 2;
}

double metProb(int away, int oppAway) { return Equities::prob(away, oppAway); }

ResignAdvice resignationAdvice(const Board& b, int side, int sideOnRoll, int points, int plies) {
    ResignAdvice r;
    if (!g_ready || !g_match) return r;
    r.mwcAccept = terminalMwc(g_ctx, side, points, side);
    CubeAdvice a = cubeAdvice(b, sideOnRoll, plies);
    bool mayDouble = !g_ctx.crawford && (g_ctx.owner < 0 || g_ctx.owner == sideOnRoll);
    // the side on roll's best: play on, or double (and the other side's best answer)
    double v = a.mwcNoDouble;
    if (mayDouble) v = std::max(v, std::min(a.mwcDoubleTake, a.mwcDoublePass));
    r.mwcPlayOn = sideOnRoll == side ? v : 1.0 - v;
    r.accept = r.mwcAccept >= r.mwcPlayOn - 1e-9;
    return r;
}

ResignOffer resignOffer(const Board& b, int side, int plies, double tolerance) {
    ResignOffer o;
    if (!g_ready || !g_match) return o;
    Eval e = evaluate(b, side, 0);
    if (e.win > 0.05) return o;  // a live game: play it out
    int opp = 1 - side;
    for (int k = 1; k <= 3; ++k) {
        ResignAdvice ra = resignationAdvice(b, opp, side, g_ctx.cube * k, plies);
        o.mwcResign = 1.0 - ra.mwcAccept;
        o.mwcPlayOn = 1.0 - ra.mwcPlayOn;
        if (o.mwcResign >= o.mwcPlayOn - tolerance) {
            o.kind = k;
            return o;
        }
    }
    return o;
}

std::vector<double> playoutAfterMove(const Board& after, int mover, int trials, int horizon, uint64_t seed) {
    if (!g_ready || !g_match) return {};
    MatchContext base = g_ctx;
    std::vector<double> v = rolloutBranch(after, 1 - mover, base, trials, horizon, seed);
    setMatch(base);
    for (double& x : v) x = 1.0 - x;
    return v;
}

}  // namespace bg::gnubg
