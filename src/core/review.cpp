#include "core/review.h"

#include <algorithm>
#include <sstream>

#include "core/ai.h"
#include "core/gnubg_engine.h"

namespace bg {

Verdict verdict(double e) {
    return e >= 0.16 ? Verdict::Blunder : e >= 0.08 ? Verdict::Mistake : e >= 0.04 ? Verdict::Doubtful : Verdict::Fine;
}

const wchar_t* verdictName(Verdict v) {
    static const wchar_t* const names[] = {L"Fine", L"Doubtful", L"Mistake", L"Blunder"};
    return names[int(v)];
}

static gnubg::MatchContext context(const MatchRecord& m, const RecGame& g, const RecStep& s) {
    gnubg::MatchContext c;
    c.length = m.length;
    c.away[0] = m.length - g.score[0];
    c.away[1] = m.length - g.score[1];
    c.cube = s.cube;
    c.owner = s.owner;
    c.crawford = g.crawford;
    return c;
}

StepReview reviewPlay(const Board& before, int side, Roll r, const Board& after, int plies) {
    StepReview v;
    v.unit = std::max(1e-6, gnubg::pointValue());
    v.decision = uniqueResults(before, side, r).size() > 1;
    if (v.decision) {
        const Play p = gnubg::bestPlay(before, side, r, plies);
        if (!(p.result == after)) {
            v.loss = std::max(0.0, gnubg::valueAfterMove(p.result, side, plies) - gnubg::valueAfterMove(after, side, plies));
            v.best = p.moves;
        }
    }
    v.done = true;
    v.plies = plies;
    return v;
}

// The value of a roll before it is played: the best play, looked at quickly.
static double rollValue(const Board& b, int side, Roll r) {
    double best = -1e9;
    for (const Board& x : uniqueResults(b, side, r)) best = std::max(best, gnubg::valueAfterMove(x, side, 0));
    return best;
}

StepReview reviewStep(const MatchRecord& m, const RecGame& g, const RecStep& s, int plies) {
    StepReview v;
    v.done = true;
    v.plies = plies;
    if (!gnubg::ready() || s.kind == RecStep::Resign) return v;
    const gnubg::MatchContext c = context(m, g, s);
    if (m.length && (c.away[0] <= 0 || c.away[1] <= 0)) return v;
    if (s.kind == RecStep::Play && s.roll.valid()) {
        gnubg::setMatch(c);  // (length 0: points)
        v = reviewPlay(s.before, s.side, s.roll, s.after, plies);
        if (!s.opening) {
            double mean = 0;
            for (int a = 1; a <= 6; ++a)
                for (int b = a; b <= 6; ++b) mean += (a == b ? 1 : 2) * rollValue(s.before, s.side, Roll{a, b});
            v.luck = rollValue(s.before, s.side, s.roll) - mean / 36;
        }
    }
    // The cube: a double, the answer to one, or a roll by somebody who could have doubled.
    const int doubler = s.kind == RecStep::Take || s.kind == RecStep::Drop ? 1 - s.side : s.side;
    const bool may = !s.opening && !g.crawford && (s.owner < 0 || s.owner == doubler) && s.cube < 64 &&
                     (!m.length || g.score[doubler] + s.cube < m.length);
    if (!may) return v;
    if (s.kind == RecStep::Play) {  // rolled right after a take: the choice was made
        const size_t at = size_t(&s - g.steps.data());
        if (at > 0 && at < g.steps.size() && g.steps[at - 1].kind == RecStep::Take) return v;
    }
    if (m.length) gnubg::setMatch(c);
    else gnubg::setLongMatch(s.owner);
    const double unit = std::max(1e-6, gnubg::pointValue());
    const gnubg::CubeAdvice a = gnubg::cubeAdvice(s.before, doubler, plies);
    // in unlimited play the long match's chances are turned back into points
    const double scale = m.length ? 1.0 : 1.0 / unit;
    const double nd = a.mwcNoDouble * scale, dt = a.mwcDoubleTake * scale, dp = a.mwcDoublePass * scale;
    v.unit = m.length ? unit : 1.0;
    v.cubeDecision = true;
    switch (s.kind) {
        case RecStep::Play: v.cubeLoss = std::max(0.0, std::min(dt, dp) - nd); break;
        case RecStep::Double: v.loss = std::max(0.0, nd - std::min(dt, dp)); break;
        case RecStep::Take: v.loss = std::max(0.0, dt - dp); break;
        case RecStep::Drop: v.loss = std::max(0.0, dp - dt); break;
        default: break;
    }
    return v;
}

void SideReview::add(const RecStep& s, const StepReview& r) {
    if (!r.done) return;
    luck += r.luck;
    if (!r.decision && s.kind == RecStep::Play && r.cubeLoss <= 0) return;
    if (s.kind == RecStep::Resign) return;
    ++decisions;
    ++count[int(verdict(r.error()))];
    lost += r.loss + r.cubeLoss;
    error += (r.loss + r.cubeLoss) / r.unit;
    const double cube = s.kind == RecStep::Play ? r.cubeLoss : r.loss;
    cubeError += cube / r.unit;
    cubeDecisions += s.kind != RecStep::Play || r.cubeLoss > 0;
}

SideReview& SideReview::operator+=(const SideReview& o) {
    decisions += o.decisions;
    for (int i = 0; i < 4; ++i) count[i] += o.count[i];
    lost += o.lost;
    error += o.error;
    luck += o.luck;
    cubeError += o.cubeError;
    cubeDecisions += o.cubeDecisions;
    return *this;
}

std::array<SideReview, 2> sides(const MatchRecord& m, const MatchReview& r) {
    std::array<SideReview, 2> sum;
    for (size_t g = 0; g < r.size() && g < m.games.size(); ++g)
        for (size_t i = 0; i < r[g].size() && i < m.games[g].steps.size(); ++i) sum[m.games[g].steps[i].side].add(m.games[g].steps[i], r[g][i]);
    return sum;
}

std::string reviewText(const MatchReview& r) {
    std::ostringstream s;
    s << "fibsmaster-review 1\n";
    for (const auto& g : r) {
        s << "game " << g.size() << "\n";
        for (const StepReview& v : g) {
            s << (v.done ? v.plies : 0) << ' ' << v.decision << ' ' << v.cubeDecision << ' ' << v.loss << ' ' << v.cubeLoss << ' ' << v.luck << ' ' << v.unit << ' ' << v.best.size();
            for (const Move& m : v.best) s << ' ' << int(m.from) << ' ' << int(m.to) << ' ' << int(m.die) << ' ' << m.hit;
            s << "\n";
        }
    }
    return s.str();
}

bool parseReview(const std::string& text, const MatchRecord& m, MatchReview& out) {
    std::istringstream s(text);
    std::string word;
    int version = 0;
    if (!(s >> word >> version) || word != "fibsmaster-review" || version != 1) return false;
    MatchReview r(m.games.size());
    for (size_t g = 0; g < r.size(); ++g) {
        size_t n = 0;
        if (!(s >> word >> n) || word != "game" || n != m.games[g].steps.size()) return false;
        r[g].resize(n);
        for (StepReview& v : r[g]) {
            size_t moves = 0;
            int plies = 0;  // (1 in reviews from before there was a choice: 2-ply)
            if (!(s >> plies >> v.decision >> v.cubeDecision >> v.loss >> v.cubeLoss >> v.luck >> v.unit >> moves) || moves > 4 || !(v.unit > 0)) return false;
            v.done = plies > 0;
            v.plies = std::max(2, plies);
            for (size_t i = 0; i < moves; ++i) {
                int from = 0, to = 0, die = 0;
                bool hit = false;
                if (!(s >> from >> to >> die >> hit) || from < 0 || from > 25 || to < 0 || to > 25) return false;
                v.best.push_back(Move{int8_t(from), int8_t(to), int8_t(die), hit});
            }
        }
    }
    if (s >> word) return false;  // more games than the match has
    out = std::move(r);
    return true;
}

Question questionAt(const RecStep& s, const StepReview& r) {
    if (!r.done || verdict(r.error()) == Verdict::Fine) return Question::None;
    switch (s.kind) {
        case RecStep::Play: return r.cubeLoss >= r.loss ? Question::DoubleOrRoll : Question::Play;
        case RecStep::Double: return Question::DoubleOrRoll;
        case RecStep::Take: case RecStep::Drop: return Question::TakeOrDrop;
        default: return Question::None;
    }
}

std::string positionProblem(const Position& p) {
    if (!p.board.valid()) return "Each side needs 15 checkers, and they can't share a point.";
    int closed[2] = {0, 0};
    for (int s : {0, 1}) {
        if (p.board.off(s) == kCheckers) return "One side has borne off all its checkers.";
        for (int q = 1; q <= 6; ++q) closed[s] += p.board.p[s][q] >= 2;
    }
    if (p.board.bar(0) && p.board.bar(1) && closed[0] == 6 && closed[1] == 6) return "Nobody could ever move here.";
    if (p.length && (p.score[0] >= p.length || p.score[1] >= p.length)) return "The match is already won at that score.";
    if (p.roll.d1 && !p.roll.d2) return "Choose the second die too.";
    if (!p.roll.d1 && p.roll.d2) return "Choose the first die too.";
    return "";
}

PositionAdvice advise(const Position& p, int plies) {
    PositionAdvice a;
    if (!gnubg::ready() || !positionProblem(p).empty()) return a;
    gnubg::MatchContext c;
    c.length = p.length;
    for (int s : {0, 1}) c.away[s] = p.length - p.score[s];
    c.cube = p.cube;
    c.owner = p.owner;
    c.crawford = p.crawford;
    if (p.roll.d1) {
        gnubg::setMatch(c);
        std::vector<Play> plays;  // one for each position that can be reached
        for (Play& q : legalPlays(p.board, p.side, p.roll))
            if (!q.moves.empty() && std::none_of(plays.begin(), plays.end(), [&](const Play& o) { return o.result == q.result; })) plays.push_back(std::move(q));
        std::vector<std::pair<double, size_t>> order;
        for (size_t i = 0; i < plays.size(); ++i) order.push_back({gnubg::valueAfterMove(plays[i].result, p.side, 0), i});
        std::sort(order.begin(), order.end(), [](auto& x, auto& y) { return x.first > y.first; });
        order.resize(std::min<size_t>(order.size(), 8));
        for (auto& [v, i] : order) v = gnubg::valueAfterMove(plays[i].result, p.side, 2);
        std::sort(order.begin(), order.end(), [](auto& x, auto& y) { return x.first > y.first; });
        if (plies > 2) {  // the five that are shown, all as deep
            order.resize(std::min<size_t>(order.size(), 5));
            for (auto& [v, i] : order) v = gnubg::valueAfterMove(plays[i].result, p.side, plies);
            std::sort(order.begin(), order.end(), [](auto& x, auto& y) { return x.first > y.first; });
        }
        for (size_t k = 0; k < order.size() && k < 5; ++k) a.plays.push_back({plays[order[k].second].moves, order[k].first});
        return a;
    }
    a.cube = true;
    const gnubg::Eval e = gnubg::evaluate(p.board, p.side, plies);
    a.win = e.win; a.gammon = e.winGammon; a.backgammon = e.winBackgammon; a.loseGammon = e.loseGammon; a.loseBackgammon = e.loseBackgammon;
    a.mayDouble = !p.crawford && (p.owner < 0 || p.owner == p.side) && p.cube < 64 && (!p.length || p.score[p.side] + p.cube < p.length);
    if (!a.mayDouble) return a;
    if (p.length) gnubg::setMatch(c);
    else gnubg::setLongMatch(p.owner);
    const gnubg::CubeAdvice q = gnubg::cubeAdvice(p.board, p.side, plies);
    const double point = std::max(1e-6, gnubg::pointValue());
    auto value = [&](double mwc) { return p.length ? mwc : (mwc - 0.5) / point; };  // even is no points either way
    a.noDouble = value(q.mwcNoDouble);
    a.doubleTake = value(q.mwcDoubleTake);
    a.doublePass = value(q.mwcDoublePass);
    a.shouldDouble = q.shouldDouble;
    a.tooGood = q.tooGood;
    a.take = q.mwcDoubleTake <= q.mwcDoublePass;
    return a;
}

}  // namespace bg
