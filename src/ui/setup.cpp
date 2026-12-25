// Setting up a position and asking the engine about it. The engine has no say while a match of ours is being played
// on FIBS or while watching one: the position can be built then, the answer has to wait.
#include <windows.h>

#include <algorithm>
#include <fstream>
#include <sstream>

#include "core/gnubg_engine.h"
#include "ui/app.h"
#include "ui/boards.h"

using namespace bg;

static const D2D1_COLOR_F kText = rgb(0xECECEC), kDim = rgb(0x9A9A9A), kPanel = rgb(0x383A40), kAmber = rgb(0xFFD54A);
static std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

void App::openSetup() {
    if (!setup_.loaded) {
        setup_.loaded = true;
        setup_.p.board = Board::initial();
        std::ifstream f(dataDir_ / L"position.txt");
        std::string board, rest;
        Position p;
        if (std::getline(f, board) && p.board.deserialize(board) &&
            f >> p.side >> p.roll.d1 >> p.roll.d2 >> p.length >> p.score[0] >> p.score[1] >> p.cube >> p.owner >> p.crawford && p.board.valid() && p.side >= 0 && p.side <= 1 &&
            (p.roll.valid() || (!p.roll.d1 && !p.roll.d2)) && p.length >= 0 && p.length <= 25 && p.score[0] >= 0 && p.score[1] >= 0 && p.cube >= 1 && p.cube <= 64 && p.owner >= -1 && p.owner <= 1)
            setup_.p = p;
        fixSetup();
    }
    setup_.note.clear();
    setup_.asked = false;
    overlay_ = OvSetup;
    selected_ = -1;
    haveShown_ = false;
}

void App::closeSetup() {
    const Position& p = setup_.p;
    std::ostringstream s;
    s << p.board.serialize() << "\n" << p.side << ' ' << p.roll.d1 << ' ' << p.roll.d2 << ' ' << p.length << ' ' << p.score[0] << ' ' << p.score[1] << ' ' << p.cube << ' ' << p.owner << ' ' << p.crawford << "\n";
    if (positionProblem(p) != "Choose the second die too.") saveWhole(dataDir_ / L"position.txt", s.str());
    overlay_ = OvNone;
    haveShown_ = false;
}

// Keeps score, cube and Crawford game together; the last answer no longer holds.
void App::fixSetup() {
    Position& p = setup_.p;
    for (int& s : p.score) s = p.length ? std::clamp(s, 0, p.length - 1) : 0;
    if (p.cube == 1) p.owner = -1;
    else if (p.owner < 0) p.owner = 0;
    const bool can = p.length > 1 && (p.score[0] == p.length - 1) != (p.score[1] == p.length - 1);
    if (!can) p.crawford = false;
    if (p.crawford) { p.cube = 1; p.owner = -1; }
    setup_.asked = false;
    setup_.note.clear();
    haveShown_ = false;
}

// The position of the step on the replay page.
void App::setupFromReplay() {
    const RecStep* s = replayStep();
    if (replay_.open) { replay_.note = L"This match can still be resumed on FIBS."; return; }
    if (!s) return;
    const RecGame& g = replay_.m.games[replay_.game];
    openSetup();
    Position& p = setup_.p;
    p.board = s->before;
    p.side = s->kind == RecStep::Take || s->kind == RecStep::Drop ? 1 - s->side : s->side;
    p.roll = s->kind == RecStep::Play ? s->roll : Roll{0, 0};
    p.length = replay_.m.length;
    for (int i : {0, 1}) p.score[i] = g.score[i];
    p.cube = s->cube;
    p.owner = s->owner;
    p.crawford = g.crawford;
    fixSetup();
}

