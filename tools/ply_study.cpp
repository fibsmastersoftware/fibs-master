// How long GNU 3-ply takes against 2-ply, and how often it decides differently.
// ply_study.exe nngnubg.weights [positions] [seed]   (positions from 0-ply games, a 7-point match)
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "core/ai.h"
#include "core/bearoff.h"
#include "core/gnubg_engine.h"

using namespace bg;

static double since(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}
static void show(const char* what, std::vector<double> v) {
    if (v.empty()) return;
    std::sort(v.begin(), v.end());
    double sum = 0;
    for (double x : v) sum += x;
    std::printf("%-22s mean %7.0f ms  median %7.0f  90%% %7.0f  worst %7.0f\n", what, sum / v.size(), v[v.size() / 2], v[v.size() * 9 / 10], v.back());
}

int main(int argc, char** argv) {
    if (argc < 2 || !gnubg::init(argv[1])) { std::puts("ply_study.exe nngnubg.weights [positions] [seed]"); return 1; }
    const int want = argc > 2 ? std::atoi(argv[2]) : 100;
    std::mt19937 rng(argc > 3 ? unsigned(std::atoi(argv[3])) : 1u);
    auto die = [&] { return int(rng() % 6) + 1; };
    gnubg::MatchContext c;
    c.length = c.away[0] = c.away[1] = 7;
    std::vector<double> play2, play3, cube2, cube3;
    int plays = 0, differ = 0, clear = 0, cubes = 0, cubeDiffer = 0, takeDiffer = 0;
    double gain = 0;
    while (plays < want) {
        Board b = Board::initial();
        int side = int(rng() % 2);
        for (int n = 0; n < 200 && plays < want; ++n) {
            Roll r{die(), die()};
            if (n == 0) while (r.d1 == r.d2) r = Roll{die(), die()};
            gnubg::setMatch(c);
            const bool look = rng() % 6 == 0 && !isPureBearoff(b, side);
            if (look && n > 0) {
                auto t = std::chrono::steady_clock::now();
                const auto a2 = gnubg::cubeAdvice(b, side, 2);
                cube2.push_back(since(t));
                t = std::chrono::steady_clock::now();
                const auto a3 = gnubg::cubeAdvice(b, side, 3);
                cube3.push_back(since(t));
                ++cubes;
                cubeDiffer += a2.shouldDouble != a3.shouldDouble;
                takeDiffer += a2.opponentShouldTake != a3.opponentShouldTake;
            }
            if (look && uniqueResults(b, side, r).size() > 1) {
                auto t = std::chrono::steady_clock::now();
                const Play p2 = gnubg::bestPlay(b, side, r, 2);
                play2.push_back(since(t));
                t = std::chrono::steady_clock::now();
                const Play p3 = gnubg::bestPlay(b, side, r, 3);
                play3.push_back(since(t));
                ++plays;
                if (!(p2.result == p3.result)) {
                    ++differ;
                    const double d = (gnubg::valueAfterMove(p3.result, side, 3) - gnubg::valueAfterMove(p2.result, side, 3)) / gnubg::pointValue();
                    gain += d;
                    clear += d >= 0.02;
                }
            }
            const Play p = gnubg::bestPlay(b, side, r, 0);
            if (!p.moves.empty()) b = p.result;
            if (b.off(side) == 15) break;
            side = 1 - side;
        }
    }
    show("play 2-ply", play2);
    show("play 3-ply", play3);
    show("cube 2-ply", cube2);
    show("cube 3-ply", cube3);
    std::printf("plays: %d, 3-ply chose another %d (%.1f%%), by 0.02 points or more %d, mean gain when different %.4f points\n", plays, differ, 100.0 * differ / plays, clear, differ ? gain / differ : 0);
    std::printf("cube: %d, double/no double differs %d, take/drop differs %d\n", cubes, cubeDiffer, takeDiffer);
}
