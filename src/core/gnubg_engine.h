#pragma once
// GNU Backgammon's neural-net evaluator (gnubg-nn, GPL v3, third_party/gnubg-nn) with the
// GNU Backgammon 1.01 networks (nngnubg.weights, kept next to the exe).
//
// Fairness: like the built-in engine, this only judges positions after the dice are
// rolled by our own Dice code; it never rolls or sees future dice.
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

#include "core/board.h"
#include "core/rules.h"

namespace bg::gnubg {

// Loads the networks; false if the file is missing or unreadable (the built-in engine is used then).
bool init(const std::string& weightsPath);
bool ready();

// Win / gammon / backgammon probabilities and cubeless money equity for `side`,
// in position `b` with `sideOnRoll` about to roll. plies 0 = network only, 1 = look one roll ahead, ...
struct Eval {
    float win = 0, winGammon = 0, winBackgammon = 0, loseGammon = 0, loseBackgammon = 0;
    double equity = 0;
};
Eval evaluate(const Board& b, int sideOnRoll, int plies);

// Best play for `side` with roll `r`: every play is judged by the network, then the best
// candidates are looked at `plies` deep (GNU Backgammon's "World class" corresponds to plies = 2).
// 3 looks at 2 first, then at the closest four once more: some ten times slower. (eXtreme Gammon counts one more: its
// 3-ply is GNU's 2-ply.)
// After setMatch() the plays are judged by match winning chances for that score.
Play bestPlay(const Board& b, int side, Roll r, int plies);

// Value of the position right after `mover` has moved to `after`: match winning chances
// (0..1) for the mover after setMatch(), cubeless money equity after setMoney(). For reviews.
double valueAfterMove(const Board& after, int mover, int plies);

// What one point times the cube is worth now: half the gap between winning and losing them (1 after setMoney()).
double pointValue();

// Match score for the decisions below (GNU's match equity table: mec26 / Snowie).
struct MatchContext {
    int length = 0;          // 0 = money / unlimited
    int away[2] = {0, 0};    // points each side still needs
    int cube = 1;
    int owner = -1;          // -1 centred, else the side that owns the cube
    bool crawford = false;   // this game is the Crawford game
};
void setMatch(const MatchContext& m);
void setMoney();
// Unlimited play, for cube decisions: the cube analysis needs a match, so it gets one so long (25 points
// away each) that the score hardly matters. Gammons and who owns the cube count. owner as in MatchContext.
void setLongMatch(int owner);

// The score set last, as words for another process (engine_task), and back.
std::string scoreText();
bool setScore(std::istream& in);

struct CubeAdvice {
    bool shouldDouble = false;
    bool tooGood = false;    // better to play on for a gammon than double
    bool opponentShouldTake = true;
    double mwcNoDouble = 0, mwcDoubleTake = 0, mwcDoublePass = 0;  // for the side on roll
};
// Before rolling: should `side` double? (match play; uses GNU's cubeful analysis)
CubeAdvice cubeAdvice(const Board& b, int side, int plies);
// `doubler` has doubled `taker`: should the taker take? (cube still at its old value in setMatch)
bool shouldTake(const Board& b, int doubler, int plies);

// The opponent offers to resign, giving `side` `points` (cube included). In a match: accept when
// the match winning chances after the points are at least those of playing on, counting the cube
// (the side on roll may double; ownership and Crawford respected). Also returns both values.
// Play-out of the position after `mover`'s play (the other side rolls next): `trials` games of
// `horizon` half-moves at 0-ply, then the network's verdict; the first roll stratified over all
// 36, later dice from `seed` (the same seed gives the same dice: compare two plays fairly).
// One match winning chance for `mover` per trial, under the current match context.
std::vector<double> playoutAfterMove(const Board& after, int mover, int trials, int horizon, uint64_t seed);

// Match equity table: 0 = GNU's built-in (mec26, Snowie up to 15), 1 = Kazaross XG2.
// Takes effect at the next setMatch.
void useMet(int which);
int currentMet();
// Chance for the side `away` points away to win against `oppAway` (pre-Crawford), from the table in use.
double metProb(int away, int oppAway);

// What the last bestPlay saw (for the logs): distinct plays, the chosen play's value and the
// next best (match winning chances in a match, else equity), at `plies`; `seq` counts calls.
struct PlayInfo {
    unsigned long long seq = 0;
    int plays = 0, plies = 0;
    double best = 0, second = 0;
    double gain = 0;  // 3-ply: points its choice is worth over 2-ply's, as 3-ply sees them
};
const PlayInfo& lastPlayInfo();

struct ResignAdvice {
    bool accept = true;
    double mwcAccept = 0, mwcPlayOn = 0;
};
ResignAdvice resignationAdvice(const Board& b, int side, int sideOnRoll, int points, int plies);

// Our own resignation (match play): `side` is on roll and nearly lost. The smallest kind worth
// offering - 1 single, 2 gammon, 3 backgammon (times the cube) - when giving the opponent that
// many points costs `side` at most `tolerance` match winning chances against playing on; 0 when
// playing on is better (a live game, or a score where every point still matters).
struct ResignOffer {
    int kind = 0;
    double mwcResign = 0, mwcPlayOn = 0;  // for `side`
};
ResignOffer resignOffer(const Board& b, int side, int plies, double tolerance = 0.001);

// Plays the position out `trials` times (a multiple of 36; the first roll takes each of the
// 36 values equally often) for `horizon` half-moves with GNU 0-ply play, with the cube
// left as it is (no double) and turned to the taker (double, take); both branches get the
// same dice. Positions still in play at the horizon are valued by GNU 0-ply for the score
// and cube. Uses the last setMatch(). All values are the doubler's match winning chances.
// The dice here are an analysis stream, never the game's dice.
struct CubeRollout {
    int trials = 0;
    double nd = 0, dt = 0, dp = 0;  // no double, double/take, double/pass
    double seDiff = 0;              // standard error of dt - nd
};
CubeRollout cubeRollout(const Board& b, int doubler, int trials, int horizon);

// Cube decision for `doubler` at the last setMatch(): GNU 2-ply, and when that is close
// (within `margin` MWC) the play-out above settles it. trials = 0: GNU 2-ply only.
struct CubeDecision {
    bool doubleIt = false;  // the doubler should double
    bool take = true;       // the other side should take
    bool rolledOut = false;
};
CubeDecision cubeDecision(const Board& b, int doubler, int trials = 0, int horizon = 10, double margin = 0.03);

}  // namespace bg::gnubg