void App::askSetup() {
    if (watch_.on) { setup_.note = L"The engine waits while you are watching a match. Stop watching first (W, then Esc)."; return; }
    if (engineRests()) { setup_.note = L"The engine waits until your FIBS match is over."; return; }
    if (!gnubg::ready()) { setup_.note = L"The engine is loading. Try again in a moment."; return; }
    setup_.note = wide(positionProblem(setup_.p));
    if (!setup_.note.empty()) return;
    setup_.advice = advise(setup_.p);
    setup_.asked = true;
    setup_.deeper = depth() > 2 && second_.works();  // (deepStep)
    setup_.plies = 2;
    setup_.shown = 0;
}

// ------------------------------------------------------------------ mouse: click adds, right-click removes, drag moves
void App::setupPress(float x, float y) {
    const Hit h = hitTest(x, y);
    if (h.kind == Hit::Button) {
        for (const Button& b : buttons_)
            if (b.id == h.button && b.enabled) { setupButton(b.id); break; }
        return;
    }
    if (h.kind == Hit::None) return;
    const bool top = y < by_ + bh_ / 2;
    Drag d;
    d.start = d.at = D2D1::Point2F(x, y);
    d.side = setup_.place;
    if (h.kind == Hit::Bar) d.side = top ? 0 : 1;
    else if (h.kind == Hit::Tray) d.side = top ? 1 : 0;
    else
        for (int s : {0, 1})
            if (setup_.p.board.p[s][toDisplay(s, h.p0)] > 0) d.side = s;
    d.from = hitPoint(h, d.side);
    d.empty = setup_.p.board.p[d.side][d.from] == 0;  // nothing to drag, but a click adds one
    drag_ = d;
    SetCapture(hwnd_);
}

void App::setupMove(int side, int from, int to) {
    Board& b = setup_.p.board;
    if (from == to) return;
    if (to != kBar && to != kOff && b.p[1 - side][25 - to] > 0) { setup_.note = L"That point is taken. A right-click removes a checker."; return; }
    if (!b.p[side][from]) {
        setup_.note = side == 0 ? L"All 15 White checkers are on the board. Drag one, or right-click to remove one." : L"All 15 Black checkers are on the board. Drag one, or right-click to remove one.";
        return;
    }
    --b.p[side][from];
    ++b.p[side][to];
    fixSetup();
    play(Sound::Checker);
}

void App::setupDrop(const Drag& d, bool released) {
    selected_ = -1;
    if (!released || overlay_ != OvSetup) return;
    if (!d.moved) {  // a click: one more checker of the chosen colour (the bar: of that half's colour)
        const int side = d.from == kBar ? d.side : setup_.place, at = d.from == kBar || d.from == kOff ? d.from : d.side == side ? d.from : 25 - d.from;
        if (at != kOff) setupMove(side, kOff, at);
        return;
    }
    if (d.empty) return;
    const int to = hitPoint(hitTest(d.at.x, d.at.y), d.side);
    if (to >= 0) setupMove(d.side, d.from, to);
}

void App::setupRemove(float x, float y) {
    const Hit h = hitTest(x, y);
    if (h.kind != Hit::Point && h.kind != Hit::Bar) return;
    for (int s : {0, 1}) {
        if (h.kind == Hit::Bar && s != (y < by_ + bh_ / 2 ? 0 : 1)) continue;
        const int at = hitPoint(h, s);
        if (setup_.p.board.p[s][at] > 0) { setupMove(s, at, kOff); return; }
    }
}

