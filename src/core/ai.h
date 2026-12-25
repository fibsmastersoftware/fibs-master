#pragma once
// Computer opponent.
//
// Fairness: the AI never touches the dice. It is asked to choose a play only after
// the roll has been made by the same Dice code the human uses, and it decides on
// doubling before the roll, so it cannot see or influence future dice. The AI
// itself is deterministic (no randomness at all, not even for its "noise").
#include <vector>

#include "core/match.h"
#include "core/rules.h"

namespace bg {

// Difficulty levels, modelled on GNU Backgammon's predefined settings: weaker levels
// add "noise" to the evaluation of each candidate play, stronger levels look further
// ahead. The noise is derived from a hash of the position (no random generator), so
// the computer stays deterministic and is completely separate from the dice.
// Noise amounts were calibrated with tools/ai_levels.cpp to give a steady ladder of
// measured error rates (see tools/ai_levels_results.txt).
enum class AiLevel { Beginner = 1, Casual = 2, Intermediate = 3, Advanced = 4, Expert = 5, WorldClass = 6, Grandmaster = 7 };  // (Grandmaster: GNU's own name for 3-ply)
constexpr int kAiLevels = 7;
const wchar_t* aiLevelName(AiLevel l);
const wchar_t* aiLevelDescription(AiLevel l);

struct AiSettings {
    int ply = 1;               // 1 = judge each play directly; 2 = also average the opponent's best replies
    double noise = 0;          // std. deviation of evaluation noise, in evaluation units (~pips)
    double cubeNoise = 0;      // std. deviation of noise on cube decisions (points at the cube's value)
    bool exactBearoff = false; // use the exact best-play table in a pure bear-off
    bool gnubg = false;        // use GNU Backgammon's neural net when it is loaded
    int gnuPlies = 2;          // ... this deep
};
AiSettings aiSettings(AiLevel l);

// Distinct resulting positions of all legal plays (fast; for search).
std::vector<Board> uniqueResults(const Board& b, int side, Roll r);

// Static evaluation of position `b` right after `side` has moved (opponent to roll).
// Higher is better for `side`; units are roughly "pips".
double evaluate(const Board& b, int side);

// Chooses the play for `side` with roll `r` from position `b`.
Play choosePlay(const Board& b, int side, Roll r, const AiSettings& s);
inline Play choosePlay(const Board& b, int side, Roll r, AiLevel level) { return choosePlay(b, side, r, aiSettings(level)); }
// The strongest analysis available, used for the suggestions: the exact table in a
// pure bear-off, otherwise GNU Backgammon's neural net at 2-ply (the built-in engine
// until the net has loaded or if nngnubg.weights is missing).
Play recommendPlay(const Board& b, int side, Roll r);
bool usingGnubg();
// Tells the GNU engine the score of a local match (moves and cube are judged for it).
void useMatchForEngine(const Match& m);
// ... for a cube decision (unlimited games are judged as a very long match)
void cubeContext(const Match& m);

// Can the two sides still hit or block each other?
bool hasContact(const Board& b);

// Estimated probability that `sideOnRoll` (about to roll) wins the game.
double winProbability(const Board& b, int sideOnRoll);

// World class match cube: 0 = GNU 2-ply; else close calls (within 0.03 match
// winning chances) are settled by a play-out of this many games (gnubg::cubeDecision).
void setCubePlayoutTrials(int trials);
int cubePlayoutTrials();
bool aiShouldDouble(const Match& m, AiLevel level);  // m.turn() is the AI, phase PreRoll
bool aiShouldTake(const Match& m, AiLevel level);    // m.turn() doubled the AI

}  // namespace bg
