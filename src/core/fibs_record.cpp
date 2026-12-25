#include "core/fibs_record.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <cstdio>
#include <sstream>

namespace bg {

ResultCount& ResultCount::operator+=(const ResultCount& o) {
    matchesWon += o.matchesWon;
    matchesLost += o.matchesLost;
    gamesWon += o.gamesWon;
    gamesLost += o.gamesLost;
    pointsWon += o.pointsWon;
    pointsLost += o.pointsLost;
    gammonsWon += o.gammonsWon;
    gammonsLost += o.gammonsLost;
    backgammonsWon += o.backgammonsWon;
    backgammonsLost += o.backgammonsLost;
    gammonGames += o.gammonGames;
    ratingPoints += o.ratingPoints;
    ratedMatches += o.ratedMatches;
    return *this;
}

std::wstring winRateText(int won, int lost) {
    int n = won + lost;
    if (n < 5) return L"-";
    double p = double(won) / n;
    double margin = 1.96 * std::sqrt(p * (1 - p) / n);
    if (margin < 0.01) margin = 0.01;
    wchar_t buf[40];
    swprintf(buf, 40, L"%d%% +/- %d", int(p * 100 + 0.5), int(margin * 100 + 0.5));
    return buf;
}

static std::string lower(const std::string& s) {
    std::string n = s;
    for (char& c : n) c = char(std::tolower((unsigned char)c));
    return n;
}

bool saysBot(const std::string& s) {
    static const char* const kNotBots[] = {"abbot", "talbot", "cabot", "turbot"};
    auto isBot = [&](const std::string& word) {
        const std::string w = lower(word);
        if (w == "bots") return true;
        if (!w.ends_with("bot")) return false;
        for (const char* n : kNotBots)
            if (w == n) return false;
        return true;
    };
    std::string word;  // letters, split where a capital follows a small letter (GammonBot)
    for (size_t i = 0; i <= s.size(); ++i) {
        const unsigned char c = i < s.size() ? (unsigned char)s[i] : ' ';
        const bool starts = std::isupper(c) && !word.empty() && std::islower((unsigned char)word.back());
        if (!std::isalpha(c) || starts) {
            if (isBot(word)) return true;
            word.clear();
        }
        if (std::isalpha(c)) word += char(c);
    }
    return false;
}

bool botName(const std::string& name) {
    if (saysBot(name)) return true;
    // known bots whose names don't say so, alone or numbered: PureTDiii, montecarlo2
    static const char* const kKnown[] = {"puretd", "montecarlo", "bonehead", "ziggy", "pubeval"};
    const std::string n = lower(name);
    for (const char* k : kKnown)
        if (n.rfind(k, 0) == 0 && n.find_first_not_of("0123456789ivx_-", std::strlen(k)) == std::string::npos) return true;
    return false;
}

static bool engineName(const std::string& client) {  // GNU_2PLY_BOT
    return client.size() == 12 && client.rfind("GNU_", 0) == 0 && client.compare(5, 7, "PLY_BOT") == 0;
}

PlayerKind clientKind(const std::string& client) {
    if (engineName(client)) return PlayerKind::Computer;  // ours: a bot, or a person who sees suggestions
    if (saysBot(client)) return PlayerKind::Bot;
    // "computer_player", "Computer_player", "ComputerPlayer", "computer player"; "computer_assisted"
    std::string k;
    for (char ch : lower(client))
        if (ch != '_' && ch != ' ' && ch != '-') k += ch;
    return k.rfind("computerplayer", 0) == 0 || k.rfind("computerassisted", 0) == 0 ? PlayerKind::Computer : PlayerKind::Person;
}

void FibsRecord::noteClient(const std::string& name, const std::string& client) {
    if (client.empty() || client == "-") return;
    computers.erase(name);
    bots.erase(name);
    const PlayerKind k = clientKind(client);
    if (k != PlayerKind::Person) (k == PlayerKind::Bot ? bots : computers).insert(name);
}

PlayerKind FibsRecord::kindOf(const std::string& name) const {
    if (botName(name) || bots.count(name)) return PlayerKind::Bot;
    return computers.count(name) ? PlayerKind::Computer : PlayerKind::Person;
}

std::vector<double> ratingPerHour(const std::vector<TimedMatch>& matches, int windowSeconds) {
    std::vector<double> out;
    out.reserve(matches.size());
    double value = std::numeric_limits<double>::quiet_NaN(), change = 0;
    long long secs = 0;
    size_t oldest = 0;
    auto time = [&](size_t i) { return matches[i].counted ? std::max(0, matches[i].seconds) : 0; };
    for (size_t i = 0; i < matches.size(); ++i) {
        if (matches[i].counted) {
            secs += time(i);
            change += matches[i].change;
            // drop the oldest matches the window doesn't need
            while (oldest < i && secs - time(oldest) >= windowSeconds) {
                secs -= time(oldest);
                if (matches[oldest].counted) change -= matches[oldest].change;
                ++oldest;
            }
            if (secs > 0 && secs >= windowSeconds) value = change * 3600.0 / double(secs);
        }
        out.push_back(value);
    }
    return out;
}

void FibsRecord::addGame(const std::string& opp, bool assisted, bool won, int points, int kind) {
    ResultCount& r = byName[opp][assisted ? 1 : 0];
    (won ? r.gamesWon : r.gamesLost) += 1;
    (won ? r.pointsWon : r.pointsLost) += points;
    if (kind >= 1 && kind <= 3) {
        r.gammonGames += 1;
        if (kind == 2) (won ? r.gammonsWon : r.gammonsLost) += 1;
        if (kind == 3) (won ? r.backgammonsWon : r.backgammonsLost) += 1;
    }
}

void FibsRecord::addRating(const std::string& opp, bool assisted, double change) {
    ResultCount& r = byName[opp][assisted ? 1 : 0];
    r.ratingPoints += change;
    r.ratedMatches += 1;
}

void FibsRecord::addMatch(const std::string& opp, bool assisted, bool won) {
    ResultCount& r = byName[opp][assisted ? 1 : 0];
    (won ? r.matchesWon : r.matchesLost) += 1;
}

// "fibsrecord1" then one line per opponent and mode:
// name mode matchesWon matchesLost gamesWon gamesLost pointsWon pointsLost
std::string FibsRecord::serialize() const {
    std::ostringstream o;
    o << "fibsrecord1\n";
    for (const auto& [name, both] : byName)
        for (int a = 0; a < 2; ++a) {
            const ResultCount& r = both[a];
            if (!r.matches() && !r.games()) continue;
            o << name << ' ' << a << ' ' << r.matchesWon << ' ' << r.matchesLost << ' ' << r.gamesWon << ' '
              << r.gamesLost << ' ' << r.pointsWon << ' ' << r.pointsLost << '\n';
        }
    for (const auto* set : {&bots, &computers}) {
        if (set->empty()) continue;
        o << (set == &bots ? "bots" : "computers");
        for (const auto& n : *set) o << ' ' << n;
        o << '\n';
    }
    // rating: "rating name mode matches points"
    for (const auto& [name, both] : byName)
        for (int a = 0; a < 2; ++a)
            if (both[a].ratedMatches) {
                char b[64];
                snprintf(b, sizeof b, "%.3f", both[a].ratingPoints);
                o << "rating " << name << ' ' << a << ' ' << both[a].ratedMatches << ' ' << b << '\n';
            }
    // gammons: "gammons name mode counted gammonsWon gammonsLost backgammonsWon backgammonsLost"
    for (const auto& [name, both] : byName)
        for (int a = 0; a < 2; ++a) {
            const ResultCount& r = both[a];
            if (!r.gammonGames) continue;
            o << "gammons " << name << ' ' << a << ' ' << r.gammonGames << ' ' << r.gammonsWon << ' ' << r.gammonsLost
              << ' ' << r.backgammonsWon << ' ' << r.backgammonsLost << '\n';
        }
    return o.str();
}

bool FibsRecord::deserialize(const std::string& s) {
    std::istringstream in(s);
    std::string head;
    if (!(in >> head) || head != "fibsrecord1") return false;
    std::map<std::string, std::array<ResultCount, 2>> m;
    std::string name;
    int a;
    ResultCount r;
    std::set<std::string> comp, bot;
    std::string line;
    std::getline(in, line);  // rest of the header line
    while (std::getline(in, line)) {
        std::istringstream l(line);
        if (!(l >> name)) continue;
        // (a player may be called "bots": their line has numbers)
        if (std::string n; name == "computers" || (name == "bots" && l >> n && n != "0" && n != "1")) {
            std::set<std::string>& to = name == "bots" ? bot : comp;
            if (!n.empty()) to.insert(n);
            while (l >> n) to.insert(n);
            continue;
        }
        if (name == "bots") {
            l.clear();
            l.str(line);
            l >> name;
        }
        if (name == "rating") {
            std::string n;
            int md, k;
            double pts;
            if (l >> n >> md >> k >> pts && (md == 0 || md == 1)) {
                m[n][md].ratedMatches = k;
                m[n][md].ratingPoints = pts;
            }
            continue;
        }
        if (name == "gammons") {
            std::string n;
            int md, g, gw, gl, bw, bl;
            if (l >> n >> md >> g >> gw >> gl >> bw >> bl && (md == 0 || md == 1)) {
                ResultCount& c = m[n][md];
                c.gammonGames = g;
                c.gammonsWon = gw;
                c.gammonsLost = gl;
                c.backgammonsWon = bw;
                c.backgammonsLost = bl;
            }
            continue;
        }
        if (l >> a >> r.matchesWon >> r.matchesLost >> r.gamesWon >> r.gamesLost >> r.pointsWon >> r.pointsLost &&
            (a == 0 || a == 1))
            m[name][a] = r;
    }
    byName = std::move(m);
    computers = std::move(comp);
    bots = std::move(bot);
    return true;
}

FibsRatingChange fibsRatingChange(double you, double him, int yourExperience, int matchLength) {
    FibsRatingChange c;
    if (matchLength <= 0) return c;  // unlimited matches are not rated
    double sq = std::sqrt(double(matchLength));
    double p = 1.0 - 1.0 / (std::pow(10.0, (you - him) * sq / 2000.0) + 1.0);
    double value = 4.0 * sq;
    double k = 1.0;
    // New players' changes are boosted: x2 at experience 0, falling evenly to x1 at 400
    // (within about 2% of what FIBS gives).
    if (yourExperience < 400) k = 2.0 - yourExperience / 400.0;
    c.win = value * (1.0 - p) * k;
    c.lose = value * p * k;
    return c;
}

}  // namespace bg
