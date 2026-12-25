#include "core/match_record.h"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace bg {

int MatchRecord::score(int side) const {
    if (games.empty()) return 0;
    const RecGame& g = games.back();
    return g.score[side] + (g.winner == side ? g.points : 0);
}

bool MatchRecord::finished() const { return length > 0 && (score(0) >= length || score(1) >= length); }

std::string movesText(const std::vector<Move>& moves) {
    std::string s;
    for (const Move& m : moves) {
        if (!s.empty()) s += ' ';
        s += m.from == kBar ? "bar" : std::to_string(m.from);
        s += '/';
        s += m.to == kOff ? "off" : std::to_string(m.to);
        if (m.hit) s += '*';
    }
    return s;
}

std::string recordHeader(const MatchRecord& m) {
    std::ostringstream o;
    o << "FIBSMASTER-RECORD 1\ntime " << m.time << "\nlength " << m.length << "\nwhite " << m.names[0] << "\nblack " << m.names[1]
      << "\nsource " << (m.fibs ? "fibs" : "local") << "\nsuggestions " << (m.assisted ? "on" : "off") << "\n\n";
    return o.str();
}

// "24/18*" by `side` on `b`; the die follows from the distance (bearing off from below the die: `roll`'s higher one).
static bool parseMove(const std::string& w, const Board& b, int side, const std::vector<int>& unused, Move& m) {
    const size_t slash = w.find('/');
    if (slash == std::string::npos) return false;
    const int from = w.compare(0, 3, "bar") == 0 ? kBar : std::atoi(w.c_str());
    const int to = w.compare(slash + 1, 3, "off") == 0 ? kOff : std::atoi(w.c_str() + slash + 1);
    if (from < 1 || from > kBar || to < 0 || to >= from || b.p[side][from] < 1) return false;
    int die = from - to;
    if (std::find(unused.begin(), unused.end(), die) == unused.end()) {
        if (to != kOff) return false;
        die = 0;
        for (int d : unused)
            if (d > from) die = std::max(die, d);
        if (!die) return false;
    }
    m = Move{int8_t(from), int8_t(to), int8_t(die), false};
    m.hit = to != kOff && b.p[1 - side][25 - to] == 1;
    return true;
}

bool parseRecord(const std::string& text, MatchRecord& out) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line.rfind("FIBSMASTER-RECORD 1", 0) != 0) return false;
    MatchRecord m;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) break;
        const size_t sp = line.find(' ');
        const std::string key = line.substr(0, sp), v = sp == std::string::npos ? "" : line.substr(sp + 1);
        if (key == "time") m.time = std::atoll(v.c_str());
        else if (key == "length") m.length = std::max(0, std::atoi(v.c_str()));
        else if (key == "white") m.names[0] = v;
        else if (key == "black") m.names[1] = v;
        else if (key == "source") m.fibs = v == "fibs";
        else if (key == "suggestions") m.assisted = v == "on";
    }
    Board cur = Board::initial();
    int cube = 1, owner = -1;
    bool broken = false, crawfordDone = false, first = true;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream w(line);
        std::string a, b;
        w >> a >> b;
        if (a == "Game") {
            RecGame g;
            if (!m.games.empty()) {
                g.score[0] = m.score(0);
                g.score[1] = m.score(1);
            }
            m.games.push_back(g);
            cur = Board::initial();
            cube = 1;
            owner = -1;
            broken = false;
            first = true;
            continue;
        }
        if (m.games.empty()) continue;
        RecGame& g = m.games.back();
        if (a == "Score") {
            g.score[0] = std::atoi(b.c_str());
            w >> g.score[1];
        } else if (a == "Position") {  // "Position <cube> <owner> <board>": joined in the middle
            cube = std::max(1, std::atoi(b.c_str()));
            std::string rest;
            w >> owner;
            std::getline(w, rest);
            broken = !cur.deserialize(rest.substr(rest.find_first_not_of(' ') == std::string::npos ? 0 : rest.find_first_not_of(' '))) || !cur.valid();
            g.fromStart = !broken && cur == Board::initial() && cube == 1 && g.steps.empty();
            first = g.fromStart;
        } else if (a == "White" || a == "Black") {
            const int side = a == "White" ? 0 : 1;
            if (b == "wins") {
                std::string what;
                w >> what;
                if (what == "the") continue;
                g.winner = side;
                g.points = std::atoi(what.c_str());
                continue;
            }
            if (broken) continue;
            RecStep s;
            s.side = side;
            s.before = s.after = cur;
            s.cube = cube;
            s.owner = owner;
            if (b == "doubles") s.kind = RecStep::Double;
            else if (b == "takes") { s.kind = RecStep::Take; cube *= 2; owner = side; }
            else if (b == "drops") s.kind = RecStep::Drop;
            else if (b == "resigns") s.kind = RecStep::Resign;
            else if (b.size() >= 4 && b[1] == '-' && b[3] == ':') {
                s.roll = Roll{b[0] - '0', b[2] - '0'};
                if (!s.roll.valid()) { broken = true; continue; }
                s.opening = first;
                first = false;
                std::vector<int> unused = s.roll.isDouble() ? std::vector<int>(4, s.roll.d1) : std::vector<int>{s.roll.d1, s.roll.d2};
                std::string t;
                while (w >> t && t[0] != '(') {
                    Move mv;
                    if (!parseMove(t, cur, side, unused, mv)) { broken = true; break; }
                    unused.erase(std::find(unused.begin(), unused.end(), int(mv.die)));
                    cur.apply(side, mv);
                    s.moves.push_back(mv);
                }
                if (broken) { g.fromStart = false; continue; }
                s.after = cur;
            } else continue;
            g.steps.push_back(s);
        }
    }
    // the Crawford game: the first one that starts with somebody one point away (a double in it says it isn't)
    for (RecGame& g : m.games) {
        if (m.length < 2 || crawfordDone) continue;
        if (g.score[0] != m.length - 1 && g.score[1] != m.length - 1) continue;
        g.crawford = std::none_of(g.steps.begin(), g.steps.end(), [](const RecStep& s) { return s.kind == RecStep::Double || s.cube > 1; });
        crawfordDone = true;
    }
    out = std::move(m);
    return !out.games.empty();
}

