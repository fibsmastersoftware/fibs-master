// How good are the computer's cube decisions? Games are played out without the cube; before every roll each level is
// asked whether it would double, and near a double whether it would take. GNU Backgammon 2-ply is the judge.
// The errors are in points (equity, at the cube's value). Usage: cube_levels nngnubg.weights [games]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/ai.h"
#include "core/bearoff.h"
#include "core/gnubg_engine.h"
#include "core/match.h"

using namespace bg;

struct Tally {
    int asked = 0, doubles = 0, early = 0, absurd = 0, missed = 0, takes = 0, wrongTakes = 0;
    double loss = 0, worst = 0, takeLoss = 0;
};

int main(int argc, char** argv) {
    if (argc < 2 || !gnubg::init(argv[1])) { std::puts("cube_levels nngnubg.weights [games]"); return 1; }
    const int games = argc > 2 ? std::atoi(argv[2]) : 60;
    prepareBearoffTable();
    double sxy = 0, sxx = 0;  // fit of the built-in win estimate: logit(GNU win) against the evaluation
    for (int length : {0, 7}) {
        Tally t[kAiLevels + 1];
        Dice dice;
        for (int g = 0; g < games; ++g) {
            Match m(length);
            while (!m.openingRoll(dice.rollDie(), dice.rollDie())) {}
            for (int n = 0; n < 400 && m.phase() != Phase::GameOver && m.phase() != Phase::MatchOver; ++n) {
                const int s = m.turn();
                if (m.phase() == Phase::PreRoll) {
                    const Board b = m.board();
                    if (m.length()) useMatchForEngine(m);
                    else gnubg::setLongMatch(-1);
                    const gnubg::CubeAdvice a = gnubg::cubeAdvice(b, s, 2);
                    const double pv = gnubg::pointValue();
                    const double gain = (std::min(a.mwcDoubleTake, a.mwcDoublePass) - a.mwcNoDouble) / pv;
                    const double take = (a.mwcDoublePass - a.mwcDoubleTake) / pv;  // what the taker gains by taking
                    if (!length && hasContact(b)) {
                        const double w = std::clamp(double(gnubg::evaluate(b, s, 1).win), 0.02, 0.98), e = -evaluate(b, 1 - s) + 4.0;
                        sxy += e * std::log(w / (1 - w));
                        sxx += e * e;
                    }
                    for (int l = 1; l <= kAiLevels; ++l) {
                        Tally& y = t[l];
                        ++y.asked;
                        const bool d = aiShouldDouble(m, AiLevel(l));
                        const double loss = d ? std::max(0.0, -gain) : std::max(0.0, gain);
                        y.doubles += d;
                        y.early += d && loss > 0.08;
                        y.absurd += d && loss > 0.25;
                        y.missed += !d && loss > 0.08;
                        y.loss += loss;
                        if (d) y.worst = std::max(y.worst, loss);
                        if (gain > -0.1) {
                            Match o = m;
                            if (!o.offerDouble()) continue;
                            const bool k = aiShouldTake(o, AiLevel(l));
                            const double tl = k ? std::max(0.0, -take) : std::max(0.0, take);
                            ++y.takes;
                            y.wrongTakes += tl > 0.08;
                            y.takeLoss += tl;
                        }
                    }
                    m.roll(dice.roll());
                }
                for (auto& mv : choosePlay(m.turnState().startBoard(), s, m.turnState().roll(), AiLevel::Advanced).moves) m.turnStateMut().playMove(mv);
                m.commitTurn();
            }
        }
        std::printf("\n%s, %d games\n%-13s %8s %8s %8s %8s %8s %8s %8s | %6s %6s %8s\n", length ? "First game of a match to 7" : "Unlimited", games, "level",
                    "turns", "doubles", "early", "absurd", "worst", "missed", "err/turn", "takes", "wrong", "err/take");
        for (int l = 1; l <= kAiLevels; ++l) {
            const Tally& y = t[l];
            std::printf("%-13ls %8d %8d %8d %8d %8.2f %8d %8.4f | %6d %6d %8.4f\n", aiLevelName(AiLevel(l)), y.asked, y.doubles, y.early, y.absurd, y.worst,
                        y.missed, y.loss / y.asked, y.takes, y.wrongTakes, y.takeLoss / std::max(1, y.takes));
        }
        std::fflush(stdout);
    }
    std::printf("\nbest divisor for the built-in win estimate: %.1f\n", sxx / sxy);
}