// ------------------------------------------------------------------ buttons and keys
void App::setupButtons(std::vector<Button>& out) {
    const Position& p = setup_.p;
    const float x = panel_.left + 14, r = panel_.right - 14, c = x + 58;
    auto rowY = [&](int i) { return panel_.top + 74 + 31 * i; };
    auto chip = [&](int id, float at, int row, float w, const std::wstring& t, bool on = false, bool enabled = true) {
        out.push_back({id, D2D1::RectF(at, rowY(row), at + w, rowY(row) + 26), t, enabled, BtnStyle::Chip, on});
    };
    for (int s : {0, 1}) {
        const wchar_t* name = s ? L"Black" : L"White";
        chip(BTN_SU_PLACE + s, c + s * 78, 0, 72, name, setup_.place == s);
        chip(BTN_SU_SIDE + s, c + s * 78, 1, 72, name, p.side == s);
    }
    const float dw = (r - c - 52) / 6;
    for (int d = 1; d <= 6; ++d) chip(BTN_SU_DIE + d, c + (d - 1) * dw, 2, dw - 3, std::to_wstring(d), p.roll.d1 == d || p.roll.d2 == d);
    chip(BTN_SU_DIE, r - 50, 2, 50, L"None", !p.roll.d1);
    chip(BTN_SU_LENGTH, c, 3, 24, L"\u2212", false, p.length > 0);
    chip(BTN_SU_LENGTH + 1, c + 78, 3, 24, L"+", false, p.length < 25);
    const bool crawford = p.length > 1 && (p.score[0] == p.length - 1) != (p.score[1] == p.length - 1);
    chip(BTN_SU_CRAWFORD, c + 108, 3, r - c - 108, L"Crawford", p.crawford, crawford);
    for (int s : {0, 1}) {
        const float at = c + s * 92 + 14;
        chip(BTN_SU_SCORE + s * 2, at, 4, 22, L"\u2212", false, p.score[s] > 0);
        chip(BTN_SU_SCORE + s * 2 + 1, at + 46, 4, 22, L"+", false, p.score[s] + 1 < p.length);
    }
    chip(BTN_SU_CUBE, c, 5, 24, L"\u2212", false, p.cube > 1);
    chip(BTN_SU_CUBE + 1, c + 60, 5, 24, L"+", false, p.cube < 64 && !p.crawford);
    chip(BTN_SU_OWNER, c + 92, 5, r - c - 92, p.owner < 0 ? L"Centered" : p.owner ? L"Black's" : L"White's", false, p.cube > 1);
    const float w = (r - x - 18) / 4;
    const wchar_t* make[] = {L"Start", L"Clear", L"Swap", L"Game"};
    for (int i = 0; i < 4; ++i) chip(BTN_SU_START + i, x + i * (w + 6), 6, w, make[i]);
    const float y = rowY(7) + 4;
    out.push_back({BTN_SU_ASK, D2D1::RectF(x, y, r, y + 36), p.roll.d1 ? L"Best play (Enter)" : L"Double or not? (Enter)", true, BtnStyle::Overlay});
    if (setup_.asked)
        for (size_t i = 0; i < setup_.advice.plays.size(); ++i)
            out.push_back({BTN_SU_PLAY + int(i), D2D1::RectF(x - 6, y + 44 + i * 22, r + 6, y + 65 + i * 22), L"", true, BtnStyle::Hidden});
    out.push_back({BTN_SU_CLOSE, D2D1::RectF(x, panel_.bottom - 48, r, panel_.bottom - 12), L"Close (Esc)", true, BtnStyle::Overlay});
}

