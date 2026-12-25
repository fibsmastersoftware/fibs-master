#include "core/match.h"

#include <sstream>

namespace bg {

const char* sideName(int side) { return side == 0 ? "White" : "Black"; }

static std::string moveText(const Move& m) {
    std::string s = m.from == kBar ? "bar" : std::to_string(m.from);
    s += "/";
    s += m.to == kOff ? "off" : std::to_string(m.to);
    if (m.hit) s += "*";
    return s;
}

Match::Match(int length) : length_(length < 0 ? 0 : length) {
    log.push_back(length_ ? std::to_string(length_) + "-point match" : "Unlimited session");
    log.push_back("Game 1");
}

int Match::matchWinner() const {
    if (length_ == 0) return -1;
    for (int s = 0; s < 2; ++s)
        if (score_[s] >= length_) return s;
    return -1;
}

bool Match::canDouble() const {
    if (phase_ != Phase::PreRoll || crawfordGame_) return false;
    if (cubeOwner_ != -1 && cubeOwner_ != turn_) return false;
    if (cube_ >= 64) return false;
    // In a match there is no point doubling once the cube already wins the match.
    if (length_ && score_[turn_] + cube_ >= length_) return false;
    return true;
}

bool Match::openingRoll(int w, int b) {
    if (phase_ != Phase::Opening || w < 1 || w > 6 || b < 1 || b > 6) return false;
    openingDie_[0] = w;
    openingDie_[1] = b;
    if (w == b) {
        log.push_back("Opening roll " + std::to_string(w) + "-" + std::to_string(b) + ": tie, roll again");
        return false;
    }
    turn_ = w > b ? 0 : 1;
    log.push_back(std::string("Opening roll: White ") + std::to_string(w) + ", Black " +
                  std::to_string(b) + "; " + sideName(turn_) + " starts");
    // Starter plays both opening dice (their own die first).
    Roll r{turn_ == 0 ? w : b, turn_ == 0 ? b : w};
    startTurnWithRoll(r);
    return true;
}

void Match::startTurnWithRoll(Roll r) {
    turnState_ = TurnState(board_, turn_, r);
    phase_ = Phase::Moving;
}

bool Match::roll(Roll r) {
    if (phase_ != Phase::PreRoll || !r.valid()) return false;
    startTurnWithRoll(r);
    return true;
}

bool Match::offerDouble() {
    if (!canDouble()) return false;
    phase_ = Phase::DoubleOffered;
    log.push_back(std::string(sideName(turn_)) + " doubles to " + std::to_string(cube_ * 2));
    return true;
}

bool Match::take() {
    if (phase_ != Phase::DoubleOffered) return false;
    cube_ *= 2;
    cubeOwner_ = 1 - turn_;
    phase_ = Phase::PreRoll;  // doubler now rolls
    log.push_back(std::string(sideName(1 - turn_)) + " takes");
    return true;
}

bool Match::drop() {
    if (phase_ != Phase::DoubleOffered) return false;
    log.push_back(std::string(sideName(1 - turn_)) + " drops");
    finishGame(turn_, WinKind::Single, true, false);
    return true;
}

bool Match::commitTurn() {
    if (phase_ != Phase::Moving || !turnState_.complete()) return false;
    std::string line = std::string(sideName(turn_)) + " " + std::to_string(turnState_.roll().d1) +
                       "-" + std::to_string(turnState_.roll().d2) + ":";
    if (turnState_.played().empty()) line += " (no legal move)";
    for (const Move& m : turnState_.played()) line += " " + moveText(m);
    log.push_back(line);
    board_ = turnState_.board();
    if (board_.off(turn_) == kCheckers) {
        finishGame(turn_, winKind(board_, turn_), false, false);
        return true;
    }
    turn_ = 1 - turn_;
    phase_ = Phase::PreRoll;
    return true;
}

bool Match::resign(int side, WinKind kind) {
    if (phase_ == Phase::GameOver || phase_ == Phase::MatchOver || phase_ == Phase::Opening) return false;
    if (phase_ == Phase::Moving) board_ = turnState_.startBoard();
    log.push_back(std::string(sideName(side)) + " resigns");
    finishGame(1 - side, kind, false, true);
    return true;
}

void Match::finishGame(int winner, WinKind kind, bool dropped, bool resigned) {
    result_ = {winner, int(kind) * cube_, kind, dropped, resigned};
    score_[winner] += result_.points;
    static const char* kindName[] = {"", "single game", "gammon", "backgammon"};
    log.push_back(std::string(sideName(winner)) + " wins " + std::to_string(result_.points) +
                  " point(s)" + (dropped ? "" : std::string(" (") + kindName[int(kind)] + ")") +
                  "  Score: White " + std::to_string(score_[0]) + ", Black " + std::to_string(score_[1]));
    phase_ = matchWinner() >= 0 ? Phase::MatchOver : Phase::GameOver;
    if (phase_ == Phase::MatchOver)
        log.push_back(std::string(sideName(winner)) + " wins the match");
}

bool Match::nextGame() {
    if (phase_ != Phase::GameOver) return false;
    // Crawford rule: the first game after either side reaches match-point is played without the cube.
    crawfordGame_ = false;
    if (length_ && !crawfordDone_ &&
        (score_[0] == length_ - 1 || score_[1] == length_ - 1)) {
        crawfordGame_ = true;
        crawfordDone_ = true;
    }
    board_ = Board::initial();
    cube_ = 1;
    cubeOwner_ = -1;
    openingDie_[0] = openingDie_[1] = 0;
    turnState_ = TurnState();
    result_ = GameResult{};
    ++gameNo_;
    phase_ = Phase::Opening;
    log.push_back("Game " + std::to_string(gameNo_) + (crawfordGame_ ? " (Crawford game)" : ""));
    return true;
}

// ---- persistence (autosave/resume) ----
// A turn in progress is saved with its roll and the moves entered so far, so
// quitting and restarting can never produce a different roll.
std::string Match::serialize() const {
    std::ostringstream o;
    o << "FIBSMASTER-MATCH 1\n";
    o << length_ << ' ' << score_[0] << ' ' << score_[1] << ' ' << crawfordGame_ << ' '
      << crawfordDone_ << ' ' << cube_ << ' ' << cubeOwner_ << ' ' << turn_ << ' ' << gameNo_
      << ' ' << int(phase_) << ' ' << openingDie_[0] << ' ' << openingDie_[1] << '\n';
    o << board_.serialize() << '\n';
    if (phase_ == Phase::Moving) {
        Roll r = turnState_.roll();
        o << r.d1 << ' ' << r.d2 << ' ' << turnState_.played().size();
        for (const Move& m : turnState_.played())
            o << ' ' << int(m.from) << ' ' << int(m.to) << ' ' << int(m.die);
    } else {
        o << "0 0 0";
    }
    o << '\n';
    o << result_.winner << ' ' << result_.points << ' ' << int(result_.kind) << ' ' << result_.dropped
      << ' ' << result_.resigned << '\n';
    o << log.size() << '\n';
    for (const auto& l : log) o << l << '\n';
    return o.str();
}

bool Match::deserialize(const std::string& s) {
    std::istringstream in(s);
    std::string tag; int ver = 0;
    in >> tag >> ver;
    if (tag != "FIBSMASTER-MATCH" || ver != 1) return false;
    Match m(0);
    m.log.clear();
    int phase = 0, cg = 0, cd = 0;
    in >> m.length_ >> m.score_[0] >> m.score_[1] >> cg >> cd >> m.cube_ >> m.cubeOwner_ >> m.turn_ >>
        m.gameNo_ >> phase >> m.openingDie_[0] >> m.openingDie_[1];
    m.crawfordGame_ = cg != 0;
    m.crawfordDone_ = cd != 0;
    if (!in || phase < 0 || phase > int(Phase::MatchOver) || (m.turn_ != 0 && m.turn_ != 1)) return false;
    m.phase_ = Phase(phase);
    std::string line;
    std::getline(in, line);
    std::getline(in, line);
    if (!m.board_.deserialize(line)) return false;
    Roll r; size_t n = 0;
    in >> r.d1 >> r.d2 >> n;
    if (m.phase_ == Phase::Moving) {
        if (!r.valid()) return false;
        m.turnState_ = TurnState(m.board_, m.turn_, r);
        for (size_t i = 0; i < n; ++i) {
            int f, t, d;
            in >> f >> t >> d;
            if (!m.turnState_.playMove(Move{int8_t(f), int8_t(t), int8_t(d), false})) return false;
        }
    }
    int kind = 1, dr = 0, rs = 0;
    in >> m.result_.winner >> m.result_.points >> kind >> dr >> rs;
    m.result_.kind = WinKind(kind);
    m.result_.dropped = dr != 0;
    m.result_.resigned = rs != 0;
    size_t lines = 0;
    in >> lines;
    std::getline(in, line);
    for (size_t i = 0; i < lines && std::getline(in, line); ++i) m.log.push_back(line);
    if (!in && !in.eof()) return false;
    *this = std::move(m);
    return true;
}

}  // namespace bg
