// Reviews matches in the console: review.exe weights file...   (match records, or FIBS session logs with --log NAME first)
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "core/gnubg_engine.h"
#include "core/review.h"
#include "net/fibs_recorder.h"

using namespace bg;

int main(int argc, char** argv) {
    if (argc < 3 || !gnubg::init(argv[1])) { std::puts("review.exe nngnubg.weights [--log NAME] file..."); return 1; }
    int i = 2;
    std::string me;
    if (std::string(argv[i]) == "--log" && i + 1 < argc) { me = argv[i + 1]; i += 2; }
    for (; i < argc; ++i) {
        std::ifstream f(argv[i], std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        const auto texts = me.empty() ? std::vector<std::string>{ss.str()} : fibs::recordsFromLog(ss.str(), me, 0);
        for (const std::string& t : texts) {
            MatchRecord m;
            if (!parseRecord(t, m)) { std::printf("%s: not a match record\n", argv[i]); continue; }
            std::printf("%s\n%s", t.c_str(), toMat(m).c_str());
            SideReview sum[2];
            const auto t0 = std::chrono::steady_clock::now();
            int steps = 0;
            for (const RecGame& g : m.games)
                for (const RecStep& s : g.steps) {
                    const StepReview r = reviewStep(m, g, s);
                    ++steps;
                    sum[s.side].luck += r.luck;
                    if (r.decision || s.kind != RecStep::Play) ++sum[s.side].decisions;
                    sum[s.side].error += (r.loss + r.cubeLoss) / r.unit;
                    if (verdict(r.error()) != Verdict::Fine)
                        std::printf("%s %d%d %-24s loss %.3f cube %.3f (%.3f)  better: %s\n", sideName(s.side), s.roll.d1, s.roll.d2, movesText(s.moves).c_str(),
                                    r.loss, r.cubeLoss, r.error(), movesText(r.best).c_str());
                }
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            for (int s = 0; s < 2; ++s)
                std::printf("%s: %d decisions, %.3f points lost, luck %+.3f\n", m.names[s].c_str(), sum[s].decisions, sum[s].error, sum[s].luck);
            std::printf("%d steps, %.0f ms each\n", steps, steps ? ms / steps : 0.0);
            // the second look the program takes with 3-ply on: only where 2-ply saw something lost
            const auto t1 = std::chrono::steady_clock::now();
            int looked = 0, cleared = 0;
            for (const RecGame& g : m.games)
                for (const RecStep& s : g.steps) {
                    const StepReview r = reviewStep(m, g, s);
                    if (r.loss + r.cubeLoss <= 0.0005) continue;
                    ++looked;
                    const StepReview d = reviewStep(m, g, s, 3);
                    cleared += verdict(r.error()) != verdict(d.error());
                }
            std::printf("3-ply: %d steps, %.0f s in all, %d judged differently\n\n", looked, std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count(), cleared);
        }
    }
}
