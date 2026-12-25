#pragma once
// Statistics over every software dice roll, so fairness can be checked, not just trusted.
#include <cstdint>
#include <filesystem>
#include <string>

#include "core/dice.h"

namespace bg {

struct ChiSquare {
    double stat = 0;
    int df = 0;
    double p = 1;              // upper-tail p-value
    bool enoughData = false;   // every expected cell count >= 5
};

// P(X >= x) for a chi-square distribution with df degrees of freedom.
double chiSquareUpperTail(double x, int df);
// Goodness of fit of k counts against a uniform distribution.
ChiSquare chiSquareUniform(const uint64_t* counts, int k);
// Do two sets of 6 face counts come from the same distribution? (2x6 table, df=5)
ChiSquare chiSquareHomogeneity(const uint64_t a[6], const uint64_t b[6]);

class DiceStats {
public:
    // side: 0 = White, 1 = Black (only used to compare the sides' dice)
    void recordRoll(int side, Roll r);
    void recordOpeningDie(int side, int face);
    void reset();

    uint64_t face[2][6]{};    // every die each side received, opening dice included
    uint64_t pair[6][6]{};    // ordered (first die, second die) of normal two-dice rolls
    uint64_t rolls[2]{};      // normal two-dice rolls per side
    uint64_t doubles[2]{};    // of which doubles

    uint64_t totalDice() const;
    // multi-line, monospace; the FIBS variant names the sides "You"/"Opp." and its source
    std::string report(bool fibs = false) const;
    bool save(const std::filesystem::path& p) const;
    bool load(const std::filesystem::path& p);
};

}  // namespace bg
