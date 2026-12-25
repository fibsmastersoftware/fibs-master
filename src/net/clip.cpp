#include "net/clip.h"

#include <cstdlib>
#include <cstring>
#include <sstream>

namespace bg::fibs {

std::vector<std::string> splitWords(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

static std::vector<std::string> splitColons(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        size_t p = s.find(':', start);
        out.push_back(s.substr(start, p == std::string::npos ? std::string::npos : p - start));
        if (p == std::string::npos) break;
        start = p + 1;
    }
    return out;
}

static bool toInt(const std::string& s, int& v) {
    if (s.empty()) return false;
    char* end = nullptr;
    long x = std::strtol(s.c_str(), &end, 10);
    if (*end) return false;
    v = int(x);
    return true;
}

// board:You:opp:3:0:0:<26 points>:turn:d1:d2:od1:od2:cube:may1:may2:wasdbl:colour:dir:home:bar:off1:off2:bar1:bar2:canmove:forced:crawford:redoubles
bool parseBoard(const std::string& line, BoardState& b) {
    if (line.rfind("board:", 0) != 0) return false;
    auto f = splitColons(line);
    if (f.size() != 53) return false;
    BoardState o;
    o.player = f[1];
    o.opponent = f[2];
    int v[53] = {};
    for (size_t i = 3; i < 53; ++i)
        if (!toInt(f[i], v[i])) return false;
    o.matchLength = v[3];
    o.score[0] = v[4];
    o.score[1] = v[5];
    for (int i = 0; i < 26; ++i) o.pts[i] = v[6 + i];
    o.turn = v[32];
    o.myDice[0] = v[33]; o.myDice[1] = v[34];
    o.oppDice[0] = v[35]; o.oppDice[1] = v[36];
    o.cube = v[37];
    o.mayDouble[0] = v[38] != 0;
    o.mayDouble[1] = v[39] != 0;
    o.wasDoubled = v[40] != 0;
    o.colour = v[41];
    o.direction = v[42];
    o.off[0] = v[45]; o.off[1] = v[46];
    o.onBar[0] = v[47]; o.onBar[1] = v[48];
    o.canMove = v[49];
    o.redoubles = v[52];
    if ((o.colour != 1 && o.colour != -1) || (o.direction != 1 && o.direction != -1)) return false;
    // a damaged line is no board: nobody plays or judges a position that can't be
    auto within = [](int x, int lo, int hi) { return x >= lo && x <= hi; };
    for (int d : {o.myDice[0], o.myDice[1], o.oppDice[0], o.oppDice[1]})
        if (!within(d, 0, 6)) return false;
    for (int n : o.pts)
        if (!within(n, -kCheckers, kCheckers)) return false;
    if (!within(o.onBar[0], 0, kCheckers) || !within(o.onBar[1], 0, kCheckers) || o.cube < 1 || o.matchLength < 0 || o.score[0] < 0 || o.score[1] < 0) return false;
    const Board shape = o.toBoard();
    if (shape.p[0][kOff] < 0 || shape.p[1][kOff] < 0) return false;
    b = o;
    return true;
}

Board BoardState::toBoard() const {
    Board b;
    for (int abs = 1; abs <= 24; ++abs) {
        int v = pts[abs];
        if (!v) continue;
        int mine = myPoint(abs);
        if (v * colour > 0) b.p[0][mine] = int8_t(v * colour);
        else b.p[1][25 - mine] = int8_t(-v * colour);
    }
    b.p[0][kBar] = int8_t(onBar[0]);
    b.p[1][kBar] = int8_t(onBar[1]);
    for (int s = 0; s < 2; ++s) b.p[s][kOff] = int8_t(kCheckers - b.onBoard(s));
    return b;
}

std::vector<std::string> splitGlued(const std::string& line) {
    if (line.rfind("board:", 0) == 0) {
        // The 53rd field (redoubles) is a single digit; anything after it is another message.
        size_t pos = 0;
        int colons = 0;
        while (colons < 52 && (pos = line.find(':', pos)) != std::string::npos) { ++colons; ++pos; }
        if (colons == 52 && pos + 1 < line.size()) {
            std::string rest = line.substr(pos + 1);
            if (!rest.empty() && rest.find(' ') != std::string::npos)
                return {line.substr(0, pos + 1), rest};
        }
        return {line};
    }
    const char* marker = "The cube shows ";
    size_t m = line.find(marker);
    if (m != std::string::npos) {
        size_t p = m + std::strlen(marker);
        while (p < line.size() && isdigit(static_cast<unsigned char>(line[p]))) ++p;
        if (p < line.size() && line[p] == '.' && p + 1 < line.size())
            return {line.substr(0, p + 1), line.substr(p + 1)};
    }
    return {line};
}

std::string moveCommand(const BoardState& bs, const std::vector<Move>& moves) {
    std::string s = "move";
    for (const Move& m : moves) {
        s += ' ';
        s += m.from == kBar ? std::string("bar") : std::to_string(bs.absPoint(m.from));
        s += '-';
        s += m.to == kOff ? std::string("off") : std::to_string(bs.absPoint(m.to));
    }
    return s;
}

int clipCode(const std::string& line) {
    size_t i = 0;
    while (i < line.size() && i < 3 && isdigit(static_cast<unsigned char>(line[i]))) ++i;
    if (i == 0 || i > 2) return 0;
    if (i < line.size() && line[i] != ' ') return 0;
    int c = std::atoi(line.substr(0, i).c_str());
    return c >= 1 && c <= 19 ? c : 0;
}

bool parseWho(const std::string& line, WhoInfo& w) {
    auto t = splitWords(line);
    if (t.size() < 12 || t[0] != "5") return false;
    w.name = t[1];
    w.opponent = t[2] == "-" ? "" : t[2];
    w.watching = t[3] == "-" ? "" : t[3];
    w.ready = t[4] == "1";
    w.away = t[5] == "1";
    w.rating = std::atof(t[6].c_str());
    w.experience = std::atoi(t[7].c_str());
    w.idle = std::atoi(t[8].c_str());
    w.login = std::atoll(t[9].c_str());
    w.host = t[10] == "-" ? "" : t[10];
    w.client = t[11] == "-" ? "" : t[11];
    return true;
}

bool parseOwnInfo(const std::string& line, OwnInfo& o) {
    auto t = splitWords(line);
    if (t.size() < 21 || t[0] != "2") return false;
    o.name = t[1];
    o.autoboard = t[3] == "1";
    o.autodouble = t[4] == "1";
    o.automove = t[5] == "1";
    o.dbl = t[9] == "1";
    o.experience = std::atoi(t[10].c_str());
    o.greedy = t[11] == "1";
    o.rating = std::atof(t[15].c_str());
    o.ready = t[17] == "1";
    o.silent = t[20] == "1";
    return true;
}

}  // namespace bg::fibs
