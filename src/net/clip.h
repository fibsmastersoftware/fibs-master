#pragma once
// FIBS CLIP protocol parsing (http://www.fibs.com/fibs_interface.html).
// Pure functions: no sockets, no UI, so everything here is unit-tested.
#include <string>
#include <vector>

#include "core/board.h"

namespace bg::fibs {

// "board:" line, board style 3. Online dice are rolled by the FIBS server.
struct BoardState {
    std::string player, opponent;  // player is "You" when it's our own game
    int matchLength = 0;           // 9999 = unlimited
    int score[2] = {0, 0};         // [player, opponent]
    int pts[26] = {};              // absolute points; >0 = O checkers, <0 = X checkers
    int turn = 0;                  // 1 = O to move, -1 = X, 0 = game over
    int myDice[2] = {0, 0}, oppDice[2] = {0, 0};
    int cube = 1;
    bool mayDouble[2] = {false, false};
    bool wasDoubled = false;
    int colour = 1;      // 1 = player is O, -1 = X
    int direction = -1;  // -1 = player moves 24 -> 1
    int off[2] = {0, 0}, onBar[2] = {0, 0};
    int canMove = 0;     // pieces the player may move this turn
    int redoubles = 0;

    bool isOwnGame() const { return player == "You"; }
    bool myTurn() const { return turn != 0 && turn == colour; }
    bool unlimited() const { return matchLength >= 9999; }
    int myPoint(int abs) const { return direction == -1 ? abs : 25 - abs; }
    int absPoint(int mine) const { return direction == -1 ? mine : 25 - mine; }
    // Board in our engine's format: side 0 = player, side 1 = opponent.
    Board toBoard() const;
};

bool parseBoard(const std::string& line, BoardState& out);

// FIBS sometimes glues an asynchronous message onto the end of a board line or onto
// "... The cube shows N." Split such lines into separate messages.
std::vector<std::string> splitGlued(const std::string& line);

// "move 24-18 13-11" in FIBS absolute numbering ("bar", "off").
std::string moveCommand(const BoardState& bs, const std::vector<Move>& moves);

// Leading CLIP message code (1..19) or 0 if the line isn't a CLIP message.
int clipCode(const std::string& line);

struct WhoInfo {  // "5 name opponent watching ready away rating experience idle login host client email"
    std::string name, opponent, watching, client;
    bool ready = false, away = false;
    double rating = 0;
    int experience = 0, idle = 0;
    long long login = 0;  // seconds since 1970
    std::string host;
};
bool parseWho(const std::string& line, WhoInfo& w);

struct OwnInfo {  // "2 name allowpip autoboard autodouble automove away bell crawford double experience greedy moreboards moves notify rating ratings ready redoubles report silent timezone"
    std::string name;
    bool autoboard = false, autodouble = false, automove = false, dbl = true, greedy = false, ready = false, silent = false;
    int experience = 0;
    double rating = 0;
};
bool parseOwnInfo(const std::string& line, OwnInfo& o);

std::vector<std::string> splitWords(const std::string& s);

}  // namespace bg::fibs
