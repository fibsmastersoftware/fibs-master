#pragma once
// What the scenes of the boards are drawn with.
#include <d2d1.h>

#include <cmath>

inline constexpr float kPi = 3.14159265f;
inline D2D1_POINT_2F pt(float x, float y) { return D2D1::Point2F(x, y); }

struct Dice {  // a small repeatable generator
    unsigned s;
    float operator()() {  // 0..1
        s = s * 1664525u + 1013904223u;
        return float((s >> 8) & 0xFFFF) / 65535.f;
    }
    float in(float a, float b) { return a + (b - a) * (*this)(); }
};

// a smooth hilly line: a few waves on top of each other, -1..1
inline float hills(float x, float seed) {
    return 0.55f * std::sin(x * 2.1f + seed) + 0.3f * std::sin(x * 4.7f + seed * 2.3f) + 0.15f * std::sin(x * 10.3f + seed * 3.7f);
}
inline unsigned blend(unsigned a, unsigned b, float t) {
    unsigned out = 0;
    for (int s : {16, 8, 0}) out |= unsigned(float((a >> s) & 255) * (1 - t) + float((b >> s) & 255) * t + 0.5f) << s;
    return out;
}
