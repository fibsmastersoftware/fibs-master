#include "core/records.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace bg {

double levelRating(AiLevel l) {
    // Single-game win rate vs Expert (1,000 cubeless games each): Beginner 16.7%,
    // Casual 32.0%, Intermediate 39.4%, Advanced 44.7%, World class 57.7%.
    // Difference = 2000 * log10(p / (1 - p)).
    switch (l) {
        case AiLevel::Beginner: return 404;
        case AiLevel::Casual: return 1145;
        case AiLevel::Intermediate: return 1426;
        case AiLevel::Advanced: return 1615;
        case AiLevel::Expert: return 1800;
        case AiLevel::WorldClass: return 2070;
        case AiLevel::Grandmaster: return 2090;  // not measured (too slow for 1,000 games): a little above World class
    }
    return 1800;
}

double fibsUpsetProbability(double ratingDiff, int n) {
    double d = std::fabs(ratingDiff);
    return 1.0 / (std::pow(10.0, d * std::sqrt(double(std::max(1, n))) / 2000.0) + 1.0);
}

void Records::recordGame(AiLevel l, const GameResult& r, int humanSide) {
    if (r.winner < 0) return;
    LevelRecord& lr = level[std::clamp(int(l), 1, kAiLevels)];
    bool won = r.winner == humanSide;
    (won ? lr.gamesWon : lr.gamesLost)++;
    (won ? lr.pointsWon : lr.pointsLost) += r.points;
    if (!r.dropped) {
        if (r.kind == WinKind::Gammon) (won ? lr.gammonsWon : lr.gammonsLost)++;
        if (r.kind == WinKind::Backgammon) (won ? lr.backgammonsWon : lr.backgammonsLost)++;
    }
}

void Records::recordMatch(AiLevel l, int length, bool humanWon, bool countMatch) {
    LevelRecord& lr = level[std::clamp(int(l), 1, kAiLevels)];
    if (countMatch) (humanWon ? lr.matchesWon : lr.matchesLost)++;
    int n = std::max(1, length);
    // FIBS: the winner gains 4*sqrt(n)*P(upset) (the loser loses it), where P(upset)
    // is the chance the actual winner had if it was the underdog. New players' ratings
    // move faster: factor max(1, 5 - experience/100) while experience < 400.
    double opp = levelRating(l);
    double d = humanWon ? rating - opp : opp - rating;  // winner minus loser
    double p = 1.0 / (std::pow(10.0, d * std::sqrt(double(n)) / 2000.0) + 1.0);
    double k = std::max(1.0, 5.0 - experience / 100.0);
    double change = 4.0 * std::sqrt(double(n)) * p * k;
    rating += humanWon ? change : -change;
    experience += n;
}

LevelRecord Records::total() const {
    LevelRecord t;
    for (int i = 1; i <= kAiLevels; ++i) {
        const LevelRecord& r = level[i];
        t.matchesWon += r.matchesWon; t.matchesLost += r.matchesLost;
        t.gamesWon += r.gamesWon; t.gamesLost += r.gamesLost;
        t.gammonsWon += r.gammonsWon; t.gammonsLost += r.gammonsLost;
        t.backgammonsWon += r.backgammonsWon; t.backgammonsLost += r.backgammonsLost;
        t.pointsWon += r.pointsWon; t.pointsLost += r.pointsLost;
    }
    return t;
}

std::string Records::serialize() const {
    std::ostringstream o;
    o.precision(10);
    o << "records1 " << rating << ' ' << experience << '\n';
    for (int i = 1; i <= kAiLevels; ++i) {
        const LevelRecord& r = level[i];
        o << i << ' ' << r.matchesWon << ' ' << r.matchesLost << ' ' << r.gamesWon << ' ' << r.gamesLost << ' '
          << r.gammonsWon << ' ' << r.gammonsLost << ' ' << r.backgammonsWon << ' ' << r.backgammonsLost << ' '
          << r.pointsWon << ' ' << r.pointsLost << '\n';
    }
    return o.str();
}

bool Records::deserialize(const std::string& s) {
    std::istringstream in(s);
    std::string tag;
    Records r;
    if (!(in >> tag >> r.rating >> r.experience) || tag != "records1") return false;
    int i;
    while (in >> i) {
        if (i < 1 || i > kAiLevels) return false;
        LevelRecord& x = r.level[i];
        if (!(in >> x.matchesWon >> x.matchesLost >> x.gamesWon >> x.gamesLost >> x.gammonsWon >> x.gammonsLost >>
              x.backgammonsWon >> x.backgammonsLost >> x.pointsWon >> x.pointsLost))
            return false;
    }
    *this = r;
    return true;
}

}  // namespace bg
