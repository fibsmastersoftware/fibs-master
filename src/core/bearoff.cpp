#include "core/bearoff.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace bg {
namespace {
using Pos = std::array<int, 7>;  // c[1..6] = checkers on each home point

int pack(const Pos& c) {
    int k = 0;
    for (int i = 1; i <= 6; ++i) k = k * 16 + c[i];
    return k;
}
int pips(const Pos& c) {
    int s = 0;
    for (int i = 1; i <= 6; ++i) s += i * c[i];
    return s;
}
int count(const Pos& c) {
    int s = 0;
    for (int i = 1; i <= 6; ++i) s += c[i];
    return s;
}
int highest(const Pos& c) {
    for (int i = 6; i >= 1; --i)
        if (c[i]) return i;
    return 0;
}
int occupied(const Pos& c) {
    int s = 0;
    for (int i = 1; i <= 6; ++i) s += c[i] > 0;
    return s;
}
Pos homeOf(const Board& b, int side) {
    Pos p{};
    for (int i = 1; i <= 6; ++i) p[i] = b.p[side][i];
    return p;
}

// ---- simple methods, one die at a time
bool canBearOff(const Pos& c, int d) { return c[d] > 0 || (count(c) > 0 && highest(c) < d); }
Pos heuristicOne(const Pos& c, int d, BearoffMode m) {
    if (!count(c)) return c;
    Pos n = c;
    if (canBearOff(c, d)) {
        --n[c[d] ? d : highest(c)];
        return n;
    }
    if (m == BearoffMode::Usual) {
        int h = highest(c);
        --n[h];
        ++n[h - d];
        return n;
    }
    Pos best{};
    int bestScore = -1;
    for (int p = 6; p > d; --p) {
        if (!c[p]) continue;
        Pos t = c;
        --t[p];
        ++t[p - d];
        int score = occupied(t) * 10000 + c[p] * 100 + p;  // most points covered, then biggest stack, then highest
        if (score > bestScore) { bestScore = score; best = t; }
    }
    return best;
}
// One die with a checker still outside: into the home board if one gets there (the highest point wastes least; for Gaps an
// empty point first), else the rearmost.
void bringIn(std::array<int8_t, 26>& c, int d, BearoffMode m) {
    int from = 24, best = -1;
    while (from > 6 && !c[from]) --from;
    for (int p = 24; p > 6; --p) {
        const int to = p - d;
        if (!c[p] || to > 6) continue;
        const int score = (m == BearoffMode::Gaps && !c[to] ? 100 : 0) + to;
        if (score > best) { best = score; from = p; }
    }
    --c[from];
    ++c[from - d];
}
Pos heuristicRoll(Pos c, Roll r, BearoffMode m) {
    if (r.isDouble()) {
        for (int i = 0; i < 4; ++i) c = heuristicOne(c, r.d1, m);
        return c;
    }
    c = heuristicOne(c, std::max(r.d1, r.d2), m);
    return heuristicOne(c, std::min(r.d1, r.d2), m);
}

// ---- best-play table
std::unordered_map<int, float> g_E;
std::once_flag g_once;

void legalOne(const Pos& c, int d, std::vector<Pos>& out) {
    if (!count(c)) { out.push_back(c); return; }
    if (c[d]) { Pos n = c; --n[d]; out.push_back(n); }
    for (int p = d + 1; p <= 6; ++p)
        if (c[p]) { Pos n = c; --n[p]; ++n[p - d]; out.push_back(n); }
    int h = highest(c);
    if (!c[d] && h < d) { Pos n = c; --n[h]; out.push_back(n); }
}

void buildTable() {
    std::vector<Pos> all;
    Pos c{};
    for (c[1] = 0; c[1] <= 15; ++c[1])
        for (c[2] = 0; c[1] + c[2] <= 15; ++c[2])
            for (c[3] = 0; c[1] + c[2] + c[3] <= 15; ++c[3])
                for (c[4] = 0; c[1] + c[2] + c[3] + c[4] <= 15; ++c[4])
                    for (c[5] = 0; c[1] + c[2] + c[3] + c[4] + c[5] <= 15; ++c[5])
                        for (c[6] = 0; count(c) <= 15; ++c[6]) all.push_back(c);
    std::stable_sort(all.begin(), all.end(), [](const Pos& x, const Pos& y) { return pips(x) < pips(y); });
    g_E.reserve(all.size() * 2);
    g_E[0] = 0;
    std::vector<Pos> a, b;
    for (const Pos& p : all) {
        if (!count(p)) continue;
        double e = 1;
        for (int d1 = 1; d1 <= 6; ++d1)
            for (int d2 = d1; d2 <= 6; ++d2) {
                int steps = d1 == d2 ? 4 : 2;
                float best = 1e9f;
                for (int order = 0; order < (d1 == d2 ? 1 : 2); ++order) {
                    a.assign(1, p);
                    for (int s = 0; s < steps; ++s) {
                        int d = d1 == d2 ? d1 : ((s == 0) == (order == 0) ? d1 : d2);
                        b.clear();
                        for (auto& q : a) legalOne(q, d, b);
                        a.swap(b);
                    }
                    for (auto& q : a) best = std::min(best, g_E.at(pack(q)));
                }
                e += (d1 == d2 ? 1.0 / 36 : 2.0 / 36) * best;
            }
        g_E[pack(p)] = float(e);
    }
}
float expected(const Pos& p) {
    prepareBearoffTable();
    return g_E.at(pack(p));
}
}  // namespace

