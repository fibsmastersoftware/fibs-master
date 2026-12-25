// dicetest: roll the game's dice N times and print a fairness report.
// Usage: dicetest [pairs]      (default 10,000,000)
// Uses exactly the same Dice class as the game. Rolls alternate between the two
// sides so the report also shows that both sides receive identical distributions.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/dice.h"
#include "core/dice_stats.h"

int main(int argc, char** argv) {
    long long n = argc > 1 ? std::atoll(argv[1]) : 10'000'000;
    if (n <= 0) { std::puts("usage: dicetest [pairs]"); return 2; }
    bg::Dice dice;
    bg::DiceStats st;

    // Runs of identical consecutive rolls (as in FIBS's dicetest)
    long long runs[13] = {};
    int prevA = 0, prevB = 0, run = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (long long i = 0; i < n; ++i) {
        bg::Roll r = dice.roll();
        st.recordRoll(int(i & 1), r);
        int a = r.d1 < r.d2 ? r.d1 : r.d2, b = r.d1 < r.d2 ? r.d2 : r.d1;
        if (a == prevA && b == prevB) ++run;
        else { if (run) runs[run > 12 ? 12 : run]++; run = 1; prevA = a; prevB = b; }
    }
    if (run) runs[run > 12 ? 12 : run]++;
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    std::printf("%lld rolls of two dice in %.1f s\n\n%s\n", n, secs, st.report().c_str());
    std::puts("Runs of the same (unordered) roll repeated n times in a row:");
    // P(next roll is the same unordered roll) = sum over rolls of P(roll)^2 = 6*(1/36)^2 + 15*(2/36)^2 = 66/1296
    double q = 66.0 / 1296.0;
    long long totalRuns = 0;
    for (int k = 1; k <= 12; ++k) totalRuns += runs[k];
    std::puts("   n     observed     expected");
    for (int k = 1; k <= 8; ++k) {
        double expct = totalRuns * (1 - q) * std::pow(q, k - 1);
        std::printf("  %2d  %11lld  %11.1f\n", k, runs[k], expct);
    }
    return 0;
}
