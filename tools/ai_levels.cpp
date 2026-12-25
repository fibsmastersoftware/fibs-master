// Calibrates the computer's difficulty levels.
//
// Method (after GNU Backgammon): each weaker level adds noise to the evaluation of
// every candidate play. For a range of noise amounts this measures
//   * error rate: average equity given up per non-trivial move, judged by the
//     noise-free (Expert) evaluation, converted to equity (1 eval unit ~ 1/30 equity);
//   * win rate against Expert over cubeless games.
// The level noise values in src/core/ai.cpp are then chosen from this table.
// Finally each configured level is measured the same way, plus World class.
//
// Usage: ai_levels [games]   (default 1500 games per row)
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "core/ai.h"
#include "core/bearoff.h"
#include "core/match.h"

using namespace bg;

namespace {
struct Result {
    double errorRate;  // equity per non-trivial move
    double winRate;    // vs Expert, cubeless
    int moves;
};

Result measure(const AiSettings& test, int games, Dice& dice) {
    const AiSettings expert = aiSettings(AiLevel::Expert);
    double err = 0;
    int moves = 0, wins = 0;
    for (int g = 0; g < games; ++g) {
        int testSide = g % 2;  // alternate colours
        Match m(0);
        while (!m.openingRoll(dice.rollDie(), dice.rollDie())) {}
        for (int t = 0; t < 2000 && m.phase() != Phase::GameOver; ++t) {
            if (m.phase() == Phase::PreRoll) m.roll(dice.roll());
            const Board& b = m.turnState().startBoard();
            int s = m.turn();
            Roll r = m.turnState().roll();
            Play play;
            if (s == testSide) {
                play = choosePlay(b, s, r, test);
                // error vs the noise-free 1-ply choice, judged by the noise-free evaluation
                auto results = uniqueResults(b, s, r);
                if (results.size() > 1 && !isPureBearoff(b, s)) {
                    double best = -1e300;
                    for (auto& q : results) best = std::max(best, evaluate(q, s));
                    double loss = best - evaluate(play.result, s);
                    err += loss / 30.0;
                    ++moves;
                }
            } else {
                play = choosePlay(b, s, r, expert);
            }
            for (auto& mv : play.moves) m.turnStateMut().playMove(mv);
            m.commitTurn();
        }
        if (m.phase() == Phase::GameOver && m.lastResult().winner == testSide) ++wins;
    }
    return {moves ? err / moves : 0, double(wins) / games, moves};
}
}  // namespace

int main(int argc, char** argv) {
    int games = argc > 1 ? std::atoi(argv[1]) : 1500;
    Dice dice;
    prepareBearoffTable();
    std::printf("Noise sweep (%d games per row vs Expert, cubeless)\n", games);
    std::printf("%8s %14s %12s\n", "noise", "error/move", "win vs Exp");
    for (double n : {0.0, 1.0, 2.0, 3.0, 4.0, 6.0, 8.0, 11.0, 15.0, 20.0, 30.0}) {
        AiSettings s;
        s.noise = n;
        s.exactBearoff = true;  // same bear-off as Expert, so only the noise differs
        Result r = measure(s, games, dice);
        std::printf("%8.1f %14.4f %11.1f%%\n", n, r.errorRate, 100 * r.winRate);
        std::fflush(stdout);
    }
    std::printf("\nConfigured levels (%d games each vs Expert, cubeless)\n", games);
    std::printf("%-14s %8s %14s %12s\n", "level", "noise", "error/move", "win vs Exp");
    for (int l = 1; l <= kAiLevels; ++l) {
        AiSettings s = aiSettings(AiLevel(l));
        Result r = measure(s, games, dice);
        std::printf("%-14ls %8.1f %14.4f %11.1f%%\n", aiLevelName(AiLevel(l)), s.noise, r.errorRate, 100 * r.winRate);
        std::fflush(stdout);
    }
}