void prepareBearoffTable() { std::call_once(g_once, buildTable); }

const wchar_t* bearoffModeName(BearoffMode m) {
    switch (m) {
        case BearoffMode::Usual: return L"Regular";
        case BearoffMode::Gaps: return L"Smooth";
        case BearoffMode::Best: return L"GNU";
        default: return L"Off";
    }
}

bool isPureBearoff(const Board& b, int side) {
    if (!b.allHome(side) || b.onBoard(side) == 0) return false;
    int mine = 0, theirs = 0;  // highest occupied point (25 = bar), each in its own numbering
    for (int q = 25; q >= 1 && !mine; --q)
        if (b.p[side][q]) mine = q;
    for (int q = 25; q >= 1 && !theirs; --q)
        if (b.p[1 - side][q]) theirs = q;
    return mine + theirs <= 25;  // their checker on their point q sits on my point 25 - q
}

bool isRace(const Board& b, int side) {
    if (b.onBoard(side) == 0 || b.onBoard(1 - side) == 0 || b.bar(side) || b.bar(1 - side)) return false;
    int far[2] = {24, 24};
    for (int s = 0; s < 2; ++s)
        while (!b.p[s][far[s]]) --far[s];
    return far[0] + far[1] <= 24;
}

bool gammonRisk(const Board& b, int side) {
    if (b.off(side)) return false;
    double need = 0;  // pips to bring everyone home
    for (int q = 7; q <= 25; ++q) need += (q - 6) * b.p[side][q];
    const double ours = need / 8.17 + 1, theirs = std::max(b.pipCount(1 - side) / 8.17 + 0.5, b.onBoard(1 - side) / 2.3);
    return theirs - ours < 3;  // rolls to spare
}

Play chooseBearoff(const Board& b, int side, Roll r, BearoffMode m) {
    auto plays = legalPlays(b, side, r);
    if (plays.size() <= 1 || m == BearoffMode::Off) return plays.front();
    if (!b.allHome(side)) {
        Board t = b;
        const int hi = std::max(r.d1, r.d2), lo = std::min(r.d1, r.d2);
        for (int d : r.isDouble() ? std::vector<int>{hi, hi, hi, hi} : std::vector<int>{hi, lo}) {
            if (!t.allHome(side)) { bringIn(t.p[side], d, m); continue; }
            const Pos c = homeOf(t, side), n = heuristicOne(c, d, m);
            for (int i = 1; i <= 6; ++i) t.p[side][i] = int8_t(n[i]);
            t.p[side][kOff] = int8_t(t.p[side][kOff] + count(c) - count(n));
        }
        for (auto& p : plays)
            if (p.result == t) return p;
        return plays.front();
    }
    if (m != BearoffMode::Best) {
        int target = pack(heuristicRoll(homeOf(b, side), r, m));
        for (auto& p : plays)
            if (pack(homeOf(p.result, side)) == target) return p;
        return plays.front();  // not expected: the methods only make legal single-die moves. Never the exact table here
    }
    const Play* best = &plays.front();
    float bestE = 1e9f;
    for (auto& p : plays) {
        float e = expected(homeOf(p.result, side));
        if (e < bestE) { bestE = e; best = &p; }
    }
    return *best;
}

double bearoffExpectedRolls(const Board& b, int side) { return expected(homeOf(b, side)); }

}  // namespace bg
