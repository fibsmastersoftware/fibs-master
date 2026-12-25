#pragma once
#include <vector>

enum class Sound { Dice, Checker, Turn, Invitation, Win, Loss, Sample };  // Sample: a taste of the set, for Options
constexpr int kSoundRate = 22050;
// set: 0 wood, 1 classy, 2 corny. count and gap: the checkers of a move, and the seconds between them. -1..1
std::vector<float> soundWave(Sound s, int set, int count = 1, float gap = 0.2f);
