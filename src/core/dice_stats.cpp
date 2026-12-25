#include "core/dice_stats.h"

#include <cmath>
#include <cstdio>
#include <fstream>

namespace bg {

// ---- chi-square upper tail via the regularized incomplete gamma function ----
static double gammaPSeries(double a, double x) {
    double ap = a, sum = 1.0 / a, del = sum;
    for (int n = 0; n < 10000; ++n) {
        ap += 1.0;
        del *= x / ap;
        sum += del;
        if (std::fabs(del) < std::fabs(sum) * 1e-15) break;
    }
    return sum * std::exp(-x + a * std::log(x) - std::lgamma(a));
}

static double gammaQContinuedFraction(double a, double x) {
    const double tiny = 1e-300;
    double b = x + 1.0 - a, c = 1.0 / tiny, d = 1.0 / b, h = d;
    for (int i = 1; i < 10000; ++i) {
        double an = -i * (i - a);
        b += 2.0;
        d = an * d + b;
        if (std::fabs(d) < tiny) d = tiny;
        c = b + an / c;
        if (std::fabs(c) < tiny) c = tiny;
        d = 1.0 / d;
        double del = d * c;
        h *= del;
        if (std::fabs(del - 1.0) < 1e-15) break;
    }
    return std::exp(-x + a * std::log(x) - std::lgamma(a)) * h;
}

double chiSquareUpperTail(double x, int df) {
    if (x <= 0 || df <= 0) return 1.0;
    double a = df / 2.0, xx = x / 2.0;
    if (xx < a + 1.0) return 1.0 - gammaPSeries(a, xx);
    return gammaQContinuedFraction(a, xx);
}

ChiSquare chiSquareUniform(const uint64_t* counts, int k) {
    ChiSquare r;
    uint64_t n = 0;
    for (int i = 0; i < k; ++i) n += counts[i];
    r.df = k - 1;
    if (n == 0) return r;
    double e = double(n) / k;
    for (int i = 0; i < k; ++i) {
        double d = double(counts[i]) - e;
        r.stat += d * d / e;
    }
    r.p = chiSquareUpperTail(r.stat, r.df);
    r.enoughData = e >= 5.0;
    return r;
}

ChiSquare chiSquareHomogeneity(const uint64_t a[6], const uint64_t b[6]) {
    ChiSquare r;
    r.df = 5;
    double na = 0, nb = 0;
    for (int i = 0; i < 6; ++i) { na += double(a[i]); nb += double(b[i]); }
    double n = na + nb;
    if (na == 0 || nb == 0) return r;
    double minExp = 1e300;
    for (int i = 0; i < 6; ++i) {
        double col = double(a[i]) + double(b[i]);
        double ea = na * col / n, eb = nb * col / n;
        minExp = std::fmin(minExp, std::fmin(ea, eb));
        if (ea > 0) r.stat += (a[i] - ea) * (a[i] - ea) / ea;
        if (eb > 0) r.stat += (b[i] - eb) * (b[i] - eb) / eb;
    }
    r.p = chiSquareUpperTail(r.stat, r.df);
    r.enoughData = minExp >= 5.0;
    return r;
}

// ---- recording ----
void DiceStats::recordRoll(int side, Roll r) {
    face[side][r.d1 - 1]++;
    face[side][r.d2 - 1]++;
    pair[r.d1 - 1][r.d2 - 1]++;
    rolls[side]++;
    if (r.isDouble()) doubles[side]++;
}

void DiceStats::recordOpeningDie(int side, int f) { face[side][f - 1]++; }

void DiceStats::reset() { *this = DiceStats{}; }

uint64_t DiceStats::totalDice() const {
    uint64_t n = 0;
    for (auto& s : face) for (auto c : s) n += c;
    return n;
}

static std::string fmtTest(const ChiSquare& c) {
    char buf[96];
    if (!c.enoughData)
        std::snprintf(buf, sizeof buf, "chi2=%7.2f df=%2d  (too few)", c.stat, c.df);
    else
        std::snprintf(buf, sizeof buf, "chi2=%7.2f df=%2d  p=%.4f", c.stat, c.df, c.p);
    return buf;
}

std::string DiceStats::report(bool fibs) const {
    std::string out;
    char line[256];
    auto add = [&](const char* s) { out += s; out += '\n'; };

    if (fibs) {
        add("FIBS DICE STATISTICS  (source: the FIBS server, every roll in your FIBS matches)");
        add("You = your rolls, Opp. = your opponents' rolls. This program only records them.");
    } else {
        add("SOFTWARE DICE STATISTICS  (source: Windows system RNG, BCryptGenRandom)");
        add("Physical dice entered by hand are not included.");
    }
    add("");
    uint64_t both[6];
    for (int i = 0; i < 6; ++i) both[i] = face[0][i] + face[1][i];
    add("Faces        1       2       3       4       5       6   test");
    const char* names[3] = {"White", "Black", "Both "};
    if (fibs) names[0] = "You  ", names[1] = "Opp. ";
    const uint64_t* rows[3] = {face[0], face[1], both};
    ChiSquare tests[3];
    for (int r = 0; r < 3; ++r) {
        tests[r] = chiSquareUniform(rows[r], 6);
        std::snprintf(line, sizeof line, "%s %7llu %7llu %7llu %7llu %7llu %7llu   %s", names[r],
                      (unsigned long long)rows[r][0], (unsigned long long)rows[r][1],
                      (unsigned long long)rows[r][2], (unsigned long long)rows[r][3],
                      (unsigned long long)rows[r][4], (unsigned long long)rows[r][5],
                      fmtTest(tests[r]).c_str());
        add(line);
    }
    add("");
    ChiSquare same = chiSquareHomogeneity(face[0], face[1]);
    std::snprintf(line, sizeof line, fibs ? "You vs opponents, same distribution? %s" : "White vs Black, same distribution?   %s",
                  fmtTest(same).c_str());
    add(line);
    ChiSquare pairs = chiSquareUniform(&pair[0][0], 36);
    std::snprintf(line, sizeof line, "All 36 ordered roll pairs uniform?   %s", fmtTest(pairs).c_str());
    add(line);
    add("");
    for (int s = 0; s < 2; ++s) {
        double pct = rolls[s] ? 100.0 * double(doubles[s]) / double(rolls[s]) : 0.0;
        std::snprintf(line, sizeof line, "%s: %llu rolls, %llu doubles (%.2f%%, expected 16.67%%)",
                      names[s], (unsigned long long)rolls[s], (unsigned long long)doubles[s], pct);
        add(line);
    }
    add("");
    const ChiSquare* all[] = {&tests[0], &tests[1], &tests[2], &same, &pairs};
    bool enough = true, unusual = false;
    for (auto* t : all) {
        if (!t->enoughData) enough = false;
        else if (t->p < 0.001) unusual = true;
    }
    if (unusual)
        add("Verdict: a test shows p < 0.001. Several tests are run, so an occasional low p\n"
            "can happen by chance; it should not persist as more rolls accumulate.");
    else if (!enough)
        add("Verdict: not enough rolls yet for every test (about 200 rolls needed).\n"
            "Tests with enough data so far are consistent with fair dice.");
    else
        add("Verdict: all tests are consistent with fair dice.");
    return out;
}

bool DiceStats::save(const std::filesystem::path& p) const {
    std::ofstream f(p, std::ios::trunc);
    if (!f) return false;
    f << "FIBSMASTER-DICESTATS 1\n";
    for (auto& s : face) { for (auto c : s) f << c << ' '; f << '\n'; }
    for (auto& r : pair) { for (auto c : r) f << c << ' '; f << '\n'; }
    f << rolls[0] << ' ' << rolls[1] << ' ' << doubles[0] << ' ' << doubles[1] << '\n';
    return bool(f);
}

bool DiceStats::load(const std::filesystem::path& p) {
    std::ifstream f(p);
    if (!f) return false;
    std::string tag; int ver = 0;
    f >> tag >> ver;
    if (tag != "FIBSMASTER-DICESTATS" || ver != 1) return false;
    DiceStats t;
    for (auto& s : t.face) for (auto& c : s) f >> c;
    for (auto& r : t.pair) for (auto& c : r) f >> c;
    f >> t.rolls[0] >> t.rolls[1] >> t.doubles[0] >> t.doubles[1];
    if (!f) return false;
    *this = t;
    return true;
}

}  // namespace bg
