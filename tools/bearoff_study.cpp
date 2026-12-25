// Bear-off strategy study.
//
// Compares two simple bear-off methods against the mathematically best play, exactly
// (no simulation) over every possible home-board position of up to 15 checkers:
//   "usual" - for each die: bear a checker off if the die allows it, otherwise move the
//             back-most (highest) checker forward.
//   "gaps"  - for each die: bear a checker off if the die allows it, otherwise make the
//             move that leaves the most points occupied (fill empty points, don't strip
//             points), so more future numbers bear a checker off.
//   "best"  - the play that minimises the expected number of rolls to finish
//             (dynamic programming over all positions; the reference).
// Each method is also tried playing the higher die first (H) and the lower die first (L).
//
// Positions for the "real games" figures come from computer-vs-computer games: the
// position each side has when it first gets all its checkers home with no contact.
//
// Usage: bearoff_study [games]      (default 10000)
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "core/ai.h"
#include "core/match.h"

using namespace bg;

namespace {
using Pos = std::array<int, 7>;  // c[1..6] = checkers on each home point; c[0] unused
constexpr int K = 60;            // distributions tracked up to K rolls (tail is negligible)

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

// All legal single-die results (rules: exact bear-off, move inside, or bear off the
// highest checker only when no checker is above the die).
std::vector<Pos> legalOne(const Pos& c, int d) {
    std::vector<Pos> out;
    if (!count(c)) return out;
    if (c[d]) { Pos n = c; --n[d]; out.push_back(n); }
    for (int p = d + 1; p <= 6; ++p)
        if (c[p]) { Pos n = c; --n[p]; ++n[p - d]; out.push_back(n); }
    int h = highest(c);
    if (!c[d] && h < d) { Pos n = c; --n[h]; out.push_back(n); }
    return out;
}

bool canBearOff(const Pos& c, int d) { return c[d] > 0 || (highest(c) < d && count(c) > 0); }
Pos bearOff(const Pos& c, int d) {
    Pos n = c;
    if (c[d]) --n[d];
    else --n[highest(c)];
    return n;
}

enum Strat { Usual, Gaps };
Pos heuristicOne(const Pos& c, int d, Strat s) {
    if (!count(c)) return c;
    if (canBearOff(c, d)) return bearOff(c, d);
    if (s == Usual) {
        int h = highest(c);  // h > d here
        Pos n = c; --n[h]; ++n[h - d];
        return n;
    }
    Pos best{}; int bestScore = -1;
    for (int p = 6; p > d; --p) {
        if (!c[p]) continue;
        Pos n = c; --n[p]; ++n[p - d];
        // most occupied points; then take from the biggest stack; then the higher point
        int score = occupied(n) * 10000 + c[p] * 100 + p;
        if (score > bestScore) { bestScore = score; best = n; }
    }
    return best;
}
Pos heuristicRoll(Pos c, int a, int b, Strat s, bool highFirst) {
    if (a == b) {
        for (int i = 0; i < 4; ++i) c = heuristicOne(c, a, s);
        return c;
    }
    int first = highFirst ? std::max(a, b) : std::min(a, b), second = a + b - first;
    c = heuristicOne(c, first, s);
    return heuristicOne(c, second, s);
}
std::vector<Pos> allPlays(const Pos& c, int a, int b) {
    std::vector<Pos> cur{c};
    std::vector<int> seq = a == b ? std::vector<int>{a, a, a, a} : std::vector<int>{a, b};
    auto run = [&](std::vector<int> order) {
        std::vector<Pos> layer{c};
        for (int d : order) {
            std::vector<Pos> next;
            for (auto& p : layer) {
                auto r = legalOne(p, d);
                if (r.empty()) next.push_back(p);  // finished already
                next.insert(next.end(), r.begin(), r.end());
            }
            layer.swap(next);
        }
        return layer;
    };
    auto r1 = run(seq);
    if (a != b) {
        auto r2 = run({b, a});
        r1.insert(r1.end(), r2.begin(), r2.end());
    }
    return r1;
}

struct Rolls { int a, b; double p; };
std::vector<Rolls> rolls() {
    std::vector<Rolls> r;
    for (int a = 1; a <= 6; ++a)
        for (int b = a; b <= 6; ++b) r.push_back({a, b, a == b ? 1.0 / 36 : 2.0 / 36});
    return r;
}

struct Table {
    std::vector<double> E;                  // expected rolls
    std::vector<std::array<double, K + 1>> D;  // D[k] = P(finish on exactly roll k), D[K] holds the tail
};
}  // namespace

