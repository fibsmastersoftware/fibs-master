#pragma once
// GNU 3-ply takes seconds, and the evaluator can only do one thing at a time. So the deep looks run in a second copy
// of this program that has no window (FIBSMaster.exe --engine): it reads a task a line and answers with a line.
// The window never waits, and a task nobody needs any more is ended with its process.
#include <string>

#include "core/review.h"

namespace bg::task {

// A play or a cube decision for the score set last in gnubg.
std::string play(const Board& b, int side, Roll r, int plies);
std::string cube(const Board& b, int side, int plies);     // side on roll: double?
std::string take(const Board& b, int doubler, int plies);
std::string step(const MatchRecord& m, const RecGame& g, const RecStep& s, int plies);
std::string position(const Position& p, int plies);

std::string run(const std::string& task);  // does it here and now; "error" if it makes no sense

// The answers. False: not such an answer.
bool readPlay(const std::string& answer, std::vector<Move>& moves, double* gain = nullptr);  // gain: points over what 2-ply had chosen
bool readCube(const std::string& answer, bool& shouldDouble, bool& tooGood);
bool readTake(const std::string& answer, bool& take);
bool readStep(const std::string& answer, StepReview& v);
bool readPosition(const std::string& answer, PositionAdvice& a);

}  // namespace bg::task