bool App::setupButton(int id) {
    Position& p = setup_.p;
    if (id == BTN_SU_ASK) { askSetup(); return true; }
    if (id == BTN_SU_CLOSE) { closeSetup(); return true; }
    if (id >= BTN_SU_PLAY && id < BTN_SU_PLAY + 5) { setup_.shown = id - BTN_SU_PLAY; return true; }
    std::wstring note;
    if (id == BTN_SU_PLACE || id == BTN_SU_PLACE + 1) { setup_.place = id - BTN_SU_PLACE; return true; }
    else if (id == BTN_SU_SIDE || id == BTN_SU_SIDE + 1) p.side = id - BTN_SU_SIDE;
    else if (id >= BTN_SU_DIE && id <= BTN_SU_DIE + 6) {
        const int d = id - BTN_SU_DIE;
        if (!d) p.roll = Roll{0, 0};
        else if (p.roll.d1 && !p.roll.d2) p.roll.d2 = d;
        else {
            p.roll = Roll{d, 0};
            note = L"Now the second die.";
        }
    }
    else if (id == BTN_SU_LENGTH) p.length = p.length <= 1 ? 0 : p.length - 2;
    else if (id == BTN_SU_LENGTH + 1) p.length = p.length ? p.length + 2 : 1;
    else if (id >= BTN_SU_SCORE && id < BTN_SU_SCORE + 4) p.score[(id - BTN_SU_SCORE) / 2] += (id - BTN_SU_SCORE) % 2 ? 1 : -1;
    else if (id == BTN_SU_CUBE) p.cube /= 2;
    else if (id == BTN_SU_CUBE + 1) p.cube *= 2;
    else if (id == BTN_SU_OWNER) p.owner = 1 - p.owner;
    else if (id == BTN_SU_CRAWFORD) p.crawford = !p.crawford;
    else if (id == BTN_SU_START) p.board = Board::initial();
    else if (id == BTN_SU_START + 1) {
        p.board = Board::empty();
        for (int s : {0, 1}) p.board.p[s][kOff] = kCheckers;
    } else if (id == BTN_SU_START + 2) {
        std::swap(p.board.p[0], p.board.p[1]);
        std::swap(p.score[0], p.score[1]);
        p.side = 1 - p.side;
        if (p.owner >= 0) p.owner = 1 - p.owner;
    } else if (id == BTN_SU_START + 3) {  // the local game
        const bool moving = match_.phase() == Phase::Moving;
        p.board = match_.board();
        p.side = match_.turn();
        p.roll = moving ? match_.turnState().roll() : Roll{0, 0};
        p.length = std::min(match_.length(), 25);
        for (int s : {0, 1}) p.score[s] = match_.score(s);
        p.cube = match_.cube();
        p.owner = match_.cubeOwner();
        p.crawford = match_.crawfordGame();
        note = L"From your local game.";
    } else return false;
    fixSetup();
    setup_.note = note;
    return true;
}

