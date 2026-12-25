#pragma once
// Automatic bear-off. Used only when the side has every checker home and the
// game has no contact (a pure race), so the choice can't matter for hitting.
// See tools/bearoff_study.cpp for the exact comparison of the three methods.
#include "core/rules.h"

namespace bg {

enum class BearoffMode {
    Off = 0,
    Usual = 1,  // per die: bear off if allowed, else move the highest checker
    Gaps = 2,   // per die: bear off if allowed, else fill empty points / keep points covered
    Best = 3,   // the play with the fewest expected rolls to finish (exact table)
};
const wchar_t* bearoffModeName(BearoffMode m);

// All of side's checkers are home and no opposing checker is still behind them.
bool isPureBearoff(const Board& b, int side);
// The same without the home part: the two sides have passed each other and nobody is on the bar.
bool isRace(const Board& b, int side);
// In a race: side might still lose a gammon, judged by pips alone (no engine). Checked on 1,367 races from FIBS: where
// this says no, the simple methods lost 0.03 gammons per 100 games more than GNU at most.
bool gammonRisk(const Board& b, int side);

// A legal play for the roll, chosen by the method. In a race with checkers still outside, Usual brings them in with the
// least waste and Gaps onto empty points; Best is for a home board only (GNU plays the way there). Higher die is played first by the
// simple methods (measured to be better than lower-first for both).
Play chooseBearoff(const Board& b, int side, Roll r, BearoffMode m);

// Expected rolls to bear off everything with best play (side's home board only).
double bearoffExpectedRolls(const Board& b, int side);

// Builds the best-play table (about a second). Called on demand; safe to call early
// from a background thread to have it ready.
void prepareBearoffTable();

}  // namespace bg
