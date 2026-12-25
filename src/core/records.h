#pragma once
// Local results against the computer, kept per strength level, plus a FIBS-style
// local rating. Pure data + formulas (no files, no UI) so it is unit-tested.
#include <string>

#include "core/ai.h"
#include "core/match.h"

namespace bg {

struct LevelRecord {
    int matchesWon = 0, matchesLost = 0;
    int gamesWon = 0, gamesLost = 0;
    int gammonsWon = 0, gammonsLost = 0;        // gammons, not counting backgammons
    int backgammonsWon = 0, backgammonsLost = 0;
    int pointsWon = 0, pointsLost = 0;
};

// Fixed rating for each computer level on the FIBS scale. Derived from the measured
// single-game win rates against Expert (tools/ai_levels_results.txt) with the FIBS
// formula for a 1-point match, anchored at Expert = 1800. Approximate: local ratings
// are not comparable to real FIBS ratings.
double levelRating(AiLevel l);

// FIBS rating formula: probability that the lower-rated side wins an n-point match.
double fibsUpsetProbability(double ratingDiff, int matchLength);

struct Records {
    LevelRecord level[kAiLevels + 1];  // indexed by AiLevel (1..6); [0] unused
    double rating = 1500.0;            // local rating, FIBS-style
    int experience = 0;                // sum of match lengths, as on FIBS

    // A game against the computer finished. `humanSide` is the human's side (0).
    void recordGame(AiLevel l, const GameResult& r, int humanSide = 0);
    // A match finished. Updates the local rating. Unlimited sessions: call for each game
    // with length 1.
    void recordMatch(AiLevel l, int length, bool humanWon, bool countMatch = true);

    LevelRecord total() const;
    std::string serialize() const;
    bool deserialize(const std::string& s);
};

}  // namespace bg
