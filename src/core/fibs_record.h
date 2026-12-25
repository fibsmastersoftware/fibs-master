#pragma once
// Results of FIBS matches by opponent, kept apart for games played by hand and
// games played with engine suggestions on.
#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace bg {

struct ResultCount {
    int matchesWon = 0, matchesLost = 0, gamesWon = 0, gamesLost = 0, pointsWon = 0, pointsLost = 0;
    // games ending in a gammon / backgammon (resigned ones included)
    int gammonsWon = 0, gammonsLost = 0, backgammonsWon = 0, backgammonsLost = 0;
    int gammonGames = 0;  // games recorded since gammons are counted (the base for gammon rates)
    // FIBS rating points gained (+) or lost (-) in rated matches
    double ratingPoints = 0;
    int ratedMatches = 0;
    int matches() const { return matchesWon + matchesLost; }
    int games() const { return gamesWon + gamesLost; }
    ResultCount& operator+=(const ResultCount& o);
};

// Win share with a 95% margin (normal approximation): "62% +/- 9" ; "-" below 5 results.
std::wstring winRateText(int won, int lost);

// Who sits at the other end. Computer: FIBS lists them as computer_player, computer_assisted or GNU_2PLY_BOT, which is a bot or a person
// playing with suggestions; nothing tells which.
enum class PlayerKind { Person, Computer, Bot };
// "bot" as a word of its own or at the end of one: GammonBot_II, bot_lupib_r, pybot. Not Abbott, Talbot.
bool saysBot(const std::string& s);
// A bot by its name: one that says so, or a known one (PureTDiii, MonteCarlo, ziggy, pubeval...).
bool botName(const std::string& name);
// By the client FIBS reports: Bot if it says so (ParlorBot, PureTD_Bot), Computer for computer_player, computer_assisted.
PlayerKind clientKind(const std::string& client);
// Rating points per hour of play after each match, over the latest matches that together took at least
// windowSeconds (waiting between matches doesn't count). NaN until that much has been played. A match
// that isn't counted repeats the value before it.
struct TimedMatch {
    bool counted = true;
    int seconds = 0;
    double change = 0;
};
std::vector<double> ratingPerHour(const std::vector<TimedMatch>& matches, int windowSeconds);

struct FibsRecord {
    // by opponent name; [0] = by hand, [1] = with suggestions
    std::map<std::string, std::array<ResultCount, 2>> byName;
    // opponents by the client they had the last time: it can change either way
    std::set<std::string> computers, bots;
    void noteClient(const std::string& name, const std::string& client);  // (no client reported: no change)
    PlayerKind kindOf(const std::string& name) const;

    // kind: 1 single, 2 gammon, 3 backgammon (0 = unknown, not counted for gammons)
    void addGame(const std::string& opp, bool assisted, bool won, int points, int kind = 0);
    void addMatch(const std::string& opp, bool assisted, bool won);
    void addRating(const std::string& opp, bool assisted, double change);

    std::string serialize() const;
    bool deserialize(const std::string& s);
};

// FIBS rating change for a rated match (www.fibs.com/ratings.html): winning chance
// 1 - 1/(10^((you-him)*sqrt(ML)/2000) + 1), match value 4*sqrt(ML); a win gains
// value*(1-chance), a loss costs value*chance. Below 400 experience both are multiplied by
// 5 - (experience after the match)/100.
struct FibsRatingChange {
    double win = 0, lose = 0;  // points gained if you win, lost if you lose (both >= 0)
};
FibsRatingChange fibsRatingChange(double you, double him, int yourExperience, int matchLength);

}  // namespace bg
