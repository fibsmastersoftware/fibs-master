// Which fixed rule wins more when it starts with the race, and not only once all checkers are home?
//
// "Regular" and "Smooth" are BearoffMode::Usual and Gaps (core/bearoff.h). Each can bring the checkers home and then bear
// them off, so there are four combinations. The starts are the first race positions of computer-vs-computer games. The way
// home is played out many times, with the same dice for all four; from there on everything is exact. The opponent brings
// the checkers home as Regular and then bears off perfectly. Gammons are not counted.
//
// Usage: race_study [games] [trials]      (default 4000 200)
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <unordered_map>
#include <vector>

#include "core/ai.h"
#include "core/bearoff.h"
#include "core/match.h"

using namespace bg;

namespace {
constexpr int K = 50;
using Dist = std::array<double, K + 1>;  // chance to be finished on exactly that roll
using Side = std::array<int8_t, 26>;

Board boardOf(const Side& s) {
    Board b{};
    b.p[0] = s;
    b.p[1][kOff] = 15;
    return b;
}
int key(const Side& s) {
    int k = 0;
    for (int i = 1; i <= 6; ++i) k = k * 16 + s[i];
    return k;
}

// Exact from any position with all checkers home, playing one method to the end.
struct Home {
    BearoffMode mode;
    std::unordered_map<int, Dist> done;
    const Dist& of(const Side& s) {
        const int k = key(s);
        if (auto it = done.find(k); it != done.end()) return it->second;
        Dist d{};
        if (!k) d[0] = 1;
        else
            for (int a = 1; a <= 6; ++a)
                for (int c = a; c <= 6; ++c) {
                    const Side next = chooseBearoff(boardOf(s), 0, Roll{a, c}, mode).result.p[0];
                    const Dist& n = of(next);
                    for (int i = 0; i < K; ++i) d[i + 1] += (a == c ? 1.0 : 2.0) / 36 * n[i];
                }
        return done.emplace(k, d).first->second;
    }
};

double mean(const Dist& d) {
    double e = 0;
    for (int i = 0; i <= K; ++i) e += i * d[i];
    return e;
}
double winFirst(const Dist& a, const Dist& b) {
    double w = 0, left = 1;
    for (int k = 1; k <= K; ++k) { w += a[k] * left; left -= b[k]; }
    return w;
}
}  // namespace

int main(int argc, char** argv) {
    const int games = argc > 1 ? std::atoi(argv[1]) : 4000, trials = argc > 2 ? std::atoi(argv[2]) : 200;
    prepareBearoffTable();
    Home usual{BearoffMode::Usual, {}}, gaps{BearoffMode::Gaps, {}}, best{BearoffMode::Best, {}};
    struct Way { const char* name; BearoffMode in; Home* home; };
    Way ways[] = {{"Regular home, Regular off", BearoffMode::Usual, &usual}, {"Regular home, Smooth off", BearoffMode::Usual, &gaps},
                  {"Smooth home, Regular off", BearoffMode::Gaps, &usual},    {"Smooth home, Smooth off", BearoffMode::Gaps, &gaps},
                  {"(Regular home, best off)", BearoffMode::Usual, &best}};
    constexpr int W = 5;

    std::vector<std::array<Side, 2>> starts;
    Dice dice;
    for (int g = 0; g < games; ++g) {
        Match m(0);
        while (!m.openingRoll(dice.rollDie(), dice.rollDie())) {}
        for (int t = 0; t < 2000 && m.phase() != Phase::GameOver; ++t) {
            if (m.phase() == Phase::PreRoll) m.roll(dice.roll());
            const Board b = m.turnState().startBoard();
            const int s = m.turn();
            if (isRace(b, s)) {
                if (!b.allHome(s)) starts.push_back({b.p[s], b.p[1 - s]});
                break;
            }
            Play play = choosePlay(b, s, m.turnState().roll(), AiLevel::Expert);
            for (auto& mv : play.moves) m.turnStateMut().playMove(mv);
            m.commitTurn();
        }
    }
    std::mt19937 rng(20261226);
    std::uniform_int_distribution<int> die(1, 6);
    auto play = [&](const Side& from, int first, int last, std::array<Dist, W>& out) {
        for (int w = first; w < last; ++w) out[w].fill(0);
        for (int t = 0; t < trials; ++t) {
            std::array<Roll, K> rolls;
            for (auto& r : rolls) r = Roll{die(rng), die(rng)};
            for (int w = first; w < last; ++w) {
                Board b = boardOf(from);
                int n = 0;
                while (!b.allHome(0) && n < K) { b = chooseBearoff(b, 0, rolls[n], ways[w].in).result; ++n; }
                const Dist& d = ways[w].home->of(b.p[0]);
                for (int i = 0; i + n <= K; ++i) out[w][i + n] += d[i] / trials;
            }
        }
    };
    struct Sum { double rolls = 0, win = 0, diff = 0, diff2 = 0; } all[W], close[W];
    int nClose = 0;
    for (auto& s : starts) {
        std::array<Dist, W> mine, theirs;
        play(s[0], 0, W, mine);
        play(s[1], W - 1, W, theirs);
        const double base = winFirst(mine[0], theirs[W - 1]);
        const bool isClose = base > 0.2 && base < 0.8;
        nClose += isClose;
        for (int w = 0; w < W; ++w) {
            const double p = winFirst(mine[w], theirs[W - 1]), e = mean(mine[w]);
            for (Sum* q : {&all[w], isClose ? &close[w] : nullptr})
                if (q) { q->rolls += e; q->win += p; q->diff += p - base; q->diff2 += (p - base) * (p - base); }
        }
    }
    auto report = [&](const char* title, const Sum* s, int n) {
        std::printf("\n=== %s: %d ===\n%-28s %10s %9s %22s\n", title, n, "method", "avg rolls", "wins", "against Regular all");
        for (int w = 0; w < W; ++w) {
            const double d = s[w].diff / n, se = std::sqrt(std::max(0.0, s[w].diff2 / n - d * d) / n);
            std::printf("%-28s %10.4f %8.2f%% %+10.3f%% +- %.3f\n", ways[w].name, s[w].rolls / n, 100 * s[w].win / n, 100 * d, 200 * se);
        }
    };
    std::printf("%d games, %d trials for each start\n", games, trials);
    report("Race starts, not all home", all, int(starts.size()));
    report("... of them close (20 to 80% wins)", close, nClose);
}
