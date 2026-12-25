#include "core/engine_task.h"

#include <algorithm>
#include <limits>
#include <sstream>

#include "core/gnubg_engine.h"

namespace bg::task {
namespace {
void put(std::ostream& o, const std::vector<Move>& moves) {
    o << ' ' << moves.size();
    for (const Move& m : moves) o << ' ' << int(m.from) << ' ' << int(m.to) << ' ' << int(m.die) << ' ' << m.hit;
}
bool get(std::istream& in, std::vector<Move>& moves) {
    size_t n = 0;
    if (!(in >> n) || n > 4) return false;
    moves.clear();
    for (size_t i = 0; i < n; ++i) {
        int from = 0, to = 0, die = 0;
        bool hit = false;
        if (!(in >> from >> to >> die >> hit) || from < 0 || from > 25 || to < 0 || to > 25) return false;
        moves.push_back(Move{int8_t(from), int8_t(to), int8_t(die), hit});
    }
    return true;
}
bool get(std::istream& in, Board& b) {
    for (auto& side : b.p)
        for (auto& n : side) {
            int v = 0;
            if (!(in >> v)) return false;
            n = int8_t(v);
        }
    return b.valid();
}
std::ostringstream text() {
    std::ostringstream o;
    o.precision(std::numeric_limits<double>::max_digits10);
    return o;
}
std::istringstream answerTo(const char* kind, const std::string& s) {
    std::istringstream in(s);
    std::string word;
    in >> word;
    if (word != kind) in.setstate(std::ios::failbit);
    return in;
}
}  // namespace

std::string play(const Board& b, int side, Roll r, int plies) {
    std::ostringstream o = text();
    o << "play " << plies << ' ' << gnubg::scoreText() << ' ' << side << ' ' << r.d1 << ' ' << r.d2 << ' ' << b.serialize();
    return o.str();
}
std::string cube(const Board& b, int side, int plies) {
    std::ostringstream o = text();
    o << "cube " << plies << ' ' << gnubg::scoreText() << ' ' << side << ' ' << b.serialize();
    return o.str();
}
std::string take(const Board& b, int doubler, int plies) {
    std::ostringstream o = text();
    o << "take " << plies << ' ' << gnubg::scoreText() << ' ' << doubler << ' ' << b.serialize();
    return o.str();
}
std::string step(const MatchRecord& m, const RecGame& g, const RecStep& s, int plies) {
    const size_t at = size_t(&s - g.steps.data());
    const bool afterTake = at > 0 && at < g.steps.size() && g.steps[at - 1].kind == RecStep::Take;
    std::ostringstream o = text();
    o << "step " << plies << ' ' << m.length << ' ' << g.score[0] << ' ' << g.score[1] << ' ' << g.crawford << ' ' << afterTake << ' ' << int(s.kind) << ' ' << s.side << ' '
      << s.roll.d1 << ' ' << s.roll.d2 << ' ' << s.cube << ' ' << s.owner << ' ' << s.opening << ' ' << s.before.serialize() << ' ' << s.after.serialize();
    return o.str();
}
std::string position(const Position& p, int plies) {
    std::ostringstream o = text();
    o << "position " << plies << ' ' << p.length << ' ' << p.score[0] << ' ' << p.score[1] << ' ' << p.cube << ' ' << p.owner << ' ' << p.crawford << ' ' << p.side << ' ' << p.roll.d1 << ' '
      << p.roll.d2 << ' ' << p.board.serialize();
    return o.str();
}

std::string run(const std::string& task) {
    const std::string error = "error";
    std::istringstream in(task);
    std::string kind;
    int plies = 0;
    if (!(in >> kind >> plies) || plies < 0 || plies > 3 || !gnubg::ready()) return error;
    std::ostringstream o = text();
    o << kind;
    Board b;
    int side = 0;
    if (kind == "play") {
        Roll r{0, 0};
        if (!gnubg::setScore(in) || !(in >> side >> r.d1 >> r.d2) || !get(in, b) || !r.valid() || side < 0 || side > 1) return error;
        put(o, gnubg::bestPlay(b, side, r, plies).moves);
        o << ' ' << gnubg::lastPlayInfo().gain;
    } else if (kind == "cube" || kind == "take") {
        if (!gnubg::setScore(in) || !(in >> side) || !get(in, b) || side < 0 || side > 1) return error;
        if (kind == "take") {
            o << ' ' << gnubg::shouldTake(b, side, plies);
        } else {
            const gnubg::CubeAdvice a = gnubg::cubeAdvice(b, side, plies);
            o << ' ' << a.shouldDouble << ' ' << a.tooGood;
        }
    } else if (kind == "step") {
        MatchRecord m;
        RecGame g;
        RecStep s;
        bool afterTake = false;
        int what = 0;
        if (!(in >> m.length >> g.score[0] >> g.score[1] >> g.crawford >> afterTake >> what >> s.side >> s.roll.d1 >> s.roll.d2 >> s.cube >> s.owner >> s.opening) || !get(in, s.before) ||
            !get(in, s.after) || what < 0 || what > int(RecStep::Resign) || s.side < 0 || s.side > 1)
            return error;
        s.kind = RecStep::Kind(what);
        if (afterTake) {
            g.steps.emplace_back();
            g.steps.back().kind = RecStep::Take;
        }
        g.steps.push_back(s);
        const StepReview v = reviewStep(m, g, g.steps.back(), plies);
        o << ' ' << v.plies << ' ' << v.decision << ' ' << v.cubeDecision << ' ' << v.loss << ' ' << v.cubeLoss << ' ' << v.luck << ' ' << v.unit;
        put(o, v.best);
    } else if (kind == "position") {
        Position p;
        if (!(in >> p.length >> p.score[0] >> p.score[1] >> p.cube >> p.owner >> p.crawford >> p.side >> p.roll.d1 >> p.roll.d2) || !get(in, p.board) || !positionProblem(p).empty()) return error;
        const PositionAdvice a = advise(p, plies);
        o << ' ' << a.cube << ' ' << a.mayDouble << ' ' << a.shouldDouble << ' ' << a.tooGood << ' ' << a.take << ' ' << a.noDouble << ' ' << a.doubleTake << ' ' << a.doublePass << ' ' << a.win << ' '
          << a.gammon << ' ' << a.backgammon << ' ' << a.loseGammon << ' ' << a.loseBackgammon << ' ' << a.plays.size();
        for (const auto& c : a.plays) {
            o << ' ' << c.value;
            put(o, c.moves);
        }
    } else return error;
    return o.str();
}

bool readPlay(const std::string& s, std::vector<Move>& moves, double* gain) {
    std::istringstream in = answerTo("play", s);
    double g = 0;
    if (!get(in, moves) || !(in >> g)) return false;
    if (gain) *gain = g;
    return true;
}
bool readCube(const std::string& s, bool& shouldDouble, bool& tooGood) {
    std::istringstream in = answerTo("cube", s);
    return bool(in >> shouldDouble >> tooGood);
}
bool readTake(const std::string& s, bool& take) {
    std::istringstream in = answerTo("take", s);
    return bool(in >> take);
}
bool readStep(const std::string& s, StepReview& v) {
    std::istringstream in = answerTo("step", s);
    v = StepReview{};
    if (!(in >> v.plies >> v.decision >> v.cubeDecision >> v.loss >> v.cubeLoss >> v.luck >> v.unit) || !(v.unit > 0) || !get(in, v.best)) return false;
    return v.done = true;
}
bool readPosition(const std::string& s, PositionAdvice& a) {
    std::istringstream in = answerTo("position", s);
    size_t n = 0;
    a = PositionAdvice{};
    if (!(in >> a.cube >> a.mayDouble >> a.shouldDouble >> a.tooGood >> a.take >> a.noDouble >> a.doubleTake >> a.doublePass >> a.win >> a.gammon >> a.backgammon >> a.loseGammon >>
          a.loseBackgammon >> n) || n > 5)
        return false;
    a.plays.resize(n);
    for (auto& c : a.plays)
        if (!(in >> c.value) || !get(in, c.moves)) return false;
    return true;
}

}  // namespace bg::task
