#pragma once
// Legal-move generation, including the standard rules:
//  * checkers on the bar must enter first
//  * you must use as many dice as possible
//  * if only one die can be used, you must use the higher one when possible
//  * bearing off only with all checkers home; a higher die may bear off the
//    rearmost checker only when no checker sits on a higher point
#include <vector>

#include "core/board.h"
#include "core/dice.h"

namespace bg {

struct Play {
    std::vector<Move> moves;
    Board result;
};

void singleMoves(const Board& b, int side, int die, std::vector<Move>& out);
// All legal complete plays (every ordering is kept, which the UI needs for
// step-by-step entry), those that start with the higher die first: so a suggestion does too, where that is legal. If nothing can be played, returns one empty play.
std::vector<Play> legalPlays(const Board& b, int side, Roll r);
// True when the roll allows exactly one play (every legal sequence ends in the same
// position) and that play moves at least one checker. `out` gets that play.
bool forcedPlay(const Board& b, int side, Roll r, Play& out);

// Tracks a turn while the player enters moves one checker at a time.
class TurnState {
public:
    TurnState() = default;
    TurnState(const Board& start, int side, Roll r);

    int side() const { return side_; }
    Roll roll() const { return roll_; }
    const Board& board() const { return current_; }
    const Board& startBoard() const { return start_; }
    const std::vector<Move>& played() const { return played_; }
    int required() const { return required_; }          // dice that must be used
    bool complete() const { return int(played_.size()) == required_; }
    bool noMoves() const { return required_ == 0; }
    std::vector<int> unusedDice() const;

    // Destinations reachable by the checker on `from` (25 = bar) this turn,
    // either in one step or by moving the same checker several steps.
    struct Path { int to; std::vector<Move> moves; };
    std::vector<Path> pathsFrom(int from) const;
    bool playPath(int from, int to);
    bool playMove(const Move& m);
    bool undo();
    void reset();

private:
    Board start_, current_;
    int side_ = 0;
    Roll roll_{};
    std::vector<Play> plays_;
    std::vector<Move> played_;
    int required_ = 0;
    bool prefixMatches(const Play& p) const;
};

enum class WinKind { Single = 1, Gammon = 2, Backgammon = 3 };
// Assumes `winner` has borne off all checkers.
WinKind winKind(const Board& b, int winner);

}  // namespace bg