std::string toMat(const MatchRecord& m, int* left) {
    std::ostringstream o;
    auto name = [](std::string s) {
        std::replace(s.begin(), s.end(), ' ', '_');
        return s.empty() ? std::string("Player") : s;
    };
    const std::string n[2] = {name(m.names[0]), name(m.names[1])};
    o << " " << m.length << " point match\n";
    int no = 0, skipped = 0;
    for (const RecGame& g : m.games) {
        if (!g.fromStart || g.steps.empty()) { ++skipped; continue; }
        char buf[200];
        o << "\n Game " << ++no << "\n";
        snprintf(buf, sizeof buf, " %-32s %s", (n[0] + " : " + std::to_string(g.score[0])).c_str(), (n[1] + " : " + std::to_string(g.score[1])).c_str());
        o << buf << "\n";
        // two columns, one entry a turn; White always has the left one
        int row = 0, col = 0;
        auto put = [&](int side, const std::string& s) {
            if (col == 0) {
                snprintf(buf, sizeof buf, "%3d) ", ++row);
                o << buf;
            }
            if (side == 1 && col == 0) { o << std::string(29, ' '); col = 1; }
            if (side == 0) {
                snprintf(buf, sizeof buf, "%-28s ", s.c_str());
                o << buf;
                col = 1;
            } else {
                o << s << "\n";
                col = 0;
            }
        };
        for (const RecStep& s : g.steps) {
            // out of turn can't happen in a whole game, but never write a broken line
            if (s.side == 0 && col == 1) { o << "\n"; col = 0; }
            switch (s.kind) {
                case RecStep::Play: {
                    std::string t = std::to_string(s.roll.d1) + std::to_string(s.roll.d2) + ":";
                    for (const Move& mv : s.moves) t += " " + std::to_string(mv.from) + "/" + std::to_string(mv.to) + (mv.hit ? "*" : "");
                    put(s.side, t);
                    break;
                }
                case RecStep::Double: put(s.side, " Doubles => " + std::to_string(s.cube * 2)); break;
                case RecStep::Take: put(s.side, " Takes"); break;
                case RecStep::Drop: put(s.side, " Drops"); break;
                case RecStep::Resign: break;  // the line below tells who won what
            }
        }
        if (col == 1) o << "\n";
        if (g.winner >= 0) {
            o << (g.winner == 0 ? std::string(6, ' ') : std::string(34, ' ')) << "Wins " << g.points << " point" << (g.points == 1 ? "" : "s");
            if (m.length && g.score[g.winner] + g.points >= m.length) o << " and the match";
            o << "\n";
        }
    }
    if (left) *left = skipped;
    return no ? o.str() : std::string();
}

}  // namespace bg
