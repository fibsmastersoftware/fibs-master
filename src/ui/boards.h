#pragma once
// The boards a player can choose from: colours, and the style they are drawn in.
#include <d2d1.h>

#include <initializer_list>
#include <string>

inline D2D1_COLOR_F rgb(unsigned v, float a = 1.0f) {
    return D2D1::ColorF(((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f, a);
}

enum class BoardArt { Classic, Plain, Wood, Ink, Deco, Pixel, Neon, OldMac, OldWin, Terminal, Scene };

struct BoardLook {
    const wchar_t* name;
    BoardArt art;
    unsigned frame, felt, pointA, pointB, light, dark;
    float solidA = 1, solidB = 1;  // points: 1 solid, less lets the background through
    int scene = 0;                 // BoardArt::Scene: App::drawScene
    int picture = 0;               // ... or the player's picture with this number instead
    float px = 0.5f, py = 0.5f, zoom = 1;  // its place: the middle (0..1) and how far it is zoomed in
    float dim = 0;                 // how much of the board colour lies over the background
    bool operator==(const BoardLook&) const = default;
};

constexpr int kOldOwnBoard = 11;  // not shown: once the one board of the player's own (settings keep these numbers)
constexpr int kOwnBoard = 100;    // + n: the player's boards (App::ownBoards_)
constexpr int kExoticBoards = 22;  // the first of them
constexpr int kBoards = 34;
inline const BoardLook kBoardLooks[kBoards] = {
    {L"Classic", BoardArt::Classic, 0x5A3B22, 0x2F6B45, 0xD9C7A0, 0x8C3B2E, 0xF4F1EA, 0x1E1E1E},
    {L"Walnut Club", BoardArt::Plain, 0x5B3318, 0xC9A06A, 0x8A5A30, 0xEFE0C0, 0xF6EEDB, 0x2A1C14},
    {L"Tournament Felt", BoardArt::Plain, 0x2B2B2B, 0x1F6B4A, 0xEFE6CF, 0x8C2F39, 0xFBF7EA, 0xA8323E},
    {L"Midnight", BoardArt::Plain, 0x0B1020, 0x141C33, 0x1FA3A3, 0x2C3A63, 0xE8F1FF, 0xF28C38},
    {L"Coastal", BoardArt::Plain, 0xE9DCC3, 0xF7EFDF, 0x4D9BBD, 0xD9B98A, 0xFFFFFF, 0x1F4E6B},
    {L"Rosewood & Brass", BoardArt::Plain, 0x3D0F14, 0x5E1A20, 0xC99A3F, 0x8A2F35, 0xF3E3B5, 0x1B1113},
    {L"Handcrafted Wood", BoardArt::Wood, 0x4A2915, 0xB88850, 0x6B391C, 0xEBD3A4, 0xF0DCB0, 0x4A2316},
    {L"Ink Sketch", BoardArt::Ink, 0xE2CFA6, 0xEAD9B5, 0xEAD9B5, 0xEAD9B5, 0xF6EBD0, 0x33271D},
    {L"Art Deco", BoardArt::Deco, 0x0C0C0E, 0x123A3A, 0xD4AF5A, 0x0D2A2B, 0xF3EAD3, 0x7A1F35},
    {L"Pixel Arcade", BoardArt::Pixel, 0x0F0A22, 0x1B1433, 0xFF5D8F, 0x37D0B4, 0xFFF1CF, 0xF08A24},
    {L"Neon", BoardArt::Neon, 0x05050A, 0x0A0A14, 0xFF3FA4, 0x22D3EE, 0xB6FF3C, 0xFF8A1F},
    {L"Make your own", BoardArt::Plain, 0x5A3B22, 0x2F6B45, 0xD9C7A0, 0x8C3B2E, 0xF4F1EA, 0x1E1E1E},
    // in the spirit of the FIBS programs of the nineties
    {L"Old Mac", BoardArt::OldMac, 0x000000, 0x0E2A14, 0xE8E8E8, 0xA81414, 0xFFFFFF, 0xE01B1B},
    {L"Grey Desktop", BoardArt::OldWin, 0x000000, 0xC0C0C0, 0x800000, 0x000000, 0xFFFBF0, 0xB01818},
    {L"Green Terminal", BoardArt::Terminal, 0x020602, 0x020602, 0x1F8A3B, 0x1F8A3B, 0xB6FFC4, 0x35D45F},
    {L"Amber Terminal", BoardArt::Terminal, 0x080400, 0x080400, 0x9A5E00, 0x9A5E00, 0xFFE0A0, 0xFFA000},
    // one scene behind the whole playing area (felt: its main colour)
    {L"Nebula", BoardArt::Scene, 0x0C0920, 0x140A30, 0xBFE3FF, 0x7A4FD0, 0xF2F4FF, 0xE2702E, 0.42f, 0.50f, 0},
    {L"Under the Sea", BoardArt::Scene, 0x07344F, 0x0E6E98, 0xE9FBFF, 0x04304A, 0xFFFAF0, 0xD9482B, 0.45f, 0.55f, 1},
    {L"Northern Lights", BoardArt::Scene, 0x0A1626, 0x0A2342, 0xDFF6FF, 0x0B2338, 0xF6FCFF, 0xA8283C, 0.45f, 0.60f, 2},
    {L"City at Night", BoardArt::Scene, 0x120D1F, 0x4A1F5C, 0xFFD48A, 0x1A1030, 0xFFF4DC, 0xC22E5A, 0.50f, 0.65f, 3},
    {L"Desert Sunset", BoardArt::Scene, 0x4A1F1A, 0xD9574F, 0xFFF0CF, 0x7C2A24, 0xFFF6E2, 0x3B1D2C, 0.50f, 0.55f, 4},
    {L"Zen Garden", BoardArt::Scene, 0x4B3A2C, 0xD8CBAF, 0xFFFFFF, 0x7D8F72, 0xFFFDF6, 0x33404A, 0.60f, 0.60f, 5},
    {L"Riad Tiles", BoardArt::Scene, 0x4A2B1A, 0x1E7F78, 0xFFF7E4, 0x3A1410, 0xFFFBF0, 0x7A1F1A, 0.72f, 0.72f, 6},
    {L"Great Wave", BoardArt::Scene, 0x1B2E47, 0xE9DDBE, 0x12325A, 0xC8402F, 0xFFFDF4, 0x1C2A3E, 0.55f, 0.58f, 7},
    {L"Volcano", BoardArt::Scene, 0x1C0C0E, 0x5A1814, 0xFFC27A, 0x14060A, 0xFFE9C8, 0x4A5663, 0.46f, 0.66f, 8},
    {L"Stained Glass", BoardArt::Scene, 0x1A1712, 0x1C3FAA, 0xFFFFFF, 0x120E14, 0xFFFFFF, 0x8E1230, 0.62f, 0.66f, 9},
    {L"Persian Carpet", BoardArt::Scene, 0x2E1410, 0x7E1620, 0xF3E2B8, 0x141D42, 0xFBF1DA, 0x2C4F7C, 0.68f, 0.72f, 10},
    {L"On the Nile", BoardArt::Scene, 0x4A2A14, 0xE6C98E, 0x1F5A6E, 0xB4482A, 0xFFF8E4, 0x3A1C10, 0.56f, 0.60f, 11},
    {L"Koi Pond", BoardArt::Scene, 0x0C2A2C, 0x0B4A54, 0xE4FFF6, 0x04242C, 0xFFF9EC, 0x7A1E3A, 0.44f, 0.60f, 12},
    {L"Crystal Cave", BoardArt::Scene, 0x120A28, 0x24104A, 0xD9C8FF, 0x0A0520, 0xF6F0FF, 0x0E8A98, 0.46f, 0.62f, 13},
    {L"Glowing Forest", BoardArt::Scene, 0x06181A, 0x0C3A44, 0xBFF5E4, 0x02100F, 0xF2FFF8, 0xA8447E, 0.40f, 0.62f, 14},
    {L"Lantern Night", BoardArt::Scene, 0x140E2C, 0x1E2458, 0xFFD9A0, 0x0E0A26, 0xFFF4DE, 0xB8323E, 0.44f, 0.60f, 15},
    {L"Clockwork", BoardArt::Scene, 0x231810, 0x3A2E24, 0xF0D9A0, 0x15100C, 0xF7E9C8, 0x34505E, 0.60f, 0.70f, 16},
    {L"Peacock", BoardArt::Scene, 0x06222A, 0x0E7A5E, 0xF4E6B0, 0x061430, 0xFFF9E6, 0x5A1F6E, 0.62f, 0.68f, 17},
};
// The colours a player can change on a board of their own, in this order.
inline const wchar_t* const kBoardParts[6] = {L"Frame", L"Board", L"Points 1", L"Points 2", L"Your checkers", L"Their checkers"};
inline unsigned& boardColour(BoardLook& l, int part) {
    unsigned* c[6] = {&l.frame, &l.felt, &l.pointA, &l.pointB, &l.light, &l.dark};
    return *c[part];
}

inline float luminance(unsigned c) {
    return (0.299f * ((c >> 16) & 255) + 0.587f * ((c >> 8) & 255) + 0.114f * (c & 255)) / 255.f;
}
// c moved towards white (t > 0) or black (t < 0)
inline unsigned shade(unsigned c, float t) {
    unsigned out = 0;
    for (int s : {16, 8, 0}) {
        float v = float((c >> s) & 255);
        v = t > 0 ? v + (255 - v) * t : v * (1 + t);
        out |= unsigned(v + 0.5f) << s;
    }
    return out;
}

struct OwnBoard {
    std::wstring name;
    BoardLook look = kBoardLooks[kOldOwnBoard];
};
