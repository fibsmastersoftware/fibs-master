#pragma once
// Judges the steps of a finished match with GNU Backgammon's evaluator (2-ply): what was given up, what was
// better, and how lucky each roll was. Values are match winning chances (0..1), in unlimited play points per game.
#include <array>
#include <string>

#include "core/match_record.h"

namespace bg {

struct StepReview {
    bool done = false;
    int plies = 2;           // how deep it looked
    bool decision = false;   // there was a choice (more than one play)
    double loss = 0;         // given up by the play, or by the double, take or drop
    std::vector<Move> best;  // the better play, when it was another one
    bool cubeDecision = false;
    double cubeLoss = 0;     // given up by not doubling before this roll
    double luck = 0;         // the roll against the average roll, for the one who rolled
    double unit = 1;         // what one point at this cube is worth: loss / unit compares across scores
    // how bad it was, on a scale that means the same at every score
    double error() const { return (loss > cubeLoss ? loss : cubeLoss) / unit; }
};

enum class Verdict { Fine, Doubtful, Mistake, Blunder };
Verdict verdict(double error);  // 0.04, 0.08 and 0.16 points: the usual limits
const wchar_t* verdictName(Verdict v);

// (a Play without a roll: only the cube, for somebody about to roll)
StepReview reviewStep(const MatchRecord& m, const RecGame& g, const RecStep& s, int plies = 2);

// One play in a game that is running (the tutor): what `after` gives up against the best play.
StepReview reviewPlay(const Board& before, int side, Roll r, const Board& after, int plies = 2);

struct SideReview {
    int decisions = 0, count[4] = {};  // by Verdict
    double lost = 0, error = 0;        // sums: winning chances, points
    double luck = 0;
    double cubeError = 0;              // the part of `error` that was about the cube
    int cubeDecisions = 0;
    // 500 times the points given up for each decision: 0 is perfect, lower is better. Meant like eXtreme Gammon's
    // PR, but GNU Backgammon judges here and what counts as a decision differs a little.
    double rating() const { return decisions ? 500 * error / decisions : 0; }
    void add(const RecStep& s, const StepReview& r);
    SideReview& operator+=(const SideReview& o);
};

// A review of a whole match: by game and step.
using MatchReview = std::vector<std::vector<StepReview>>;
std::array<SideReview, 2> sides(const MatchRecord& m, const MatchReview& r);
// Kept as text beside the match. Reading fails when it was made for another state of the match.
std::string reviewText(const MatchReview& r);
bool parseReview(const std::string& text, const MatchRecord& m, MatchReview& out);

// What the player got wrong at a step, as a question.
enum class Question { None, Play, DoubleOrRoll, TakeOrDrop };
Question questionAt(const RecStep& s, const StepReview& r);

// A position to look at: the best plays, or the cube when there is no roll. In winning chances of the match, or
// points in unlimited play.
struct Position {
    Board board;
    int side = 0;
    Roll roll{0, 0};
    int length = 0, score[2] = {0, 0}, cube = 1, owner = -1;
    bool crawford = false;
};
// Why it can't be looked at ("" if it can).
std::string positionProblem(const Position& p);
struct PositionAdvice {
    struct Candidate { std::vector<Move> moves; double value = 0; };
    std::vector<Candidate> plays;     // best first, five at most
    bool cube = false, mayDouble = false, shouldDouble = false, tooGood = false, take = true;
    double noDouble = 0, doubleTake = 0, doublePass = 0;
    double win = 0, gammon = 0, backgammon = 0, loseGammon = 0, loseBackgammon = 0;  // before the roll
};
PositionAdvice advise(const Position& p, int plies = 2);

}  // namespace bg
