#include "core/rules.h"

#include <algorithm>

namespace bg {

void singleMoves(const Board& b, int side, int die, std::vector<Move>& out) {
    const auto& me = b.p[side];
    const auto& op = b.p[1 - side];
    auto open = [&](int to, bool& hit) {
        int oc = op[25 - to];
        hit = oc == 1;
        return oc < 2;
    };
    if (me[kBar] > 0) {
        int to = 25 - die;
        bool hit;
        if (open(to, hit)) out.push_back({int8_t(kBar), int8_t(to), int8_t(die), hit});
        return;  // nothing else may move while on the bar
    }
    const bool home = b.allHome(side);
    for (int from = 24; from >= 1; --from) {
        if (!me[from]) continue;
        int to = from - die;
        if (to >= 1) {
            bool hit;
            if (open(to, hit)) out.push_back({int8_t(from), int8_t(to), int8_t(die), hit});
        } else if (home) {
            bool exact = to == 0;
            bool higherOccupied = false;
            for (int q = from + 1; q <= 6; ++q)
                if (me[q]) { higherOccupied = true; break; }
            if (exact || !higherOccupied)
                out.push_back({int8_t(from), int8_t(kOff), int8_t(die), false});
        }
    }
}

static void search(const Board& b, int side, std::vector<int>& dice, std::vector<Move>& seq,
                   std::vector<Play>& out) {
    bool any = false;
    std::vector<int> tried;
    for (size_t i = 0; i < dice.size(); ++i) {
        int d = dice[i];
        if (std::find(tried.begin(), tried.end(), d) != tried.end()) continue;
        tried.push_back(d);
        std::vector<Move> ms;
        singleMoves(b, side, d, ms);
        for (const Move& m : ms) {
            any = true;
            Board nb = b;
            nb.apply(side, m);
            dice.erase(dice.begin() + i);
            seq.push_back(m);
            search(nb, side, dice, seq, out);
            seq.pop_back();
            dice.insert(dice.begin() + i, d);
        }
    }
    if (!any) out.push_back({seq, b});
}

std::vector<Play> legalPlays(const Board& b, int side, Roll r) {
    std::vector<int> dice = r.isDouble() ? std::vector<int>{r.d1, r.d1, r.d1, r.d1}
                                         : std::vector<int>{std::max(r.d1, r.d2), std::min(r.d1, r.d2)};
    std::vector<Play> all;
    std::vector<Move> seq;
    search(b, side, dice, seq, all);

    size_t maxLen = 0;
    for (auto& p : all) maxLen = std::max(maxLen, p.moves.size());
    std::vector<Play> out;
    for (auto& p : all)
        if (p.moves.size() == maxLen) out.push_back(std::move(p));

    if (!r.isDouble() && maxLen == 1) {
        int hi = std::max(r.d1, r.d2);
        bool hiPossible = std::any_of(out.begin(), out.end(),
                                      [&](const Play& p) { return p.moves[0].die == hi; });
        if (hiPossible)
            std::erase_if(out, [&](const Play& p) { return p.moves[0].die != hi; });
    }
    return out;
}

// ---------------- TurnState ----------------
TurnState::TurnState(const Board& start, int side, Roll r)
    : start_(start), current_(start), side_(side), roll_(r) {
    plays_ = legalPlays(start, side, r);
    required_ = plays_.empty() ? 0 : int(plays_[0].moves.size());
}

bool TurnState::prefixMatches(const Play& p) const {
    if (p.moves.size() < played_.size()) return false;
    for (size_t i = 0; i < played_.size(); ++i)
        if (!p.moves[i].sameAs(played_[i])) return false;
    return true;
}

std::vector<int> TurnState::unusedDice() const {
    std::vector<int> d = roll_.isDouble() ? std::vector<int>{roll_.d1, roll_.d1, roll_.d1, roll_.d1}
                                          : std::vector<int>{roll_.d1, roll_.d2};
    for (const Move& m : played_) {
        auto it = std::find(d.begin(), d.end(), int(m.die));
        if (it != d.end()) d.erase(it);
    }
    return d;
}

std::vector<TurnState::Path> TurnState::pathsFrom(int from) const {
    std::vector<Path> paths;
    const size_t k = played_.size();
    for (const Play& p : plays_) {
        if (!prefixMatches(p) || p.moves.size() <= k) continue;
        if (p.moves[k].from != from) continue;
        std::vector<Move> chain;
        for (size_t j = k; j < p.moves.size(); ++j) {
            if (j > k && (p.moves[j].from != chain.back().to || chain.back().to == kOff)) break;
            chain.push_back(p.moves[j]);
            int to = chain.back().to;
            auto it = std::find_if(paths.begin(), paths.end(), [&](const Path& x) { return x.to == to; });
            if (it == paths.end()) paths.push_back({to, chain});
            else if (it->moves.size() > chain.size()) it->moves = chain;
        }
    }
    return paths;
}

bool TurnState::playMove(const Move& m) {
    for (const Play& p : plays_) {
        if (!prefixMatches(p) || p.moves.size() <= played_.size()) continue;
        const Move& cand = p.moves[played_.size()];
        if (cand.sameAs(m)) {
            played_.push_back(cand);
            current_.apply(side_, cand);
            return true;
        }
    }
    return false;
}

bool TurnState::playPath(int from, int to) {
    for (const Path& path : pathsFrom(from)) {
        if (path.to != to) continue;
        for (const Move& m : path.moves)
            if (!playMove(m)) return false;  // cannot happen: path came from a legal play
        return true;
    }
    return false;
}

bool TurnState::undo() {
    if (played_.empty()) return false;
    played_.pop_back();
    current_ = start_;
    for (const Move& m : played_) current_.apply(side_, m);
    return true;
}

void TurnState::reset() {
    played_.clear();
    current_ = start_;
}

WinKind winKind(const Board& b, int winner) {
    int loser = 1 - winner;
    if (b.off(loser) > 0) return WinKind::Single;
    // Backgammon: loser still has a checker on the bar or in the winner's home board
    // (the loser's points 19..24).
    for (int q = 19; q <= 25; ++q)
        if (b.p[loser][q]) return WinKind::Backgammon;
    return WinKind::Gammon;
}

bool forcedPlay(const Board& b, int side, Roll r, Play& out) {
    auto plays = legalPlays(b, side, r);
    if (plays.empty() || plays[0].moves.empty()) return false;
    for (const Play& p : plays)
        if (!(p.result == plays[0].result)) return false;
    out = plays[0];
    return true;
}

}  // namespace bg
