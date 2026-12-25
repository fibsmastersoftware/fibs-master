#include "net/fibs_recorder.h"

#include <regex>
#include <sstream>

namespace bg::fibs {

static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
static bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }

void Recorder::start(long long time, const std::string& me, const std::string& opponent) {
    *this = Recorder{};
    active_ = true;
    head_.time = time;
    head_.fibs = true;
    head_.names[0] = me;
    head_.names[1] = opponent;
}

void Recorder::add(int side, const std::string& s) { log_.push_back(std::string(sideName(side)) + " " + s); }

void Recorder::openGame() {
    while (!log_.empty() && !starts(log_.back(), "White") && !starts(log_.back(), "Black")) {  // announced twice, nothing played
        const bool game = starts(log_.back(), "Game ");
        log_.pop_back();
        if (game) { --games_; break; }
    }
    log_.push_back("Game " + std::to_string(++games_));
    if (score_[0] || score_[1]) log_.push_back("Score " + std::to_string(score_[0]) + " " + std::to_string(score_[1]));
    cur_ = Board::initial();
    cube_ = 1;
    owner_ = -1;
    side_ = -1;
    open_ = true;
    over_ = false;
}

void Recorder::rolled(int side, Roll r) {
    side_ = side;
    roll_ = r;
}

void Recorder::commit(const Play& p) {
    const std::string mv = movesText(p.moves);
    add(side_, std::to_string(roll_.d1) + "-" + std::to_string(roll_.d2) + ":" + (mv.empty() ? " (no legal move)" : " " + mv));
    cur_ = p.result;
    side_ = -1;
}

bool Recorder::played(const Board& after) {
    if (side_ < 0) return false;
    for (const Play& p : legalPlays(cur_, side_, roll_))
        if (p.result == after) {
            commit(p);
            return true;
        }
    return false;
}

bool Recorder::text(const std::string& line) {
    if (!active_) return false;
    static const std::regex reOpen(R"(^You rolled ([1-6]), (\S+) rolled ([1-6]))");
    static const std::regex reRoll(R"(^(\S+) rolls? ([1-6]) and ([1-6]))");
    static const std::regex reStuck(R"(^(\S+) can't move)");
    static const std::regex reDouble(R"(^(\S+) (?:doubles?|redoubles?)\b)");
    static const std::regex reTake(R"(^(\S+) accepts? the (?:re)?double)");
    static const std::regex reWin(R"(^(\S+) wins? the game and gets? (\d+) points?)");
    static const std::regex reDrop(R"(^(\S+) gives? up\. (\S+) wins? (\d+) points?)");
    static const std::regex reResigned(R"(^(\S+) accepts? and wins? (\d+) points?)");
    std::smatch m;
    if (starts(line, "Starting a new game")) {
        openGame();
        return false;
    }
    if (std::regex_search(line, m, reOpen)) {
        const int a = std::stoi(m[1]), b = std::stoi(m[3]);
        if (who(m[2]) != 1) return false;
        if (!open_ || over_) openGame();
        if (a != b) {
            log_.push_back("Opening roll: White " + std::to_string(a) + ", Black " + std::to_string(b));
            rolled(a > b ? 0 : 1, a > b ? Roll{a, b} : Roll{b, a});
        }
        return false;
    }
    if (!open_ || over_) return false;  // (a resumed game starts with its board)
    if (std::regex_search(line, m, reRoll)) {
        if (const int s = who(m[1]); s >= 0) rolled(s, Roll{std::stoi(m[2]), std::stoi(m[3])});
        return false;
    }
    if (std::regex_search(line, m, reStuck)) {
        if (const int s = who(m[1]); s >= 0 && s == side_) return played(cur_);
        return false;
    }
    if (std::regex_search(line, m, reDouble)) {
        const int s = who(m[1]);
        if (s < 0) return false;
        add(s, "doubles to " + std::to_string(cube_ * 2));
        return true;
    }
    if (std::regex_search(line, m, reTake)) {
        const int s = who(m[1]);
        if (s < 0) return false;
        add(s, "takes");
        cube_ *= 2;
        owner_ = s;
        return true;
    }
    int winner = -1, points = 0;
    if (std::regex_search(line, m, reWin)) {
        winner = who(m[1]);
        points = std::stoi(m[2]);
        // the last checkers off: FIBS may send no board for them
        if (winner >= 0 && winner == side_)
            for (const Play& p : legalPlays(cur_, side_, roll_))
                if (p.result.off(side_) == kCheckers) {
                    commit(p);
                    break;
                }
    } else if (std::regex_search(line, m, reDrop)) {
        winner = who(m[2]);
        points = std::stoi(m[3]);
        if (winner >= 0) add(1 - winner, "drops");
    } else if (std::regex_search(line, m, reResigned)) {
        winner = who(m[1]);
        points = std::stoi(m[2]);
        if (winner >= 0) add(1 - winner, "resigns");
    }
    if (winner < 0) return false;
    score_[winner] += points;
    add(winner, "wins " + std::to_string(points) + " point(s)  Score: White " + std::to_string(score_[0]) + ", Black " + std::to_string(score_[1]));
    over_ = true;
    side_ = -1;
    return true;
}

