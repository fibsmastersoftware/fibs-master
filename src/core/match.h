#pragma once
// Match state machine: opening roll, rolling, doubling cube, Crawford rule, scoring.
// The Match never generates dice itself: dice values are handed in by the caller
// (system RNG or physical dice), so game logic cannot influence the dice.
#include <string>
#include <vector>

#include "core/rules.h"

namespace bg {

enum class Phase {
    Opening,        // each side rolls one die; higher starts with both dice
    PreRoll,        // side on turn may double or roll
    DoubleOffered,  // opponent of `turn` must take or drop
    Moving,         // side on turn enters moves
    GameOver,       // game finished; call nextGame()
    MatchOver
};

struct GameResult {
    int winner = -1;
    int points = 0;
    WinKind kind = WinKind::Single;
    bool dropped = false;
    bool resigned = false;
};

class Match {
public:
    explicit Match(int length = 5);  // length 0 = unlimited session (money-style)

    // --- queries ---
    int length() const { return length_; }
    int score(int side) const { return score_[side]; }
    int cube() const { return cube_; }
    int cubeOwner() const { return cubeOwner_; }  // -1 = centered
    bool crawfordGame() const { return crawfordGame_; }
    int turn() const { return turn_; }
    Phase phase() const { return phase_; }
    int gameNumber() const { return gameNo_; }
    const Board& board() const { return phase_ == Phase::Moving ? turnState_.board() : board_; }
    const TurnState& turnState() const { return turnState_; }
    const GameResult& lastResult() const { return result_; }
    int openingDie(int side) const { return openingDie_[side]; }
    int matchWinner() const;
    bool canDouble() const;

    // --- actions (return false if not allowed in the current phase) ---
    // Opening: returns true when a starter was decided (dice differ). On a tie,
    // phase stays Opening and the caller rolls again.
    bool openingRoll(int whiteDie, int blackDie);
    bool roll(Roll r);
    bool offerDouble();
    bool take();
    bool drop();
    bool commitTurn();     // after all required dice are played
    bool resign(int side, WinKind kind);
    bool nextGame();

    TurnState& turnStateMut() { return turnState_; }

    std::string serialize() const;
    bool deserialize(const std::string& s);

    std::vector<std::string> log;  // human-readable history

private:
    void finishGame(int winner, WinKind kind, bool dropped, bool resigned);
    void startTurnWithRoll(Roll r);

    int length_ = 5;
    int score_[2] = {0, 0};
    bool crawfordGame_ = false;
    bool crawfordDone_ = false;
    int cube_ = 1;
    int cubeOwner_ = -1;
    int turn_ = 0;
    int gameNo_ = 1;
    int openingDie_[2] = {0, 0};
    Phase phase_ = Phase::Opening;
    Board board_ = Board::initial();
    TurnState turnState_;
    GameResult result_;
};

const char* sideName(int side);

}  // namespace bg
