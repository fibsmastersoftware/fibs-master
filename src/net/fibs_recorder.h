#pragma once
// Writes down a FIBS match from what the server sends (see core/match_record.h). No sockets, no UI: the same
// code reads the session logs of matches played before there were records.
#include <string>
#include <vector>

#include "core/match_record.h"
#include "net/clip.h"

namespace bg::fibs {

class Recorder {
public:
    // A match with `opponent` starts or is resumed (or runs already: then the first board tells the rest).
    void start(long long time, const std::string& me, const std::string& opponent);
    void stop() { active_ = false; }
    bool active() const { return active_; }
    const MatchRecord& head() const { return head_; }
    void setAssisted() { head_.assisted = true; }

    // Feed every line and board of our own match. True when there is something new to save.
    bool text(const std::string& line);
    bool board(const BoardState& bs);
    std::string record() const;  // the file: "" while nothing was played

private:
    MatchRecord head_;
    std::vector<std::string> log_;
    bool active_ = false, open_ = false, over_ = false;
    int games_ = 0, score_[2] = {0, 0};
    Board cur_;
    int cube_ = 1, owner_ = -1;
    int side_ = -1;  // whose roll is still to be played, -1 none
    Roll roll_{};

    void add(int side, const std::string& s);
    void openGame();
    void rolled(int side, Roll r);
    bool played(const Board& after);  // the pending roll led to `after`
    void commit(const Play& p);
    int who(const std::string& name) const { return name == "You" ? 0 : name == head_.names[1] ? 1 : -1; }
};

// All matches in a session log, for the account `me` (the text of one file; `day` = midnight of its date, local time).
std::vector<std::string> recordsFromLog(const std::string& log, const std::string& me, long long day);

}  // namespace bg::fibs