bool Recorder::board(const BoardState& bs) {
    if (!active_ || !bs.isOwnGame()) return false;
    head_.length = bs.unlimited() ? 0 : bs.matchLength;
    if (over_ || bs.turn == 0) return false;
    const Board b = bs.toBoard();
    const int owner = bs.cube <= 1 ? -1 : bs.mayDouble[0] ? 0 : 1;
    auto position = [&] {
        cur_ = b;
        cube_ = bs.cube;
        owner_ = owner;
        side_ = -1;
        log_.push_back("Position " + std::to_string(cube_) + " " + std::to_string(owner_) + " " + b.serialize());
    };
    bool news = false;
    if (!open_) {
        score_[0] = bs.score[0];
        score_[1] = bs.score[1];
        openGame();
        position();
    } else if (!(b == cur_)) {
        news = played(b);
        if (!news) position();  // we missed something: go on from here
    }
    if (bs.myDice[0] && bs.myTurn() && side_ < 0) rolled(0, Roll{bs.myDice[0], bs.myDice[1]});
    if (bs.oppDice[0] && !bs.myTurn() && side_ < 0) rolled(1, Roll{bs.oppDice[0], bs.oppDice[1]});
    return news;
}

std::string Recorder::record() const {
    bool any = false;
    std::string s;
    for (const std::string& l : log_) {
        any = any || starts(l, "White") || starts(l, "Black");
        s += l + "\n";
    }
    return any ? recordHeader(head_) + s : std::string();
}

std::vector<std::string> recordsFromLog(const std::string& log, const std::string& me, long long day) {
    static const std::regex reStart(R"(^(?:\*\* You are now playing (?:a \d+ point|an unlimited) match with (\S+)|\*\* Player (\S+) has joined you for|(\S+) has joined you\. Your running match was loaded|You are now playing with (\S+)\. Your running match was loaded))");
    std::vector<std::string> out;
    Recorder rec;
    bool mine = false;
    auto finish = [&] {
        if (rec.active() && !rec.record().empty()) out.push_back(rec.record());
        rec.stop();
    };
    std::istringstream in(log);
    std::string line;
    while (std::getline(in, line)) {  // "17:50:20.425 < text"
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 15 || line[13] != '<') continue;
        const std::string t = line.substr(15 > line.size() ? line.size() : 15);
        if (starts(t, "1 ")) {  // the login: whose session this is
            finish();
            const auto w = splitWords(t);
            mine = w.size() > 1 && w[1] == me;
            continue;
        }
        if (!mine || clipCode(t)) continue;
        std::smatch m;
        if (std::regex_search(t, m, reStart)) {
            finish();
            std::string opp;
            for (int i = 1; i <= 4; ++i)
                if (m[i].matched) opp = m[i];
            while (!opp.empty() && opp.back() == '.') opp.pop_back();
            rec.start(day + std::atoi(line.c_str()) * 3600LL + std::atoi(line.c_str() + 3) * 60 + std::atoi(line.c_str() + 6), me, opp);
        } else if (starts(t, "board:")) {
            BoardState bs;
            if (parseBoard(t, bs) && bs.opponent == rec.head().names[1]) rec.board(bs);
        } else if (rec.active()) {
            rec.text(t);
            if (has(t, " point match") && (starts(t, "You win the ") || starts(t, (rec.head().names[1] + " wins the ").c_str()))) finish();
        }
    }
    finish();
    return out;
}

}  // namespace bg::fibs
