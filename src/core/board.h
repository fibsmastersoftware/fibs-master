#pragma once
// Board representation.
// Each side sees the board from its own perspective: points 1..24, where 1..6 is its
// home board and it moves from 24 toward 1. Index 25 = bar, index 0 = borne off.
// Side A's point q is side B's point 25-q.
#include <array>
#include <cstdint>
#include <string>

namespace bg {

constexpr int kBar = 25;
constexpr int kOff = 0;
constexpr int kCheckers = 15;

struct Move {
    int8_t from = 0;  // 25 = bar, 1..24
    int8_t to = 0;    // 0 = off, 1..24
    int8_t die = 0;
    bool hit = false;
    bool sameAs(const Move& o) const { return from == o.from && to == o.to && die == o.die; }
};

struct Board {
    std::array<std::array<int8_t, 26>, 2> p{};  // [side][index]

    static Board initial();
    static Board empty() { return Board{}; }

    int off(int side) const { return p[side][kOff]; }
    int bar(int side) const { return p[side][kBar]; }
    int pipCount(int side) const;
    bool allHome(int side) const;   // nothing on bar or points 7..24
    int onBoard(int side) const;    // checkers on points + bar
    void apply(int side, const Move& m);
    bool valid() const;             // 15 checkers each, no shared points
    bool operator==(const Board& o) const { return p == o.p; }

    std::string serialize() const;
    bool deserialize(const std::string& s);
};

}  // namespace bg
