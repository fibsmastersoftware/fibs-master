#include "core/ai.h"
#include "core/bearoff.h"
#include "core/gnubg_engine.h"

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <string>
#include <unordered_set>

namespace bg {

static std::string key(const Board& b) {
    return std::string(reinterpret_cast<const char*>(b.p.data()), sizeof(b.p));
}

// ------------------------------------------------------------ move generation
std::vector<Board> uniqueResults(const Board& b, int side, Roll r) {
    std::vector<Move> ms;
    if (r.isDouble()) {
        std::vector<Board> level{b};
        for (int step = 0; step < 4; ++step) {
            std::vector<Board> next;
            std::unordered_set<std::string> seen;
            for (const Board& cur : level) {
                ms.clear();
                singleMoves(cur, side, r.d1, ms);
                for (const Move& m : ms) {
                    Board nb = cur;
                    nb.apply(side, m);
                    if (seen.insert(key(nb)).second) next.push_back(nb);
                }
            }
            if (next.empty()) break;
            level = std::move(next);
        }
        return level;
    }
    // non-doubles: try both orders
    std::vector<Board> two, oneHi, oneLo;
    std::unordered_set<std::string> seen2, seenHi, seenLo;
    int hi = std::max(r.d1, r.d2), lo = std::min(r.d1, r.d2);
    for (int order = 0; order < 2; ++order) {
        int first = order == 0 ? hi : lo, second = order == 0 ? lo : hi;
        std::vector<Move> m1;
        singleMoves(b, side, first, m1);
        for (const Move& a : m1) {
            Board nb = b;
            nb.apply(side, a);
            if (first == hi) { if (seenHi.insert(key(nb)).second) oneHi.push_back(nb); }
            else if (seenLo.insert(key(nb)).second) oneLo.push_back(nb);
            ms.clear();
            singleMoves(nb, side, second, ms);
            for (const Move& c : ms) {
                Board nb2 = nb;
                nb2.apply(side, c);
                if (seen2.insert(key(nb2)).second) two.push_back(nb2);
            }
        }
    }
    if (!two.empty()) return two;
    if (!oneHi.empty()) return oneHi;
    if (!oneLo.empty()) return oneLo;
    return {b};
}

// ------------------------------------------------------------ evaluation helpers
bool hasContact(const Board& b) {
    int m0 = 0, m1 = 0;
    for (int i = 25; i >= 1; --i) if (b.p[0][i]) { m0 = i; break; }
    for (int i = 25; i >= 1; --i) if (b.p[1][i]) { m1 = i; break; }
    return m0 + m1 > 25;
}

// Number of the 36 rolls with which the opponent of `side` can hit side's blot on point p.
static int shotsOn(const Board& b, int side, int p) {
    const auto& own = b.p[side];
    const auto& hit = b.p[1 - side];
    const int t = 25 - p;  // the blot's point in the hitter's numbering
    auto open = [&](int x) { return x >= 1 && own[25 - x] < 2; };
    const bool barOnly = hit[kBar] > 0;
    int count = 0;
    for (int a = 1; a <= 6; ++a)
        for (int c = a; c <= 6; ++c) {
            bool hits = false;
            for (int q = 25; q > t && !hits; --q) {
                if (!hit[q] || (barOnly && q != kBar)) continue;
                int d = q - t;
                if (d == a || d == c) hits = true;
                else if (a != c) hits = d == a + c && (open(q - a) || open(q - c));
                else
                    for (int k = 2; k <= 4 && !hits; ++k)
                        if (d == k * a) {
                            bool ok = true;
                            for (int j = 1; j < k; ++j) ok = ok && open(q - j * a);
                            hits = ok;
                        }
            }
            if (hits) count += a == c ? 1 : 2;
        }
    return count;
}

// Value of owning a made point, by point number (own perspective).
static const double kPointValue[25] = {0,   1.0, 2.0, 3.0, 5.0, 6.5, 5.5, 5.0, 3.5, 2.0, 1.5, 1.0, 0.8,
                                        0.5, 0.5, 0.5, 0.5, 0.5, 1.0, 2.5, 4.0, 4.0, 3.0, 2.5, 2.0};
static const double kPrimeBonus[7] = {0, 0, 1.5, 4, 9, 15, 24};

// Longest run of made points for `side`, counted only if the opponent still has
// checkers behind it (that must pass it).
static double primeValue(const Board& b, int side) {
    const auto& me = b.p[side];
    const auto& op = b.p[1 - side];
    // lowest own-perspective point any opponent checker still has to pass from
    int oppRear = 26;  // own-perspective position of opponent's rearmost checker
    for (int q = 25; q >= 1; --q)
        if (op[q]) { oppRear = 25 - q; break; }
    double best = 0;
    int run = 0;
    for (int p = 1; p <= 24; ++p) {
        if (me[p] >= 2) ++run; else run = 0;
        if (run >= 2) {
            int low = p - run + 1;
            if (oppRear < low) best = std::max(best, kPrimeBonus[std::min(run, 6)]);
        }
    }
    return best;
}

static double structure(const Board& b, int side) {
    const auto& me = b.p[side];
    double s = 0;
    for (int p = 1; p <= 24; ++p) {
        if (me[p] >= 2) s += kPointValue[p];
        if (me[p] > 5) s -= (me[p] - 5) * 1.0;  // heavy stacks are inflexible
    }
    return s + primeValue(b, side);
}

double evaluate(const Board& b, int side) {
    const int o = 1 - side;
    const auto& me = b.p[side];
    const auto& op = b.p[o];
    double score = b.pipCount(o) - b.pipCount(side);

    if (!hasContact(b)) {
        // Pure race: pips dominate; small penalty for wasteful stacking in the home board.
        for (int p = 1; p <= 6; ++p) score -= std::max(0, me[p] - 3) * 0.4;
        return score + me[kOff] * 0.2;
    }

    // Blot exposure: expected pips lost (plus tempo) if hit.
    double blotLoss = 0;
    for (int p = 1; p <= 24; ++p)
        if (me[p] == 1) {
            int sh = shotsOn(b, side, p);
            if (sh) blotLoss += sh / 36.0 * ((25 - p) + 10.0);
        }

    score -= blotLoss;
    score += 1.6 * structure(b, side) - 1.0 * structure(b, o);

    // Opponent on the bar against a strong home board.
    int closed = 0;
    for (int p = 1; p <= 6; ++p) if (me[p] >= 2) ++closed;
    score += op[kBar] * (2.0 + 1.6 * closed);

    // My own checkers on the bar against their board.
    int theirClosed = 0;
    for (int q = 1; q <= 6; ++q) if (op[q] >= 2) ++theirClosed;
    score -= me[kBar] * (1.0 + 1.6 * theirClosed);
    return score;
}

// ------------------------------------------------------------ levels
namespace {
// Deterministic standard-normal noise from a hash of the position and a salt.
double hashNoise(const Board& b, int side, uint64_t salt) {
    uint64_t h = 1469598103934665603ull ^ (salt * 0x9E3779B97F4A7C15ull) ^ uint64_t(side);
    const auto* bytes = reinterpret_cast<const unsigned char*>(&b.p);
    for (size_t i = 0; i < sizeof b.p; ++i) { h ^= bytes[i]; h *= 1099511628211ull; }
    auto unit = [&h]() {  // splitmix64 -> (0,1)
        h += 0x9E3779B97F4A7C15ull;
        uint64_t z = h;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return (double(z >> 11) + 0.5) / 9007199254740992.0;
    };
    double u1 = unit(), u2 = unit();
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(6.283185307179586 * u2);
}
}  // namespace

// Evaluation noise per level (standard deviation, evaluation units), calibrated with
// tools/ai_levels.cpp (see tools/ai_levels_results.txt).
constexpr double kNoiseBeginner = 15, kNoiseCasual = 8, kNoiseIntermediate = 5, kNoiseAdvanced = 2.5;

AiSettings aiSettings(AiLevel l) {
    switch (l) {
        case AiLevel::Beginner: return {1, kNoiseBeginner, 0.16, false};
        case AiLevel::Casual: return {1, kNoiseCasual, 0.10, false};
        case AiLevel::Intermediate: return {1, kNoiseIntermediate, 0.06, false};
        case AiLevel::Advanced: return {1, kNoiseAdvanced, 0.03, false};
        case AiLevel::Expert: return {1, 0, 0, true};
        case AiLevel::Grandmaster: return {2, 0, 0, true, true, 3};
        case AiLevel::WorldClass: default: return {2, 0, 0, true, true};
    }
}
const wchar_t* aiLevelName(AiLevel l) {
    static const wchar_t* n[] = {L"", L"Beginner", L"Casual", L"Intermediate", L"Advanced", L"Expert", L"World class", L"Grandmaster"};
    int i = int(l);
    return i >= 1 && i <= kAiLevels ? n[i] : L"?";
}
const wchar_t* aiLevelDescription(AiLevel l) {
    switch (l) {
        case AiLevel::Beginner: return L"Beginner (many mistakes)";
        case AiLevel::Casual: return L"Casual";
        case AiLevel::Intermediate: return L"Intermediate";
        case AiLevel::Advanced: return L"Advanced (occasional mistakes)";
        case AiLevel::Expert: return L"Expert (no deliberate mistakes)";
        case AiLevel::Grandmaster: return L"Grandmaster (GNU 3-ply: takes seconds to move)";
        case AiLevel::WorldClass: default: return L"World class (GNU Backgammon neural net, 2-ply)";
    }
}

// ------------------------------------------------------------ play selection
Play choosePlay(const Board& b, int side, Roll r, const AiSettings& st) {
    if (st.exactBearoff && isPureBearoff(b, side)) return chooseBearoff(b, side, r, BearoffMode::Best);
    if (st.gnubg && gnubg::ready()) return gnubg::bestPlay(b, side, r, st.gnuPlies);

    std::vector<Board> cands = uniqueResults(b, side, r);
    std::vector<std::pair<double, size_t>> ranked;
    uint64_t salt = uint64_t(st.noise * 1000) + 17;
    for (size_t i = 0; i < cands.size(); ++i) {
        double v = evaluate(cands[i], side);
        if (st.noise > 0 && cands.size() > 1) v += st.noise * hashNoise(cands[i], side, salt);
        ranked.push_back({v, i});
    }
    std::sort(ranked.begin(), ranked.end(), [](auto& x, auto& y) { return x.first > y.first; });

    size_t bestIdx = ranked.empty() ? 0 : ranked[0].second;
    if (st.ply >= 2 && ranked.size() > 1) {
        // 2-ply: for the top candidates, average the opponent's best reply over all 21 rolls.
        size_t topN = std::min<size_t>(12, ranked.size());
        double bestVal = -1e300;
        for (size_t k = 0; k < topN; ++k) {
            const Board& cand = cands[ranked[k].second];
            double total = 0;
            for (int a = 1; a <= 6; ++a)
                for (int c = a; c <= 6; ++c) {
                    double replyBest = -1e300;
                    for (const Board& rep : uniqueResults(cand, 1 - side, Roll{a, c}))
                        replyBest = std::max(replyBest, evaluate(rep, 1 - side));
                    total += (a == c ? 1 : 2) * replyBest;
                }
            double val = -total / 36.0;
            if (val > bestVal) { bestVal = val; bestIdx = ranked[k].second; }
        }
    }

    // Return a concrete move sequence that reaches the chosen position.
    std::vector<Play> plays = legalPlays(b, side, r);
    if (!cands.empty())
        for (Play& p : plays)
            if (p.result == cands[bestIdx]) return p;
    return plays.empty() ? Play{{}, b} : plays[0];
}

// ------------------------------------------------------------ cube
double winProbability(const Board& b, int s) {
    if (!hasContact(b)) {
        double x = b.pipCount(s), y = b.pipCount(1 - s);
        if (x == 0) return 1.0;
        if (y == 0) return 0.0;
        double z = (y - x + 4.0) / (1.1 * std::sqrt(x + y));
        return 0.5 * std::erfc(-z / std::sqrt(2.0));
    }
    double e = -evaluate(b, 1 - s) + 4.0;  // +4: being on roll
    // (45: fitted to GNU Backgammon's chances with tools/cube_levels.cpp)
    return 1.0 / (1.0 + std::exp(-e / 45.0));
}

namespace {
int g_cubeTrials = 0;
}
void setCubePlayoutTrials(int trials) { g_cubeTrials = std::max(0, trials); }
int cubePlayoutTrials() { return g_cubeTrials; }

// The cube for GNU's analysis: unlimited games are judged as a very long match, since it has no money cube.
void cubeContext(const Match& m) {
    if (m.length() > 0) useMatchForEngine(m);
    else gnubg::setLongMatch(m.cubeOwner());
}

// What GNU thinks of `doubler`'s cube, in points at the cube's value: `gain` of doubling now over waiting (negative: too
// early, or too good), `take`: what the other side loses by taking instead of dropping (negative: a take).
struct CubeView { double gain, take; };
static CubeView cubeView(const Match& m, int doubler) {
    cubeContext(m);
    const gnubg::CubeAdvice a = gnubg::cubeAdvice(m.board(), doubler, 0);
    const double pv = std::max(1e-6, gnubg::pointValue());
    useMatchForEngine(m);
    return {(std::min(a.mwcDoubleTake, a.mwcDoublePass) - a.mwcNoDouble) / pv, (a.mwcDoubleTake - a.mwcDoublePass) / pv};
}

// A weaker level's misjudgement, never more than 1.5 standard deviations: it errs, but not absurdly.
static double cubeError(const Board& b, int side, AiLevel level, uint64_t salt) {
    return aiSettings(level).cubeNoise * std::clamp(hashNoise(b, side, salt), -1.5, 1.5);
}

bool aiShouldDouble(const Match& m, AiLevel level) {
    if (!m.canDouble()) return false;
    const int me = m.turn(), op = 1 - me;
    const Board& b = m.board();
    if (aiSettings(level).gnubg && gnubg::ready()) {  // GNU's cube analysis at full depth
        cubeContext(m);
        const int plies = aiSettings(level).gnuPlies;
        const bool yes = g_cubeTrials && plies == 2 ? gnubg::cubeDecision(b, me, g_cubeTrials).doubleIt : gnubg::cubeAdvice(b, me, plies).shouldDouble;
        useMatchForEngine(m);
        return yes;
    }
    // Post-Crawford: the trailer doubles at once (the leader has nothing to lose by dropping... or must take).
    if (m.length() && m.score(op) == m.length() - 1 && m.score(me) < m.length() - 1) return true;
    const double error = cubeError(b, me, level, 101);
    if (gnubg::ready()) return cubeView(m, me).gain + error > 0;
    // without the network's file: the built-in estimate
    if (!hasContact(b)) {
        double x = b.pipCount(me), y = b.pipCount(op);
        return (y - x) / x + error * 0.5 >= (m.cubeOwner() < 0 ? 0.08 : 0.09);
    }
    const double p = winProbability(b, me) + error * 0.5;
    return p >= 0.70 && p <= 0.92;
}

bool aiShouldTake(const Match& m, AiLevel level) {
    const int doubler = m.turn(), me = 1 - doubler;
    const Board& b = m.board();
    if (aiSettings(level).gnubg && gnubg::ready()) {
        cubeContext(m);  // the cube is still at its old value while the double is offered
        const int plies = aiSettings(level).gnuPlies;
        const bool yes = g_cubeTrials && plies == 2 ? gnubg::cubeDecision(b, doubler, g_cubeTrials).take : gnubg::shouldTake(b, doubler, plies);
        useMatchForEngine(m);
        return yes;
    }
    // Taking costs nothing if dropping would lose the match anyway.
    if (m.length() && m.score(doubler) + m.cube() >= m.length()) return true;
    const double error = cubeError(b, me, level, 202);
    if (gnubg::ready()) return cubeView(m, doubler).take <= error;
    if (!hasContact(b)) {
        double x = b.pipCount(doubler), y = b.pipCount(me);
        return (y - x) / x - error * 0.5 <= 0.12;
    }
    return 1.0 - winProbability(b, doubler) + error * 0.5 >= 0.23;
}

Play recommendPlay(const Board& b, int side, Roll r) { return choosePlay(b, side, r, AiLevel::WorldClass); }

void useMatchForEngine(const Match& m) {
    if (m.length() <= 0) { gnubg::setMoney(); return; }
    gnubg::MatchContext c;
    c.length = m.length();
    c.away[0] = m.length() - m.score(0);
    c.away[1] = m.length() - m.score(1);
    c.cube = m.cube();
    c.owner = m.cubeOwner();
    c.crawford = m.crawfordGame();
    gnubg::setMatch(c);
}
bool usingGnubg() { return gnubg::ready(); }

}  // namespace bg
