#include "core/board.h"

#include <sstream>

namespace bg {

Board Board::initial() {
    Board b;
    for (int s = 0; s < 2; ++s) {
        b.p[s][24] = 2;
        b.p[s][13] = 5;
        b.p[s][8] = 3;
        b.p[s][6] = 5;
    }
    return b;
}

int Board::pipCount(int side) const {
    int n = 0;
    for (int i = 1; i <= 25; ++i) n += p[side][i] * i;
    return n;
}

bool Board::allHome(int side) const {
    for (int i = 7; i <= 25; ++i)
        if (p[side][i]) return false;
    return true;
}

int Board::onBoard(int side) const {
    int n = 0;
    for (int i = 1; i <= 25; ++i) n += p[side][i];
    return n;
}

void Board::apply(int side, const Move& m) {
    p[side][m.from]--;
    p[side][m.to]++;
    if (m.hit) {
        p[1 - side][25 - m.to]--;
        p[1 - side][kBar]++;
    }
}

bool Board::valid() const {
    for (int s = 0; s < 2; ++s) {
        int n = 0;
        for (int i = 0; i <= 25; ++i) {
            if (p[s][i] < 0) return false;
            n += p[s][i];
        }
        if (n != kCheckers) return false;
    }
    for (int q = 1; q <= 24; ++q)
        if (p[0][q] && p[1][25 - q]) return false;
    return true;
}

std::string Board::serialize() const {
    std::ostringstream o;
    for (int s = 0; s < 2; ++s)
        for (int i = 0; i <= 25; ++i) o << int(p[s][i]) << (i == 25 && s == 1 ? "" : " ");
    return o.str();
}

bool Board::deserialize(const std::string& str) {
    std::istringstream in(str);
    Board b;
    for (int s = 0; s < 2; ++s)
        for (int i = 0; i <= 25; ++i) {
            int v;
            if (!(in >> v)) return false;
            b.p[s][i] = static_cast<int8_t>(v);
        }
    if (!b.valid()) return false;
    *this = b;
    return true;
}

}  // namespace bg
