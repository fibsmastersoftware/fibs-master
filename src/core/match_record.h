#pragma once
// A played match, step by step: for the review, the replay and the .mat export.
//
// It is kept as text, in the same words as Match::log ("White 6-4: 24/18 13/9"), so a local match is
// saved from its own log and a FIBS match by net/fibs_recorder. White is always the player.
#include <string>
#include <vector>

#include "core/match.h"

namespace bg {

struct RecStep {
    enum Kind { Play, Double, Take, Drop, Resign } kind = Play;
    int side = 0;             // who did it
    Roll roll{};              // Play
    std::vector<Move> moves;  // Play, in the player's own numbering
    Board before, after;
    int cube = 1, owner = -1;  // before the step
    bool opening = false;      // the first play of a game: no choice to double, both dice from the opening roll
};

struct RecGame {
    int score[2] = {0, 0};  // at the start
    bool crawford = false;
    bool fromStart = true;  // false: a resumed match, or a gap in what FIBS sent
    std::vector<RecStep> steps;
    int winner = -1, points = 0;
};

struct MatchRecord {
    long long time = 0;  // when it started
    int length = 0;      // 0 = unlimited
    std::string names[2];
    bool fibs = false, assisted = false;
    std::vector<RecGame> games;

    int score(int side) const;  // at the end
    bool finished() const;      // somebody has won the match
};

std::string recordHeader(const MatchRecord& m);  // the lines before the log
bool parseRecord(const std::string& text, MatchRecord& out);
std::string movesText(const std::vector<Move>& moves);  // "8/5 6/5*", "" if none

// The usual exchange format (.mat, as GNU Backgammon and eXtreme Gammon read it). It has no way to start in the
// middle of a game, so such games are left out; `left` counts them.
std::string toMat(const MatchRecord& m, int* left = nullptr);

}  // namespace bg