int main(int argc, char** argv) {
    int games = argc > 1 ? std::atoi(argv[1]) : 10000;

    // ---- enumerate all positions, sorted by pip count (moves always lower the pips)
    std::vector<Pos> all;
    Pos c{};
    for (c[1] = 0; c[1] <= 15; ++c[1]) for (c[2] = 0; c[1] + c[2] <= 15; ++c[2])
    for (c[3] = 0; c[1] + c[2] + c[3] <= 15; ++c[3]) for (c[4] = 0; c[1] + c[2] + c[3] + c[4] <= 15; ++c[4])
    for (c[5] = 0; c[1] + c[2] + c[3] + c[4] + c[5] <= 15; ++c[5])
    for (c[6] = 0; count(c) <= 15; ++c[6]) all.push_back(c);
    std::stable_sort(all.begin(), all.end(), [](const Pos& x, const Pos& y) { return pips(x) < pips(y); });
    std::vector<int> index(1 << 24, -1);
    for (size_t i = 0; i < all.size(); ++i) index[pack(all[i])] = int(i);
    std::printf("Positions: %zu (every home board with 0-15 checkers)\n", all.size());

    const auto R = rolls();
    const int N = int(all.size());
    const char* names[5] = {"best play (reference)", "usual, higher die first", "usual, lower die first",
                            "gaps,  higher die first", "gaps,  lower die first"};
    std::vector<Table> T(5);
    for (auto& t : T) { t.E.assign(N, 0); t.D.assign(N, {}); t.D[0][0] = 1; }

    for (int i = 1; i < N; ++i) {
        const Pos& p = all[i];
        for (int s = 0; s < 5; ++s) {
            double e = 1;
            std::array<double, K + 1> d{};
            for (auto& r : R) {
                int j;
                if (s == 0) {
                    j = -1;
                    for (auto& q : allPlays(p, r.a, r.b)) {
                        int k = index[pack(q)];
                        if (j < 0 || T[0].E[k] < T[0].E[j]) j = k;
                    }
                } else {
                    Strat st = s <= 2 ? Usual : Gaps;
                    bool hi = s == 1 || s == 3;
                    j = index[pack(heuristicRoll(p, r.a, r.b, st, hi))];
                }
                e += r.p * T[s].E[j];
                for (int k = 0; k < K; ++k) d[k + 1] += r.p * T[s].D[j][k];
                d[K] += r.p * T[s].D[j][K];
            }
            T[s].E[i] = e;
            T[s].D[i] = d;
        }
    }

    // P(first roller with distribution A finishes before the opponent with B)
    auto winFirst = [](const std::array<double, K + 1>& A, const std::array<double, K + 1>& B) {
        double w = 0, bAtLeast = 1;  // P(B finishes on roll >= k)
        for (int k = 1; k <= K; ++k) {
            w += A[k] * bAtLeast;
            bAtLeast -= B[k];
        }
        return w;
    };

    // ---- report over a set of positions
    auto report = [&](const char* title, const std::vector<int>& set) {
        std::printf("\n=== %s (%zu positions) ===\n", title, set.size());
        std::printf("%-26s %10s %12s %14s %12s\n", "method", "avg rolls", "extra rolls", "win%% vs best", "cost (win%%)");
        double base = 0, baseW = 0;
        for (int i : set) { base += T[0].E[i]; baseW += winFirst(T[0].D[i], T[0].D[i]); }
        for (int s = 0; s < 5; ++s) {
            double e = 0, w = 0;
            for (int i : set) { e += T[s].E[i]; w += winFirst(T[s].D[i], T[0].D[i]); }
            std::printf("%-26s %10.4f %12.4f %13.2f%% %11.2f%%\n", names[s], e / set.size(), (e - base) / set.size(),
                        100 * w / set.size(), 100 * (baseW - w) / set.size());
        }
        // head to head: gaps vs usual (higher die first), position by position
        int better = 0, worse = 0, same = 0;
        double worstGain = 0, worstLoss = 0;
        for (int i : set) {
            double diff = T[1].E[i] - T[3].E[i];  // > 0: gaps needs fewer rolls
            if (diff > 1e-9) ++better; else if (diff < -1e-9) ++worse; else ++same;
            worstGain = std::max(worstGain, diff);
            worstLoss = std::min(worstLoss, diff);
        }
        std::printf("gaps vs usual (higher die first): gaps better in %.1f%%, worse in %.1f%%, identical in %.1f%%\n",
                    100.0 * better / set.size(), 100.0 * worse / set.size(), 100.0 * same / set.size());
        std::printf("  largest gain for gaps %.3f rolls, largest loss %.3f rolls\n", worstGain, -worstLoss);
    };

    std::vector<int> full;
    for (int i = 0; i < N; ++i)
        if (count(all[i]) == 15) full.push_back(i);
    report("All home boards with all 15 checkers", full);

    // ---- real starting positions from computer-vs-computer games
    std::vector<int> real;
    Dice dice;
    for (int g = 0; g < games; ++g) {
        Match m(0);
        while (!m.openingRoll(dice.rollDie(), dice.rollDie())) {}
        bool taken[2] = {false, false};
        for (int t = 0; t < 2000 && m.phase() != Phase::GameOver; ++t) {
            if (m.phase() == Phase::PreRoll) m.roll(dice.roll());
            const Board& b = m.turnState().startBoard();
            int s = m.turn();
            int hiS = 0, hiO = 0;
            for (int q = 25; q >= 1; --q) if (b.p[s][q]) { hiS = q; break; }
            for (int q = 25; q >= 1; --q) if (b.p[1 - s][q]) { hiO = q; break; }
            bool contact = hiS + hiO > 25;
            if (!taken[s] && b.allHome(s) && !contact && b.off(s) == 0) {
                Pos p{};
                for (int q = 1; q <= 6; ++q) p[q] = b.p[s][q];
                real.push_back(index[pack(p)]);
                taken[s] = true;
            }
            Play play = choosePlay(b, s, m.turnState().roll(), AiLevel::Expert);
            for (auto& mv : play.moves) m.turnStateMut().playMove(mv);
            m.commitTurn();
        }
    }
    report("Real bear-off starts from computer-vs-computer games", real);

    // ---- a few illustrative positions
    std::printf("\n=== Examples (expected rolls: best / usual / gaps, higher die first) ===\n");
    std::vector<Pos> ex = {{0, 0, 0, 0, 0, 0, 15}, {0, 3, 3, 3, 2, 2, 2}, {0, 0, 0, 5, 5, 5, 0},
                           {0, 2, 2, 2, 3, 3, 3}, {0, 0, 4, 0, 4, 0, 7}, {0, 0, 0, 0, 3, 4, 8}};
    for (auto& p : ex) {
        int i = index[pack(p)];
        std::printf("  [6pt..1pt] %2d %2d %2d %2d %2d %2d :  %.3f / %.3f / %.3f\n", p[6], p[5], p[4], p[3], p[2], p[1],
                    T[0].E[i], T[1].E[i], T[3].E[i]);
    }
}