void App::setupKey(WPARAM vk) {
    if (vk == VK_ESCAPE || vk == 'E') closeSetup();
    else if (vk == VK_RETURN || vk == VK_SPACE) askSetup();
    else if (vk >= '1' && vk <= '6') setupButton(BTN_SU_DIE + int(vk - '0'));
    else if (vk == '0' || vk == VK_BACK) setupButton(BTN_SU_DIE);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ------------------------------------------------------------------ drawing
void App::setupView(View& v) {
    const Position& p = setup_.p;
    v.board = p.board;
    v.labelSide = p.side;
    v.names[0] = L"White";
    v.names[1] = L"Black";
    if (p.roll.d1) {
        v.dice = p.roll.isDouble() ? std::vector<int>(4, p.roll.d1) : p.roll.d2 ? std::vector<int>{p.roll.d1, p.roll.d2} : std::vector<int>{p.roll.d1};
        v.used.assign(v.dice.size(), false);
        v.diceSide = p.side;
    }
    if (setup_.asked && setup_.shown < int(setup_.advice.plays.size())) {
        v.hint = setup_.advice.plays[setup_.shown].moves;
        v.hintSide = p.side;
    }
}

void App::drawSetupPanel() {
    fillRect(panel_, kPanel);
    const Position& p = setup_.p;
    const float x = panel_.left + 14, r = panel_.right - 14, c = x + 58;
    text(L"Set up a position", D2D1::RectF(x, panel_.top + 12, r, panel_.top + 34), fmtBold_.Get(), kText);
    paragraph(L"Click adds a checker, right-click takes one off, dragging moves one.", D2D1::RectF(x, panel_.top + 35, r, panel_.top + 72), fmtSmall_.Get(), kDim);
    auto label = [&](int row, float at, float w, const std::wstring& t, D2D1_COLOR_F col, bool centre = false) {
        const float y = panel_.top + 74 + 31 * row;
        text(t, D2D1::RectF(at, centre ? y : y + 4, at + w, y + 26), centre ? fmtSmallCenter_.Get() : fmtSmall_.Get(), col);
    };
    const wchar_t* names[] = {L"Add", L"On roll", L"Dice", L"Match", L"Score", L"Cube"};
    for (int i = 0; i < 6; ++i) label(i, x, 56, names[i], kDim);
    label(3, c + 24, 54, p.length ? L"to " + std::to_wstring(p.length) : std::wstring(L"none"), kText, true);
    for (int s : {0, 1}) {
        const float at = c + s * 92 + 14;
        drawChecker(at - 10, panel_.top + 74 + 31 * 4 + 13, s, 0, 7);
        label(4, at + 22, 24, std::to_wstring(p.score[s]), kText, true);
    }
    label(5, c + 24, 36, std::to_wstring(p.cube), kText, true);
    const float top = panel_.top + 74 + 31 * 7 + 48;
    if (setup_.asked)  // the play whose arrows are on the board
        for (const Button& b : buttons_)
            if (b.id == BTN_SU_PLAY + setup_.shown) fillRect(b.r, rgb(0x4A4D55));
    for (const Button& b : buttons_) drawButton(b);
    float y = top;
    if (!setup_.note.empty()) {
        paragraph(setup_.note, D2D1::RectF(x, y + 2, r, y + 76), fmtSmall_.Get(), kAmber);
        return;
    }
    auto value = [&](double v) {
        wchar_t b[32];
        swprintf(b, 32, p.length ? L"%.1f%%" : L"%+.3f", p.length ? v * 100 : v);
        return std::wstring(b);
    };
    auto row = [&](const std::wstring& a, const std::wstring& b, D2D1_COLOR_F col) {
        text(a, D2D1::RectF(x, y, r - 58, y + 20), fmtSmall_.Get(), col);
        text(b, D2D1::RectF(r - 56, y, r, y + 20), fmtSmall_.Get(), col);
        y += 22;
    };
    if (!setup_.asked) {
        int off[2] = {p.board.off(0), p.board.off(1)};
        row(L"White " + std::to_wstring(p.board.pipCount(0)) + L" pips, " + std::to_wstring(off[0]) + L" off", L"", kDim);
        row(L"Black " + std::to_wstring(p.board.pipCount(1)) + L" pips, " + std::to_wstring(off[1]) + L" off", L"", kDim);
        return;
    }
    const PositionAdvice& a = setup_.advice;
    text(setup_.deeper ? std::wstring(L"GNU 2-ply. Looking deeper...") : L"GNU " + std::to_wstring(setup_.plies) + L"-ply", D2D1::RectF(x, y - 16, r, y), fmtTinyL_.Get(), setup_.deeper ? kAmber : kDim);
    if (!a.cube) {
        if (a.plays.empty()) row(L"No legal move.", L"", kText);
        for (size_t i = 0; i < a.plays.size(); ++i)
            row(std::to_wstring(i + 1) + L".  " + wide(movesText(a.plays[i].moves)), value(a.plays[i].value - (i ? a.plays[0].value : 0)), i ? kText : kAmber);
        if (!a.plays.empty() && y + 34 < panel_.bottom - 52)
            paragraph(p.length ? L"Chance to win the match, then what each play costs. Click one to see it." : L"Points a game, then what each play costs. Click one to see it.", D2D1::RectF(x, y + 2, r, y + 36), fmtTinyL_.Get(), kDim);
        return;
    }
    const wchar_t* say = !a.mayDouble   ? L"No double possible: roll."
                         : a.tooGood    ? L"Too good to double: play on."
                         : a.shouldDouble ? (a.take ? L"Double, and it is a take." : L"Double, and it is a drop.")
                                          : L"No double yet: roll.";
    row(say, L"", kAmber);
    if (a.mayDouble) {
        row(L"No double", value(a.noDouble), kText);
        row(L"Double, take", value(a.doubleTake), kText);
        row(L"Double, drop", value(a.doublePass), kText);
    }
    wchar_t t[120];
    swprintf(t, 120, L"Wins %.1f%% (gammons %.1f%%), loses gammons %.1f%%.", a.win * 100, a.gammon * 100, a.loseGammon * 100);
    paragraph(t, D2D1::RectF(x, y + 2, r, y + 38), fmtTinyL_.Get(), kDim);
}
