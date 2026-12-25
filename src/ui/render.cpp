// Layout, hit-testing and Direct2D drawing. Plain board by design.
#include <fstream>
#include <algorithm>
#include <cmath>
#include <string>
#include <tuple>

#include "ui/app.h"
#include "ui/boards.h"
#include "ui/logo.h"
#include "ui/lobby.h"

using namespace bg;

static const D2D1_COLOR_F kBg = rgb(0x2B2D31),                           kWhite = rgb(0xF4F1EA),
                          kBlack = rgb(0x1E1E1E), kText = rgb(0xECECEC), kDim = rgb(0x9A9A9A),
                          kSel = rgb(0xFFD54A), kDest = rgb(0x6CFF8C, 0.45f), kPanel = rgb(0x383A40),
                          kBtn = rgb(0x4E79C7), kBtnOff = rgb(0x50535A), kHint = rgb(0x7FC8FF);

static bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

// ------------------------------------------------------------------ layout
// One colour for each move of a suggestion: on the board, under its die and in the text. They differ in
// brightness too, and the arrows are numbered, so nobody has to tell them apart by colour alone.
static constexpr unsigned kHintColours[4] = {0x4DB2FF, 0xFFC02E, 0xFF7AC8, 0x5CF0B4};

void App::resize(UINT w, UINT h) {
    if (hwndRt_) hwndRt_->Resize(D2D1::SizeU(w, h));
    W_ = w / dpiScale_;
    H_ = h / dpiScale_;
    layout();
}

void App::onDpiChanged() {
    UINT dpi = GetDpiForWindow(hwnd_);
    dpiScale_ = dpi / 96.0f;
    rt_.Reset();
    if (dockInput_) {  // the chat box font is in pixels: recreate it for the new scale
        HFONT f = CreateFontW(-MulDiv(16, dpi, 96), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY,
                              0, L"Segoe UI");
        SendMessageW(dockInput_, WM_SETFONT, WPARAM(f), TRUE);
        if (dockFont_) DeleteObject(dockFont_);
        dockFont_ = f;
    }
    if (lobby_) lobby_->dpiChanged();
    RECT rc;
    GetClientRect(hwnd_, &rc);
    resize(rc.right, rc.bottom);
}

void App::layout() {
    const float m = 10;
    // One side panel: the game, with its chat under it on FIBS, or the lobby. Its edge can be dragged, but the
    // board keeps at least this much.
    const float least = lobbyVisible_ ? 370.f : dockShown_ ? 290.f : 270.f;
    const float most = std::max(least, W_ - 3 * m - 520);
    const int chosen = lobbyVisible_ ? lobbyWidth_ : gameWidth_;
    const float panelW = std::clamp(chosen ? float(chosen) : dockShown_ && !lobbyVisible_ ? 300.f : least, least, most);
    dockW_ = 0;
    float W = W_;
    bx_ = panelLeft_ ? panelW + 2 * m : m; by_ = m;
    bw_ = std::max(300.f, W - panelW - 3 * m);
    bh_ = std::max(250.f, H_ - 2 * m);
    panel_ = panelLeft_ ? D2D1::RectF(m, m, m + panelW, H_ - m) : D2D1::RectF(bx_ + bw_ + m, m, W - m, H_ - m);
    // The wordmark stands over the panel, smaller in a low window and not at all in the lowest: the game needs the room more
    const float room = panel_.bottom - panel_.top, brand = lobbyVisible_ || room < 600 ? 0.f : room < 760 ? 42.f : 56.f;
    brand_ = D2D1::RectF(panel_.left, panel_.top, panel_.right, panel_.top + brand);
    panel_.top += brand;
    if (boardFits_) {  // a board is a little wider than high: never squeezed or stretched to fill the window
        const float w = std::min(bw_, bh_ * 1.55f), h = std::min(bh_, bw_ / 1.2f);
        bx_ += (bw_ - w) / 2;
        by_ += (bh_ - h) / 2;
        bw_ = w;
        bh_ = h;
    }
    board_ = D2D1::RectF(bx_, by_, bx_ + bw_, by_ + bh_);
    if (lobbyVisible_ && lobby_)
        lobby_->place(RECT{LONG(panel_.left * dpiScale_), LONG(panel_.top * dpiScale_), LONG(panel_.right * dpiScale_), LONG(panel_.bottom * dpiScale_)});
    // History under the suggestions switch; online, a few lines of it and the chat below.
    const bool low = dockShown_ && panel_.bottom - panel_.top < 718;
    liftButtons_ = low ? 22.f : 0.f;
    liftSwitches_ = !low ? 0.f : 60.f;
    float histTop = panel_.top + 488 - liftSwitches_, avail = panel_.bottom - histTop;
    histBottom_ = panel_.bottom;
    if (dockShown_) {
        const bool watching = overlay_ == OvWatch;  // (its own panel: Stop watching under the box, who reads it over the box)
        histBottom_ = watching ? panel_.top + (panel_.bottom - panel_.top > 760 ? 446.f : panel_.bottom - panel_.top > 660 ? 394.f : 326.f)
                      : avail > 420 ? histTop + 24 + 17 * 5 + 6 : histTop;  // short windows: chat only
        dockTop_ = histBottom_ + 6;
        if (dock_.hwnd()) {
            float x = panel_.left + 10, r = panel_.right - 10, top = dockTop_ + 30, inputH = 28, bottom = panel_.bottom - (watching ? 58 : 10);
            auto px = [&](float v) { return int(v * dpiScale_ + 0.5f); };
            MoveWindow(dock_.hwnd(), px(x), px(top), px(r - x), px(std::max(40.f, bottom - inputH - (watching ? 48 : 22) - top)), TRUE);
            MoveWindow(dockInput_, px(x), px(bottom - inputH), px(r - x), px(inputH), TRUE);
        }
    }
    frameX_ = 10;
    frameY_ = 20;  // room for point numbers
    float inner = bw_ - 2 * frameX_;
    colW_ = inner / (12 + 1 + 1.4f);
    barW_ = colW_;
    trayW_ = colW_ * 1.4f;
    ph_ = (bh_ - 2 * frameY_) * 0.42f;
    cd_ = std::min(colW_ * 0.92f, ph_ / 5.0f);
}

float App::pointX(int p0) const {
    int col = p0 <= 12 ? 12 - p0 : p0 - 13;
    return bx_ + frameX_ + col * colW_ + (col >= 6 ? barW_ : 0);
}

App::Hit App::hitTest(float x, float y) const {
    Hit h;
    for (auto& b : buttons_)
        if (inside(b.r, x, y)) { h.kind = Hit::Button; h.button = b.id; return h; }
    if (!inside(board_, x, y)) return h;
    float barX = bx_ + frameX_ + 6 * colW_;
    float trayX = barX + barW_ + 6 * colW_;
    if (x >= barX && x < barX + barW_) { h.kind = Hit::Bar; return h; }
    if (x >= trayX) { h.kind = Hit::Tray; return h; }
    bool top = y < by_ + bh_ / 2;
    for (int p0 = 1; p0 <= 24; ++p0) {
        if (pointTop(p0) != top) continue;
        float px = pointX(p0);
        if (x >= px && x < px + colW_) { h.kind = Hit::Point; h.p0 = p0; return h; }
    }
    return h;
}

// ------------------------------------------------------------------ primitives
void App::createDeviceResources() {
    if (rt_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = props.dpiY = 96.0f * dpiScale_;
    if (printDc_) {  // see savePicture
        props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
        ComPtr<ID2D1DCRenderTarget> dc;
        if (FAILED(d2d_->CreateDCRenderTarget(&props, dc.GetAddressOf())) || FAILED(dc->BindDC(printDc_, &rc))) return;
        rt_ = dc;
    } else {
        hwndRt_.Reset();
        if (FAILED(d2d_->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(rc.right, rc.bottom)),
                                                hwndRt_.GetAddressOf()))) return;
        rt_ = hwndRt_;
    }
    rt_->CreateSolidColorBrush(kText, brush_.ReleaseAndGetAddressOf());
    setLook(chosenLook(boardChoice_));
    boardLayer_.Reset();  // layers belong to the old target
    brandMark_.Reset();
    thumbLayer_.Reset();
    pictures_.clear();
}

void App::fillRect(D2D1_RECT_F r, D2D1_COLOR_F c) {
    brush_->SetColor(c);
    rt_->FillRectangle(r, brush_.Get());
}

void App::text(const std::wstring& s, D2D1_RECT_F r, IDWriteTextFormat* f, D2D1_COLOR_F c) {
    brush_->SetColor(c);
    rt_->DrawText(s.c_str(), UINT32(s.size()), f, r, brush_.Get());
}

float App::textWidth(const std::wstring& s, IDWriteTextFormat* f) {
    ComPtr<IDWriteTextLayout> t;
    DWRITE_TEXT_METRICS m{};
    if (SUCCEEDED(dw_->CreateTextLayout(s.c_str(), UINT32(s.size()), f, 2000, 50, t.GetAddressOf()))) t->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

float App::paragraph(const std::wstring& s, D2D1_RECT_F r, IDWriteTextFormat* f, D2D1_COLOR_F c) {
    ComPtr<IDWriteTextLayout> t;
    if (s.empty() || FAILED(dw_->CreateTextLayout(s.c_str(), UINT32(s.size()), f, r.right - r.left, r.bottom - r.top, t.GetAddressOf()))) return 0;
    t->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    brush_->SetColor(c);
    rt_->DrawTextLayout(D2D1::Point2F(r.left, r.top), t.Get(), brush_.Get());
    DWRITE_TEXT_METRICS m{};
    t->GetMetrics(&m);
    return m.height;
}

// Centre of the index-th checker (0 = bottom of the stack) of `side` in a slot.
D2D1_POINT_2F App::slotPos(int side, int slot, int index) const {
    float innerT = by_ + frameY_, innerB = by_ + bh_ - frameY_;
    if (slot == 0) {  // bar
        float barCx = bx_ + frameX_ + 6 * colW_ + barW_ / 2, mid = by_ + bh_ / 2;
        int k = std::min(index, 2);
        return D2D1::Point2F(barCx, side == 0 ? mid - cd_ * 0.8f - k * cd_ : mid + cd_ * 0.8f + k * cd_);
    }
    if (slot == 25) {  // borne off
        float trayX = bx_ + frameX_ + 12 * colW_ + barW_ + 6, trayR = bx_ + bw_ - 8;
        float slab = std::min(12.f, (ph_ - 4) / 15.f);
        float y = side == 0 ? innerB - 2 - (index + 1) * slab : innerT + 2 + index * slab;
        return D2D1::Point2F((trayX + trayR) / 2, y + slab / 2);
    }
    int k = std::min(index, 4);
    float cx = pointX(slot) + colW_ / 2;
    return D2D1::Point2F(cx, pointTop(slot) ? innerT + cd_ / 2 + k * cd_ : innerB - cd_ / 2 - k * cd_);
}

// Works out which checkers moved between two boards (any number of moves, hits
// included) and starts sliding them: the mover's checkers one after another, then any
// hit checkers to the bar. Large changes (new game, loading) are shown at once.
void App::startAnimation(const Board& from, const Board& to) {
    flights_.clear();
    restBoard_ = to;
    struct End { int prog, slot, index; };
    std::vector<Flight> moves, hits;
    for (int s = 0; s < 2; ++s) {
        std::vector<End> src, dst;
        for (int slot = 0; slot <= 25; ++slot) {
            int idx = slot == 0 ? kBar : slot == 25 ? kOff : (s == 0 ? slot : 25 - slot);
            int o = from.p[s][idx], n = to.p[s][idx];
            int prog = slot == 0 ? 0 : slot == 25 ? 25 : 25 - idx;  // distance travelled from the bar
            for (int i = 0; i < o - n; ++i) src.push_back({prog, slot, o - 1 - i});
            for (int i = 0; i < n - o; ++i) dst.push_back({prog, slot, o + i});
            restBoard_.p[s][idx] = int8_t(std::min(o, n));
        }
        if (src.size() != dst.size()) { restBoard_ = to; return; }  // not a plain move
        auto byProg = [](const End& a, const End& b) { return a.prog < b.prog; };
        std::stable_sort(src.begin(), src.end(), byProg);
        std::stable_sort(dst.begin(), dst.end(), byProg);
        for (size_t i = 0; i < src.size(); ++i) {
            Flight f{s, slotPos(s, src[i].slot, src[i].index), slotPos(s, dst[i].slot, dst[i].index), 0};
            (dst[i].slot == 0 ? hits : moves).push_back(f);
        }
    }
    if (moves.empty() && hits.empty()) return;
    if (moves.size() + hits.size() <= 10 && overlay_ != OvReplay) play(Sound::Checker, int(moves.size()));
    if (moves.size() + hits.size() > 10 || speed_ == 2) { restBoard_ = to; flights_.clear(); return; }
    const float dur = 280 * animScale(), gap = 220 * animScale();
    for (size_t i = 0; i < moves.size(); ++i) moves[i].delay = i * gap;
    float hitAt = moves.empty() ? 0 : (moves.size() - 1) * gap + dur * 0.75f;
    for (auto& h : hits) h.delay = hitAt;
    flights_ = moves;
    flights_.insert(flights_.end(), hits.begin(), hits.end());
    animEnd_ = 0;
    for (auto& f : flights_) animEnd_ = std::max(animEnd_, f.delay + dur);
    animStart_ = GetTickCount64();
    SetTimer(hwnd_, TIMER_ANIM, 15, nullptr);
}

// Whose roll it is, beside the dice under the cube information, when it isn't ours to play.
void App::drawRollOwner(D2D1_RECT_F r) {
    if (view_.dice.empty() || view_.diceSide < 0) return;
    const ShownRoll& roll = view_.rolls[view_.diceSide];
    if (!roll.d[0]) return;
    const float cy = (r.top + r.bottom) / 2;
    text(view_.names[view_.diceSide], D2D1::RectF(r.left, cy - 18, r.right, cy), fmtSmall_.Get(), kText);
    text(roll.cant ? L"rolled, can't move" : L"rolled", D2D1::RectF(r.left, cy, r.right, cy + 18), fmtSmall_.Get(), roll.cant ? kSel : kDim);
}

void App::drawFlights() {
    const float dur = 280 * animScale();
    float t = float(GetTickCount64() - animStart_);
    for (const Flight& f : flights_) {
        float u = std::clamp((t - f.delay) / dur, 0.0f, 1.0f);
        float e = u * u * (3 - 2 * u);  // ease in and out
        float x = f.from.x + (f.to.x - f.from.x) * e, y = f.from.y + (f.to.y - f.from.y) * e;
        float lift = u > 0 && u < 1 ? std::sin(u * 3.14159265f) : 0.0f;
        drawChecker(x, y, f.side, 0, -1, lift);
    }
}

void App::drawDie(D2D1_RECT_F r, int v, int side, bool dim) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 6, 6);
    brush_->SetColor(side == 0 ? kWhite : rgb(0x202020));
    rt_->FillRoundedRectangle(rr, brush_.Get());
    brush_->SetColor(rgb(0x888888));
    rt_->DrawRoundedRectangle(rr, brush_.Get(), 1.5f);
    float w = r.right - r.left, pr = w * 0.09f;
    auto pip = [&](float fx, float fy) {
        brush_->SetColor(side == 0 ? kBlack : kWhite);
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + fx * w, r.top + fy * w), pr, pr), brush_.Get());
    };
    const float a = 0.27f, b = 0.5f, c = 0.73f;
    if (v % 2) pip(b, b);
    if (v >= 2) { pip(a, a); pip(c, c); }
    if (v >= 4) { pip(c, a); pip(a, c); }
    if (v == 6) { pip(a, b); pip(c, b); }
    if (dim) fillRect(r, rgb(0x383A40, 0.65f));
}

// ------------------------------------------------------------------ board
void App::drawCheckers() {
    const Board& b = view_.board;
    float innerT = by_ + frameY_, innerB = by_ + bh_ - frameY_;
    for (int p0 = 1; p0 <= 24; ++p0) {
        int side = -1, n = 0;
        if (b.p[0][p0]) { side = 0; n = b.p[0][p0]; }
        else if (b.p[1][25 - p0]) { side = 1; n = b.p[1][25 - p0]; }
        if (side < 0) continue;
        float cx = pointX(p0) + colW_ / 2;
        bool top = pointTop(p0);
        int shown = std::min(n, 5);
        for (int k = 0; k < shown; ++k) {
            float cy = top ? innerT + cd_ / 2 + k * cd_ : innerB - cd_ / 2 - k * cd_;
            drawChecker(cx, cy, side, (k == shown - 1 && n > 5) ? n : 0);
        }
    }
    // bar: White's in the upper half (it re-enters at the top right), Black's in the lower half
    float barCx = bx_ + frameX_ + 6 * colW_ + barW_ / 2, mid = by_ + bh_ / 2;
    for (int s = 0; s < 2; ++s) {
        int n = b.bar(s), shown = std::min(n, 3);
        for (int k = 0; k < shown; ++k) {
            float cy = s == 0 ? mid - cd_ * 0.8f - k * cd_ : mid + cd_ * 0.8f + k * cd_;
            drawChecker(barCx, cy, s, (k == shown - 1 && n > 3) ? n : 0);
        }
    }
    // borne off: thin slabs; White bottom, Black top
    float trayX = bx_ + frameX_ + 12 * colW_ + barW_ + 6, trayR = bx_ + bw_ - 8;
    float slab = std::min(12.f, (ph_ - 4) / 15.f);
    for (int s = 0; s < 2; ++s) {
        int n = b.off(s);
        for (int k = 0; k < n; ++k) {
            float y = s == 0 ? innerB - 2 - (k + 1) * slab : innerT + 2 + k * slab;
            drawSlab(D2D1::RectF(trayX, y + 1, trayR, y + slab - 1), s);
        }
        if (n) {
            float y = s == 0 ? innerB - 4 - n * slab - 18 : innerT + 4 + n * slab;
            text(std::to_wstring(n), D2D1::RectF(trayX, y, trayR, y + 18), fmtTiny_.Get(), luminance(look_.frame) > 0.5f ? kBlack : kText);
        }
    }
}

void App::drawHighlights() {
    if (!view_.ts) return;
    const TurnState& ts = *view_.ts;
    int s = ts.side();
    float innerT = by_ + frameY_, innerB = by_ + bh_ - frameY_;
    float barX = bx_ + frameX_ + 6 * colW_, trayX = barX + barW_ + 6 * colW_;
    auto colRect = [&](int mp) {
        if (mp == kBar) return D2D1::RectF(barX, innerT, barX + barW_, innerB);
        if (mp == kOff) return D2D1::RectF(trayX, innerT, bx_ + bw_ - frameX_ + 6, innerB);
        int p0 = toDisplay(s, mp);
        float x = pointX(p0);
        return pointTop(p0) ? D2D1::RectF(x, innerT, x + colW_, innerT + ph_ + 4)
                            : D2D1::RectF(x, innerB - ph_ - 4, x + colW_, innerB);
    };
    if (selected_ >= 0) {
        // with a dark edge, so both show on light and dark boards
        for (auto& p : ts.pathsFrom(selected_)) {
            fillRect(colRect(p.to), kDest);
            brush_->SetColor(rgb(0x0B6B2A, 0.8f));
            rt_->DrawRectangle(colRect(p.to), brush_.Get(), 1.5f);
        }
        brush_->SetColor(rgb(0x000000, 0.55f));
        rt_->DrawRectangle(colRect(selected_), brush_.Get(), 5.5f);
        brush_->SetColor(kSel);
        rt_->DrawRectangle(colRect(selected_), brush_.Get(), 3.0f);
    } else if (!ts.complete()) {
        // faint marker under each checker that can move
        for (int mp = 1; mp <= 25; ++mp) {
            if (!ts.board().p[s][mp] || ts.pathsFrom(mp).empty()) continue;
            D2D1_RECT_F r = colRect(mp);
            brush_->SetColor(luminance(look_.felt) > 0.5f ? rgb(0x8A4B00, 0.75f) : rgb(0xFFD54A, 0.6f));
            rt_->DrawRectangle(r, brush_.Get(), 1.0f);
        }
    }
}

// ------------------------------------------------------------------ side panel
void App::buildView() {
    View v;
    if (boardPage()) {
        if (overlay_ == OvWatch) watchView(v);
        else if (overlay_ == OvQuiz) quizView(v);
        else if (overlay_ == OvSetup) setupView(v);
        else replayView(v);
        view_ = std::move(v);
        return;
    }
    if (onlineView()) {
        const auto& bs = online_.bs;
        // After Done, keep showing the move we sent until the server's next board arrives;
        // otherwise the checkers would jump back and then move again.
        v.board = online_.moving || online_.waitingServer ? online_.ts.board() : online_.board;
        v.ts = online_.moving ? &online_.ts : nullptr;
        v.labelSide = 0;
        v.title = L"FIBS  \u2022  " + (bs.unlimited() ? std::wstring(L"unlimited match")
                                                     : L"match to " + std::to_wstring(bs.matchLength));
        std::wstring me = own_.name.empty() ? std::wstring(user_.begin(), user_.end()) : std::wstring(own_.name.begin(), own_.name.end());
        v.names[0] = me + L" (you)";
        v.names[1] = std::wstring(bs.opponent.begin(), bs.opponent.end());
        {
            // each player's FIBS rating and what this match is worth to them
            const std::string meName = own_.name.empty() ? user_ : own_.name;
            double rating[2] = {ownFibsRating(), 0};
            int exp[2] = {own_.experience, 0};
            bool known[2] = {rating[0] > 0, false};
            auto mine = who_.find(meName);
            if (mine != who_.end()) exp[0] = mine->second.experience;
            auto op = who_.find(bs.opponent);
            if (op != who_.end()) { rating[1] = op->second.rating; exp[1] = op->second.experience; known[1] = true; }
            for (int s = 0; s < 2; ++s) {
                if (!known[s]) continue;
                v.exp[s] = exp[s];
                wchar_t buf[96];
                if (bs.unlimited()) {
                    swprintf(buf, 96, L"%.1f  \u2022  unrated match", rating[s]);
                } else if (!known[1 - s]) {
                    swprintf(buf, 96, L"%.1f", rating[s]);
                } else {
                    bg::FibsRatingChange c = bg::fibsRatingChange(rating[s], rating[1 - s], exp[s], bs.matchLength);
                    swprintf(buf, 96, L"%.1f   win +%.2f  /  lose \u2212%.2f", rating[s], c.win, c.lose);
                }
                v.ratingLine[s] = buf;
            }
        }
        v.score[0] = bs.score[0];
        v.score[1] = bs.score[1];
        v.onTurn = bs.turn == 0 ? -1 : (bs.myTurn() ? 0 : 1);
        v.cubeText = L"Cube: " + std::to_wstring(bs.cube) +
                     (bs.mayDouble[0] && bs.mayDouble[1] ? L"  (centered)"
                      : bs.mayDouble[0]                  ? L"  (yours)"
                      : bs.mayDouble[1]                  ? L"  (opponent's)"
                                                         : L"  (no doubling now)");
        if (online_.moving) {
            Roll r = online_.ts.roll();
            auto unused = online_.ts.unusedDice();
            v.dice = r.isDouble() ? std::vector<int>{r.d1, r.d1, r.d1, r.d1} : std::vector<int>{r.d1, r.d2};
            for (int d : v.dice) {
                auto it = std::find(unused.begin(), unused.end(), d);
                v.used.push_back(it == unused.end());
                if (it != unused.end()) unused.erase(it);
            }
            v.diceSide = 0;
        } else if (bs.myDice[0]) {
            v.dice = {bs.myDice[0], bs.myDice[1]};
            v.used = {false, false};
            v.diceSide = 0;
        } else if (online_.theirs.d[0]) {  // it stays until we roll
            v.dice = {online_.theirs.d[0], online_.theirs.d[1]};
            v.used = {false, false};
            v.diceSide = 1;
        }
        v.rolls[1] = online_.theirs;
        if (online_.ours.d[0] && online_.ours.cant && !online_.moving) {  // it stays until our next roll
            v.rolls[0] = online_.ours;
            if (v.dice.empty()) {
                v.dice = {online_.ours.d[0], online_.ours.d[1]};
                v.used = {false, false};
                v.diceSide = 0;
            }
        }
        v.diceNote = L"Dice: rolled by the FIBS server";
        v.message = online_.waited ? waitText() : online_.message;
        v.history = online_.history;
    } else {
        v.board = match_.board();
        v.ts = humanTurn();
        v.labelSide = mode_ == Mode::VsComputer ? 0 : match_.turn();
        v.title = (match_.length() ? L"Match to " + std::to_wstring(match_.length()) : std::wstring(L"Unlimited session")) +
                  L"  \u2022  Game " + std::to_wstring(match_.gameNumber()) + (match_.crawfordGame() ? L" (Crawford)" : L"");
        if (mode_ == Mode::VsComputer) {
            v.names[0] = L"You";
            v.names[1] = L"Computer";
            wchar_t sub[160];
            swprintf(sub, 160, L"%ls (change)  \u2022  your rating %.0f (K)", aiLevelName(aiLevel_), records_.rating);
            v.subtitle = sub;
        } else {
            v.names[0] = L"White";
            v.names[1] = L"Black";
        }
        v.score[0] = match_.score(0);
        v.score[1] = match_.score(1);
        Phase ph = match_.phase();
        if (ph != Phase::GameOver && ph != Phase::MatchOver && ph != Phase::Opening)
            v.onTurn = ph == Phase::DoubleOffered ? 1 - match_.turn() : match_.turn();
        v.cubeText = L"Cube: " + std::to_wstring(match_.cube()) +
                     (match_.crawfordGame() ? L"  (no doubling this game)"
                      : match_.cubeOwner() < 0 ? L"  (centered)"
                      : L"  (owned by " + v.names[match_.cubeOwner()] + L")");
        if (ph == Phase::Moving) {
            const TurnState& ts = match_.turnState();
            Roll r = ts.roll();
            auto unused = ts.unusedDice();
            v.dice = r.isDouble() ? std::vector<int>{r.d1, r.d1, r.d1, r.d1} : std::vector<int>{r.d1, r.d2};
            for (int d : v.dice) {
                auto it = std::find(unused.begin(), unused.end(), d);
                v.used.push_back(it == unused.end());
                if (it != unused.end()) unused.erase(it);
            }
            v.diceSide = ts.side();
        } else if (ph == Phase::Opening && match_.openingDie(0)) {
            v.dice = {match_.openingDie(0), match_.openingDie(1)};
            v.used = {false, false};
            v.diceSide = -1;  // one die each
        }
        v.diceNote = physicalDice_ ? L"Dice: physical (typed in)" : L"Dice: Windows system RNG";
        v.message = message_;
        if (awaitingManual_ && !manual_.empty()) v.message += L"  [" + std::to_wstring(manual_[0]) + L"]";
        if (aiTurnNow() && match_.phase() != Phase::DoubleOffered && v.message.find(L"Computer") == std::wstring::npos)
            v.message = (aiThinking() ? L"Computer is thinking... " : engineRests() ? L"The computer waits until your FIBS match is over. " : L"Computer is playing... ") + v.message;
        for (auto& l : match_.log) v.history.push_back(std::wstring(l.begin(), l.end()));
    }
    if (onlineView() || engineRests()) {
        v.hintText.clear();
    } else if (v.ts && showHint_) {
        updateHint(*v.ts);
        v.hint = hintMoves_;
        v.hintSide = v.ts->side();
        v.hintText = hintText_;
    } else {
        v.hintText = localCubeHint();
    }
    view_ = std::move(v);
}

static std::wstring widenName(const std::string& s) { return std::wstring(s.begin(), s.end()); }

// The chat's views, over its lines: beside a match of ours and one we watch.
void App::chatTabs(std::vector<Button>& out) {
    const float x = panel_.left + 10, y = dockTop_;
    auto chip = [&](int id, D2D1_RECT_F r, const std::wstring& l, bool on, bool glow = false) { out.push_back(Button{id, r, l, true, BtnStyle::Chip, on, glow}); };
    auto label = [&](const wchar_t* name, int i) {
        return dockUnread_[i] ? std::wstring(name) + L" (" + (dockUnread_[i] > 99 ? L"99+" : std::to_wstring(dockUnread_[i])) + L")" : std::wstring(name);
    };
    chip(BTN_CHAT_MATCH, D2D1::RectF(x, y, x + 66, y + 25), label(L"Match", 0), chatView_ == 0, chatView_ == 1 && dockUnread_[0] > 0);
    chip(BTN_CHAT_PUBLIC, D2D1::RectF(x + 70, y, x + 150, y + 25), label(L"Public", 1), chatView_ == 1);
    chip(BTN_CHAT_BOTH, D2D1::RectF(x + 154, y, x + 204, y + 25), L"Both", chatView_ == 2);
    if (chatView_ && conn_.active())
        chip(BTN_CHAT_MUTE, D2D1::RectF(panel_.right - 72, y, panel_.right - 10, y + 25), publicMuted() ? L"Unmute" : L"Mute", publicMuted());
}

void App::rebuildButtons() {
    buttons_.clear();
    if (overlay_ == OvNewMatch || overlay_ == OvCard || overlay_ == OvOptions || overlay_ == OvBoards || overlay_ == OvPicker || overlay_ == OvMatches ||
        overlay_ == OvMistakes || overlay_ == OvGuide || boardPage()) {
        addExtraButtons();
        return;
    }
    std::vector<std::tuple<int, std::wstring, bool>> list;
    auto add = [&](int id, const wchar_t* l, bool e) { list.push_back({id, l, e}); };
    if (onlineView()) {
        const bool live = online_.inMatch && conn_.active();
        if (live && (online_.oppDoubled || online_.oppResigned)) {
            add(BTN_ON_ACCEPT, L"Accept (A)", true);
            add(BTN_ON_REJECT, L"Reject (P)", true);
        } else if (live && online_.moving) {
            add(BTN_UNDO, L"Undo (U)", !online_.ts.played().empty());
            add(BTN_DONE, L"Done (Enter)", online_.ts.complete());
        } else if (live && online_.rollOrDouble) {
            add(BTN_ON_ROLL, L"Roll (R)", true);
            add(BTN_ON_DOUBLE, L"Double (D)", online_.bs.mayDouble[0] && online_.doublePrompt);
        } else if (online_.betweenGames && online_.inMatch) {
            add(BTN_ON_JOIN, L"Join next game (N)", true);
        } else if (live && online_.waited >= waitLong()) {
            add(BTN_ON_LEAVE, L"Leave match (FIBS saves it)", true);
        }
        if (!online_.inMatch || !conn_.active()) {  // (with the lobby open, the way to a local game; also in the Online menu)
            if (lobbyVisible_) add(BTN_ON_LOCAL, L"Local game", true);
            else add(BTN_ON_LOBBY, L"Return to lobby (L)", true);
        }
    } else if (awaitingManual_) {
        add(BTN_CANCEL, L"Cancel (Esc)", true);
    } else if (!aiTurnNow()) {
        switch (match_.phase()) {
            case Phase::Opening: add(BTN_ROLL, L"Opening roll (R)", true); break;
            case Phase::PreRoll: add(BTN_ROLL, L"Roll (R)", true); add(BTN_DOUBLE, L"Double (D)", match_.canDouble()); break;
            case Phase::DoubleOffered: add(BTN_TAKE, L"Take (T)", true); add(BTN_DROP, L"Drop (P)", true); break;
            case Phase::Moving:
                add(BTN_UNDO, L"Undo (U)", !match_.turnState().played().empty());
                add(BTN_DONE, L"Done (Enter)", match_.turnState().complete());
                break;
            case Phase::GameOver: add(BTN_NEXT, L"Next game (N)", true); break;
            case Phase::MatchOver: add(BTN_NEWMATCH, L"New match (N)", true); break;
        }
    }
    float x = panel_.left + 14, w = (panel_.right - panel_.left - 28 - 10) / 2, y = panel_.top + 300 - liftButtons_;
    // Buttons where a slip is costly are kept apart: Double sits up by the cube, away from Roll; the
    // two answers to a double are on different rows; Undo and Done have a wide gap.
    float cubeY = panel_.top + 44 + (view_.subtitle.empty() ? 0 : 14);
    for (int s = 0; s < 2; ++s) cubeY += view_.ratingLine[s].empty() ? 34 : 50;
    auto apart = [&](int id) -> D2D1_RECT_F {
        const float r = panel_.right - 14;
        switch (id) {
            case BTN_ROLL: case BTN_ON_ROLL: return D2D1::RectF(x, y, x + w, y + 38);
            case BTN_DOUBLE: case BTN_ON_DOUBLE: return D2D1::RectF(r - 96, cubeY - 3, r, cubeY + 25);
            case BTN_TAKE: case BTN_ON_ACCEPT: return D2D1::RectF(x, y, x + w, y + 38);
            case BTN_DROP: case BTN_ON_REJECT: {
                const float down = liftButtons_ > 0 ? 46.f : 68.f;
                return D2D1::RectF(x + w + 10, y + down, r, y + down + 36);
            }
            case BTN_UNDO: return D2D1::RectF(x, y, x + w * 0.78f, y + 38);
            case BTN_DONE: return D2D1::RectF(x + w + 10, y, r, y + 38);
        }
        return {};
    };
    for (size_t i = 0; i < list.size(); ++i) {
        const int id = std::get<0>(list[i]);
        if (const D2D1_RECT_F at = apart(id); at.right > 0) {
            // (no greyed-out Double: it is there when you may double)
            if (std::get<2>(list[i]) || (id != BTN_DOUBLE && id != BTN_ON_DOUBLE)) buttons_.push_back({id, at, std::get<1>(list[i]), std::get<2>(list[i])});
            continue;
        }
        bool full = list.size() == 1 || (list.size() % 2 == 1 && i == list.size() - 1);
        float bx = x + (i % 2) * (w + 10), by = y + (i / 2) * 46;
        float bw = full ? 2 * w + 10 : w;
        if (full) bx = x;
        buttons_.push_back({std::get<0>(list[i]), D2D1::RectF(bx, by, bx + bw, by + 38), std::get<1>(list[i]), std::get<2>(list[i])});
    }
    addExtraButtons();
}

// Suggestions switch under the action buttons, the invitation banner, and the buttons of the
// New match screen / match summary card.
void App::addExtraButtons() {
    auto chip = [&](int id, D2D1_RECT_F r, const std::wstring& l, bool on, bool glow = false, bool enabled = true) {
        Button b{id, r, l, enabled, BtnStyle::Chip, on, glow};
        buttons_.push_back(b);
    };
    auto action = [&](int id, D2D1_RECT_F r, const std::wstring& l, bool enabled = true) {
        Button b{id, r, l, enabled, BtnStyle::Overlay};
        buttons_.push_back(b);
    };
    D2D1_RECT_F o = D2D1::RectF(board_.left + 10, board_.top + 10, board_.right - 10, board_.bottom - 10);
    if (overlay_ == OvNewMatch) {
        float x = o.left + 30, y = o.top + 92;
        chip(BTN_NM_AI, D2D1::RectF(x, y, x + 190, y + 32), L"The computer", nmMode_ == Mode::VsComputer);
        chip(BTN_NM_TWO, D2D1::RectF(x + 200, y, x + 450, y + 32), L"2 players on this PC", nmMode_ == Mode::TwoPlayer);
        y += 86;
        float cw = std::min(130.f, (o.right - o.left - 60 - (kAiLevels - 1) * 8) / kAiLevels);
        const bool rows = cw < 96;  // two of them in a small window
        if (rows) cw = std::min(130.f, (o.right - o.left - 60 - 3 * 8) / 4);
        for (int l = 1; l <= kAiLevels; ++l) {
            const float cx = x + (rows ? (l - 1) % 4 : l - 1) * (cw + 8), cy = rows ? y - 4 + (l - 1) / 4 * 32 : y;
            chip(BTN_NM_LEVEL + l, D2D1::RectF(cx, cy, cx + cw, cy + (rows ? 28 : 32)), aiLevelName(AiLevel(l)),
                 nmMode_ == Mode::VsComputer && int(nmLevel_) == l, false, nmMode_ == Mode::VsComputer);
        }
        y += 112;
        for (int i = 0; i < 8; ++i) {
            float cx = x + i * 74;
            chip(BTN_NM_LEN + i, D2D1::RectF(cx, y, cx + 66, y + 32),
                 kMatchLengths[i] ? std::to_wstring(kMatchLengths[i]) : std::wstring(L"\u221E"), nmLen_ == i);
        }
        float by = o.bottom - 66;
        action(BTN_NM_START, D2D1::RectF(x, by, x + 200, by + 40), L"Start (Enter)");
        action(BTN_NM_CANCEL, D2D1::RectF(x + 212, by, x + 372, by + 40), L"Cancel (Esc)");
        return;
    }
    if (overlay_ == OvPicker) {
        pickerButtons(buttons_);
        return;
    }
    if (overlay_ == OvWatch) {
        watchButtons(buttons_);
        return;
    }
    if (overlay_ == OvMistakes || overlay_ == OvQuiz) {
        studyButtons(buttons_);
        return;
    }
    if (overlay_ == OvGuide) {
        guideButtons(buttons_);
        return;
    }
    if (overlay_ == OvSetup) {
        setupButtons(buttons_);
        return;
    }
    if (overlay_ == OvMatches || overlay_ == OvReplay) {
        matchButtons(buttons_);
        return;
    }
    if (overlay_ == OvBoards) {
        boardButtons(buttons_);
        return;
    }
    if (overlay_ == OvOptions) {
        for (const OptionPlace& p : optionPlaces()) {
            if (p.row < 0) continue;
            const auto& choices = optionRows()[p.row].choices;
            float cx = p.r.right;
            for (size_t c = choices.size(); c-- > 0;) {  // the choices end at the column's right edge
                const float w = 24 + 7.0f * wcslen(choices[c]);
                chip(BTN_OPT + p.row * 10 + int(c), D2D1::RectF(cx - w, p.r.top, cx, p.r.top + 22), choices[c], optionValue(p.row) == int(c));
                cx -= w + 5;
            }
        }
        const float l = std::min(board_.left, panel_.left) + 10;
        action(BTN_OPT_BOARDS, D2D1::RectF(l + 202, o.bottom - 58, l + 362, o.bottom - 20), L"Boards (V)");
        action(BTN_OPT_CLOSE, D2D1::RectF(l + 30, o.bottom - 58, l + 190, o.bottom - 20), L"Close (Esc)");
        return;
    }
    if (overlay_ == OvCard) {
        const D2D1_RECT_F c = cardRect();
        const float l = c.left + 22, r = c.right - 22, y = c.bottom - 86, third = (r - l - 12) / 3;
        if (card_.fibs) action(BTN_CARD_AGAIN, D2D1::RectF(l, y, r, y + 34), L"Invite again (N)", conn_.active() && !online_.opponent.empty());
        else action(BTN_CARD_REMATCH, D2D1::RectF(l, y, r, y + 34), L"Rematch (N)");
        const float y2 = y + 42;
        if (card_.fibs) action(BTN_CARD_LOBBY, D2D1::RectF(l, y2, l + third, y2 + 28), L"Lobby (L)");
        else action(BTN_CARD_NEW, D2D1::RectF(l, y2, l + third, y2 + 28), L"New match...");
        action(BTN_CARD_REVIEW, D2D1::RectF(l + third + 6, y2, r - third - 6, y2 + 28), L"Review (M)");
        action(BTN_CARD_CLOSE, D2D1::RectF(r - third, y2, r, y2 + 28), L"Close (Esc)");
        return;
    }
    if (overlay_) return;
    {
        const size_t n = lobby_ ? lobby_->invitationNames().size() : 0;
        chip(BTN_LOBBY, D2D1::RectF(panel_.right - 14 - (n ? 84 : 66), panel_.top + 9, panel_.right - 14, panel_.top + 35), n ? L"Lobby (" + std::to_wstring(n) + L")" : std::wstring(L"Lobby"),
             false, n > 0);
    }
    if (!onlineView()) {  // suggestions, in local games only
        float x = panel_.left + 14, r = panel_.right - 14, y = panel_.top + 428 - liftSwitches_;
        const bool rests = engineRests();
        chip(BTN_AS_HINT, D2D1::RectF(x, y, r, y + 26), rests ? L"The engine rests during FIBS matches" : showHint_ ? L"Suggestions (H): on" : L"Suggestions (H): off", showHint_ && !rests);
    }
    const float ticks = panel_.top + 460 - liftSwitches_;
    buttons_.push_back({BTN_AS_BEAROFF, D2D1::RectF(panel_.left + 14, ticks, panel_.left + 170, ticks + 20),
                        onlineView() ? std::wstring(L"Auto bear-off") : std::wstring(L"Auto bear-off (") + bearoffModeName(bearoffStyle()) + L")", true, BtnStyle::Check, autoBearoff_});
    buttons_.push_back({BTN_AS_ROLLBEAR, D2D1::RectF(panel_.left + 178, ticks, panel_.right - 8, ticks + 20), L"Auto-roll", autoBearoff_,
                        BtnStyle::Check, autoRollBear_ && autoBearoff_});
    // the chat beside the board: match / public, and mute
    if (dockShown_) {
        const float y = dockTop_;
        chatTabs(buttons_);
        if (chatView_ == 2 && !publicMuted()) {  // who the next line goes to
            const float ly = panel_.bottom - 10 - 28 - 21;
            chip(BTN_CHAT_TO, D2D1::RectF(panel_.right - 116, ly, panel_.right - 10, ly + 20), dockPublic_ ? L"To opponent" : L"To everyone...", dockPublic_);
        }
        if (!chatView_) chip(BTN_CHAT_GREETING, D2D1::RectF(panel_.right - 80, y, panel_.right - 10, y + 25), L"Greeting", greetingOn_);
    }
    // invitation banner across the middle of the board
    if (lobby_ && !lobbyVisible_ && !lobby_->invitationNames().empty() && !online_.inMatch) {
        float my = by_ + bh_ / 2, bl = board_.left + 40, br = board_.right - 40;
        action(BTN_INV_ACCEPT, D2D1::RectF(br - 236, my - 17, br - 126, my + 17), L"Accept");
        action(BTN_INV_DECLINE, D2D1::RectF(br - 118, my - 17, br - 12, my + 17), L"Dismiss");
        (void)bl;
    }
}

void App::drawBrand() {
    const float h = brand_.bottom - brand_.top;
    if (h <= 0 || !boardFits_) return;  // (a page over the whole window: nothing of it may stick out)
    fillRect(D2D1::RectF(brand_.left, brand_.top, brand_.right, brand_.bottom - 4), rgb(0x15171D));
    const int high = int((h - (h > 50 ? 14 : 11)) * dpiScale_ + 0.5f);
    if (!brandMark_ || int(brandMark_->GetPixelSize().height) != high) {
        int wide = 0;
        const std::vector<BYTE> px = wordmarkPixels(high, wide);
        brandMark_.Reset();
        if (px.empty()) return;
        rt_->CreateBitmap(D2D1::SizeU(UINT32(wide), UINT32(high)), px.data(), UINT32(wide) * 4,
                          D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * dpiScale_, 96 * dpiScale_), brandMark_.GetAddressOf());
        if (!brandMark_) return;
    }
    const D2D1_SIZE_F s = brandMark_->GetSize();
    auto whole = [&](float v) { return std::floor(v * dpiScale_ + 0.5f) / dpiScale_; };  // on whole pixels it stays sharp
    const float x = whole((brand_.left + brand_.right - s.width) / 2), y = whole((brand_.top + brand_.bottom - 4 - s.height) / 2);
    rt_->DrawBitmap(brandMark_.Get(), D2D1::RectF(x, y, x + s.width, y + s.height), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

void App::drawPanel() {
    fillRect(panel_, kPanel);
    float x = panel_.left + 14, r = panel_.right - 14, y = panel_.top + 12;
    text(view_.title, D2D1::RectF(x, y, r - 70, y + 22), fmtBold_.Get(), kText);
    y += 32;
    subtitleRect_ = {};
    oppNameRect_ = {};
    if (!view_.subtitle.empty()) {
        text(view_.subtitle, D2D1::RectF(x, y - 8, r, y + 10), fmtSmall_.Get(), kDim);
        if (!onlineView() && mode_ == Mode::VsComputer) subtitleRect_ = D2D1::RectF(x, y - 8, x + 150, y + 10);
        y += 14;
    }
    for (int s = 0; s < 2; ++s) {
        if (view_.onTurn == s) fillRect(D2D1::RectF(x - 6, y - 2, r + 6, y + (view_.ratingLine[s].empty() ? 28 : 44)), rgb(0x4A4D55));
        drawChecker(x + 11, y + 13, s, 0, 10);
        text(view_.names[s] + (s == 1 && onlineView() ? personMark(online_.bs.opponent) : L""), D2D1::RectF(x + 30, y + 4, r, y + 26), fmtSmall_.Get(), kText);
        std::wstring exp;
        if (view_.exp[s] >= 0) {  // FIBS experience, beside the name when there is room, else before the rating
            exp = L"exp " + std::to_wstring(view_.exp[s]);
            const float at = x + 30 + textWidth(view_.names[s] + (s == 1 ? personMark(online_.bs.opponent) : L""), fmtSmall_.Get()) + 8;
            if (at + textWidth(exp, fmtSmall_.Get()) < r - 124) {
                text(exp, D2D1::RectF(at, y + 4, r - 120, y + 26), fmtSmall_.Get(), kDim);
                exp.clear();
            } else exp += L"  \u2022  ";
        }
        if (s == 1 && onlineView()) oppNameRect_ = D2D1::RectF(x, y, r - 120, y + 24);
        std::wstring sc = std::to_wstring(view_.score[s]) + L" pts  \u2022  " + std::to_wstring(view_.board.pipCount(s)) + L" pips";
        text(sc, D2D1::RectF(r - 118, y + 4, r, y + 26), fmtSmall_.Get(), kText);
        if (!view_.ratingLine[s].empty()) {
            text(exp + view_.ratingLine[s], D2D1::RectF(x + 30, y + 24, r, y + 42), fmtSmall_.Get(), kDim);
            y += 16;
        }
        y += 34;
    }
    text(view_.cubeText, D2D1::RectF(x, y, r, y + 22), fmt_.Get(), kText);
    y += 30;

    float ds = liftButtons_ > 0 ? 38.f : 46.f;
    if (view_.rolls[0].cant && onlineView()) {  // our roll that couldn't be moved, and theirs since then: side by side
        for (int s = 0; s < 2; ++s) {
            const ShownRoll& roll = view_.rolls[s];
            if (!roll.d[0]) continue;
            const float cx = x + s * (r - x) / 2, d = ds - 18;
            for (int i = 0; i < 2; ++i) drawDie(D2D1::RectF(cx + i * (d + 6), y, cx + i * (d + 6) + d, y + d), roll.d[i], s, false);
            text(s == 0 ? std::wstring(L"You can't move") : roll.cant ? std::wstring(L"They can't move") : view_.names[1],
                 D2D1::RectF(cx, y + d + 1, cx + (r - x) / 2 - 4, y + d + 19), fmtSmall_.Get(), roll.cant ? kSel : kText);
        }
    } else if (!view_.dice.empty()) {
        for (size_t i = 0; i < view_.dice.size(); ++i) {
            float dx = x + i * (ds + 10);
            int side = view_.diceSide >= 0 ? view_.diceSide : int(i);
            drawDie(D2D1::RectF(dx, y, dx + ds, y + ds), view_.dice[i], side, view_.used[i]);
        }
        drawRollOwner(D2D1::RectF(x + 2 * (ds + 10) + 4, y, r, y + ds));
        std::vector<bool> marked(view_.dice.size());  // under each die, the colour of the arrow that uses it
        for (size_t m = 0; m < view_.hint.size(); ++m)
            for (size_t i = 0; i < view_.dice.size(); ++i)
                if (!marked[i] && view_.dice[i] == view_.hint[m].die) {
                    marked[i] = true;
                    const float dx = x + i * (ds + 10);
                    fillRect(D2D1::RectF(dx + 4, y + ds + 4, dx + ds - 4, y + ds + 8), rgb(kHintColours[m % 4]));
                    break;
                }
    } else {
        text(view_.diceNote, D2D1::RectF(x, y + 12, r, y + 34), fmtSmall_.Get(), kDim);
    }
    y += ds + (liftButtons_ > 0 ? 10 : 14);
    text(view_.message, D2D1::RectF(x, y, r, panel_.top + 296 - liftButtons_), fmt_.Get(), kSel);
    if (!view_.hintText.empty())
        drawHintText(D2D1::RectF(x, panel_.top + 350 - liftButtons_, r, panel_.top + 396 - liftButtons_));

    rebuildButtons();
    if (!overlay_ && onlineView() && !liftSwitches_) {  // our record against this opponent
        const std::wstring rec = recordAgainst(online_.bs.opponent);
        text(rec.empty() ? std::wstring(L"First match against ") + view_.names[1] : L"You vs " + view_.names[1] + L": " + rec + L" in matches",
             D2D1::RectF(x, panel_.top + 404, r, panel_.top + 424), fmtSmall_.Get(), kDim);
    }
    for (auto& bt : buttons_)
        if (bt.style != BtnStyle::Overlay && !(overlay_ >= OvNewMatch)) drawButton(bt);
    drawInviteBanner();

    float ly = panel_.top + 488 - liftSwitches_;
    if (histBottom_ - ly < 40) return;  // no room: the chat has it
    text(L"History", D2D1::RectF(x, ly, r, ly + 20), fmtBold_.Get(), kText);
    ly += 24;
    int maxLines = int((histBottom_ - ly - 8) / 17);
    if (maxLines > 0) {
        int start = std::max(0, int(view_.history.size()) - maxLines);
        for (int i = start; i < int(view_.history.size()); ++i) {
            text(view_.history[i], D2D1::RectF(x, ly, r, ly + 17), fmtSmall_.Get(), kDim);
            ly += 17;
        }
    }
}

void App::drawButton(const Button& bt) {
    if (bt.style == BtnStyle::Hidden) return;  // the page draws what is there
    if (bt.style == BtnStyle::Check) {
        const D2D1_RECT_F box = D2D1::RectF(bt.r.left + 1, bt.r.top + 2, bt.r.left + 17, bt.r.top + 18);
        brush_->SetColor(bt.on ? rgb(0x2E5D9F) : rgb(0x2A2C32));
        rt_->FillRoundedRectangle(D2D1::RoundedRect(box, 3, 3), brush_.Get());
        brush_->SetColor(rgb(0x8A8E97));
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(box, 3, 3), brush_.Get(), 1.2f);
        if (bt.on) {
            line(D2D1::Point2F(box.left + 3.5f, box.top + 8.5f), D2D1::Point2F(box.left + 6.8f, box.top + 12), kText, 2);
            line(D2D1::Point2F(box.left + 6.8f, box.top + 12), D2D1::Point2F(box.left + 12.8f, box.top + 4.5f), kText, 2);
        }
        text(bt.label, D2D1::RectF(bt.r.left + 25, bt.r.top + 1, bt.r.right + 10, bt.r.bottom + 2), fmtSmall_.Get(), rgb(bt.enabled ? 0xC0C3CA : 0x6A6D75));
        return;
    }
    if (bt.style == BtnStyle::Chip) {
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(bt.r, 13, 13);
        brush_->SetColor(!bt.enabled ? rgb(0x3A3C42) : bt.on ? rgb(0x2E5D9F) : rgb(0x45484F));
        rt_->FillRoundedRectangle(rr, brush_.Get());
        if (bt.glow) {
            brush_->SetColor(kSel);
            rt_->DrawRoundedRectangle(rr, brush_.Get(), 2.0f);
        }
        text(bt.label, bt.r, fmtSmallCenter_.Get(), !bt.enabled ? rgb(0x6A6D75) : bt.on ? kText : rgb(0xC0C3CA));
        return;
    }
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(bt.r, 6, 6);
    brush_->SetColor(bt.enabled ? kBtn : kBtnOff);
    rt_->FillRoundedRectangle(rr, brush_.Get());
    text(bt.label, bt.r, fmtCenter_.Get(), bt.enabled ? kText : kDim);
}

void App::drawInviteBanner() {
    if (overlay_ || lobbyVisible_ || !lobby_ || lobby_->invitationNames().empty() || online_.inMatch) return;
    float my = by_ + bh_ / 2, bl = board_.left + 40, br = board_.right - 40;
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(bl, my - 30, br, my + 30), 10, 10);
    brush_->SetColor(rgb(0x1B1C20, 0.95f));
    rt_->FillRoundedRectangle(rr, brush_.Get());
    brush_->SetColor(kSel);
    rt_->DrawRoundedRectangle(rr, brush_.Get(), 2.0f);
    std::wstring t = lobby_->invitationTexts().back();
    if (lobby_->invitationNames().size() > 1)
        t += L"  (+" + std::to_wstring(lobby_->invitationNames().size() - 1) + L" more in the lobby)";
    text(t, D2D1::RectF(bl + 16, my - 22, br - 248, my + 22), fmtSmall_.Get(), kText);
    for (auto& bt : buttons_)
        if (bt.id == BTN_INV_ACCEPT || bt.id == BTN_INV_DECLINE) drawButton(bt);
}

void App::drawNewMatchOverlay() {
    D2D1_RECT_F o = D2D1::RectF(board_.left + 10, board_.top + 10, board_.right - 10, board_.bottom - 10);
    fillRect(o, rgb(0x15161A));
    float x = o.left + 30, r = o.right - 20, y = o.top + 22;
    text(L"New match", D2D1::RectF(x, y, r, y + 28), fmtBold_.Get(), kText);
    text(L"Opponent", D2D1::RectF(x, o.top + 66, r, o.top + 88), fmtSmall_.Get(), kDim);
    text(L"Computer strength", D2D1::RectF(x, o.top + 152, r, o.top + 174), fmtSmall_.Get(), kDim);
    if (nmMode_ == Mode::VsComputer) {
        wchar_t buf[200];
        swprintf(buf, 200, L"%ls  \u2022  rating about %d", aiLevelDescription(nmLevel_), int(levelRating(nmLevel_)));
        const float down = (o.right - o.left - 60 - (kAiLevels - 1) * 8) / kAiLevels < 96 ? 20.f : 0.f;  // (two rows of levels)
        text(buf, D2D1::RectF(x, o.top + 216 + down, r, o.top + 238 + down), fmtSmall_.Get(), kHint);
    }
    text(L"Match length (points)", D2D1::RectF(x, o.top + 264, r, o.top + 286), fmtSmall_.Get(), kDim);
    text(L"\u221E = unlimited session (money play)", D2D1::RectF(x, o.top + 330, r, o.top + 350), fmtSmall_.Get(), kDim);
    bool inProgress = match_.phase() != Phase::MatchOver && (match_.gameNumber() > 1 || match_.phase() != Phase::Opening);
    if (inProgress)
        text(L"Starting a new match abandons the one in progress.", D2D1::RectF(x, o.bottom - 98, r, o.bottom - 76),
             fmtSmall_.Get(), rgb(0xFFA94D));
    for (auto& bt : buttons_) drawButton(bt);
}

// Where each heading and option goes: two columns, closer together in a low window.
std::vector<App::OptionPlace> App::optionPlaces() const {
    const float left = std::min(board_.left, panel_.left) + 40, right = std::max(board_.right, panel_.right) - 40, top = board_.top + 58, bottom = board_.bottom - 74;
    const float w = std::min(560.f, (right - left - 44) / 2), head = 32;
    float count[2] = {}, heads[2] = {};
    for (const auto& s : optionSections()) count[s.column] += s.rows.size(), ++heads[s.column];
    float rowH = 52;
    for (int c : {0, 1}) rowH = std::min(rowH, (bottom - top - heads[c] * head) / count[c]);
    std::vector<OptionPlace> places;
    float y[2] = {top, top};
    for (size_t i = 0; i < optionSections().size(); ++i) {
        const auto& s = optionSections()[i];
        const float x = left + s.column * (w + 44);
        float& at = y[s.column];
        places.push_back({int(i), -1, D2D1::RectF(x, at, x + w, at + head)});
        at += head;
        for (int row : s.rows) {
            places.push_back({int(i), row, D2D1::RectF(x, at, x + w, at + rowH)});
            at += rowH;
        }
    }
    return places;
}

void App::drawOptionsOverlay() {
    D2D1_RECT_F o = D2D1::RectF(std::min(board_.left, panel_.left) + 10, board_.top + 10, std::max(board_.right, panel_.right) - 10, board_.bottom - 10);
    fillRect(o, rgb(0x15161A));
    float x = o.left + 30, r = o.right - 20;
    text(L"Options", D2D1::RectF(x, o.top + 18, r, o.top + 46), fmtBold_.Get(), kText);
    for (const OptionPlace& p : optionPlaces()) {
        if (p.row < 0) {
            text(optionSections()[p.section].title, D2D1::RectF(p.r.left, p.r.top, p.r.right, p.r.top + 22), fmtBold_.Get(), kHint);
            brush_->SetColor(rgb(0x3A3C42));
            rt_->DrawLine(D2D1::Point2F(p.r.left, p.r.bottom - 4), D2D1::Point2F(p.r.right, p.r.bottom - 4), brush_.Get(), 1.0f);
            continue;
        }
        const OptionRow& row = optionRows()[p.row];
        const float high = p.r.bottom - p.r.top, under = std::min(22.f, high - 16), over = high < 38 ? 0.f : 2.f;  // closer together in a low window
        text(row.title, D2D1::RectF(p.r.left, p.r.top + over, p.r.right, p.r.top + over + 18), fmtSmall_.Get(), kText);
        const bool greeting = p.row == OPT_GREETING && !greeting_.empty();
        text(greeting ? L"\u201C" + greeting_ + L"\u201D" : std::wstring(row.note), D2D1::RectF(p.r.left, p.r.top + under, p.r.right, p.r.top + under + 16), fmtTinyL_.Get(), greeting && greetingOn_ ? kText : kDim);
    }
    text(L"Changes apply at once and are saved.", D2D1::RectF(o.left + 382, o.bottom - 50, r, o.bottom - 28),
         fmtSmall_.Get(), kDim);
    for (auto& bt : buttons_) drawButton(bt);
}

void App::drawStatsOverlay() {
    D2D1_RECT_F r = D2D1::RectF(board_.left + 10, board_.top + 10, board_.right - 10, board_.bottom - 10);
    fillRect(r, rgb(0x15161A));
    std::string rep = statsFibsPage_ ? fibsStats_.report(true) : stats_.report();
    std::wstring w(rep.begin(), rep.end());
    if (statsFibsPage_)
        w += L"\n\nOpening rolls count one die per player. FIBS chooses its dice on its own server;\n"
             L"these numbers let you check them over time (a few thousand rolls are needed).";
    else
        w += L"\n\nDice log file: " + (dataDir_ / L"dice_log.txt").wstring();
    w += statsFibsPage_ ? L"\n\nL or Tab: this PC's dice.   Click anywhere or press Esc to close."
                        : L"\n\nF or Tab: FIBS dice.   Click anywhere or press Esc to close.";
    text(w, D2D1::RectF(r.left + 16, r.top + 14, r.right - 12, r.bottom - 10), fmtMono_.Get(), kText);
}

void App::drawRecordsOverlay() {
    D2D1_RECT_F r = D2D1::RectF(board_.left + 10, board_.top + 10, board_.right - 10, board_.bottom - 10);
    fillRect(r, rgb(0x15161A));
    auto wl = [](int w, int l) { return std::to_wstring(w) + L"-" + std::to_wstring(l); };
    wchar_t buf[300];
    std::wstring w;
    swprintf(buf, 300, L"RESULTS AGAINST THE COMPUTER\n\nYour local rating: %.1f    Experience: %d\n\n", records_.rating,
             records_.experience);
    w += buf;
    w += L"Level          Rating  Matches   Games   Game win%  Gammons  Backgammons  Points\n";
    w += L"-------------  ------  -------  -------  ---------  -------  -----------  -------\n";
    auto row = [&](const std::wstring& name, const wchar_t* rating, const LevelRecord& x) {
        int g = x.gamesWon + x.gamesLost;
        std::wstring pct = g ? std::to_wstring(int(100.0 * x.gamesWon / g + 0.5)) + L"%" : L"-";
        swprintf(buf, 300, L"%-13ls  %6ls  %7ls  %7ls  %9ls  %7ls  %11ls  %+7d\n", name.c_str(), rating,
                 wl(x.matchesWon, x.matchesLost).c_str(), wl(x.gamesWon, x.gamesLost).c_str(), pct.c_str(),
                 wl(x.gammonsWon, x.gammonsLost).c_str(), wl(x.backgammonsWon, x.backgammonsLost).c_str(),
                 x.pointsWon - x.pointsLost);
        w += buf;
    };
    for (int l = 1; l <= kAiLevels; ++l) {
        std::wstring name = aiLevelName(AiLevel(l));
        if (AiLevel(l) == aiLevel_) name = L"> " + name;
        std::wstring rt = std::to_wstring(int(levelRating(AiLevel(l))));
        row(name, rt.c_str(), records_.level[l]);
    }
    w += L"-------------  ------  -------  -------  ---------  -------  -----------  -------\n";
    row(L"Total", L"", records_.total());
    w += L"\nWon-lost. Only matches and games against the computer count (> marks the current level).\n"
         L"The local rating uses the FIBS formula after each match (unlimited sessions: after each\n"
         L"game). The computer ratings are fixed estimates from 1,000-game tests at each level\n"
         L"(Grandmaster is too slow for that: a guess, a little above World class), so\n"
         L"this rating is only comparable to itself, not to your FIBS rating.\n"
         L"Game > Reset records... starts over.\n\nClick anywhere or press Esc to close.";
    text(w, D2D1::RectF(r.left + 16, r.top + 14, r.right - 12, r.bottom - 10), fmtMono_.Get(), kText);
}

void App::drawFibsOpponents() {
    D2D1_RECT_F o = D2D1::RectF(std::min(board_.left, panel_.left) + 10, board_.top + 10, std::max(board_.right, panel_.right) - 10, board_.bottom - 10);
    fillRect(o, rgb(0x15161A));
    for (auto& h : oppHead_) h = {};
    oppName_.clear();
    const D2D1_COLOR_F green = rgb(0x6FCF8A), red = rgb(0xE07A6E);
    auto wide = [](const std::string& s) { return std::wstring(s.begin(), s.end()); };
    auto wl = [](int w, int l) { return std::to_wstring(w) + L"\u2013" + std::to_wstring(l); };
    const int kind = assistedPage_ ? 1 : 0;
    struct Row {
        std::string name;
        PlayerKind kind = PlayerKind::Person;
        ResultCount r;
        long long last = 0;           // unix time of the latest match
        double r0 = 0, r1 = 0;        // their rating the first and the last time
        int rated = 0;                // matches that moved our rating
        bool now = false, saved = false;  // a match in progress, or one FIBS keeps saved
        int ours = 0, theirs = 0;     // its score
        double up = 0, down = 0;      // our FIBS rating points won and lost against them
    };
    std::map<std::string, Row> byName;
    for (const auto& [name, both] : fibsRecord_.byName) {
        if (!both[kind].matches() && !both[kind].games()) continue;
        Row& w = byName[name];
        w.name = name;
        w.r = both[kind];
        w.kind = kindOf(name);
    }
    if (online_.inMatch && online_.assisted == assistedPage_) {
        Row& w = byName[online_.opponent];
        if (w.name.empty()) {
            w.name = online_.opponent;
            w.kind = kindOf(online_.opponent);
        }
        w.now = true;
        w.ours = online_.bs.score[0];
        w.theirs = online_.bs.score[1];
    }
    for (const auto& m : matchHist_) {  // oldest first
        auto it = byName.find(m.opp);
        if (it == byName.end() || m.assisted != assistedPage_) continue;
        Row& w = it->second;
        w.last = std::max(w.last, m.t);
        (m.change >= 0 ? w.up : w.down) += std::fabs(m.change);
        w.rated += m.change != 0;
        if (m.oppRating > 0) {
            if (w.r0 <= 0) w.r0 = m.oppRating;
            w.r1 = m.oppAfter;
        }
    }
    for (const auto& g : gameHist_)
        if (auto it = byName.find(g.opp); it != byName.end() && g.assisted == assistedPage_) it->second.last = std::max(it->second.last, g.t);
    bool open = false;  // some match has no result yet
    for (auto& [name, w] : byName) {
        if (auto s = oppSeen_.find(name); s != oppSeen_.end()) {
            if (w.r0 <= 0) w.r0 = s->second.first;
            if (w.r1 <= 0) w.r1 = s->second.latest;
            if (w.now) w.last = std::max(w.last, s->second.last);
            else if (s->second.unfinished) {
                w.saved = true;
                w.ours = s->second.ours;
                w.theirs = s->second.theirs;
            }
        }
        // FIBS's own number, whenever they are online
        if (auto it = who_.find(name); it != who_.end() && it->second.rating > 0) w.r1 = it->second.rating;
        if (w.r0 <= 0 && !w.r.matches()) w.r0 = w.r1;  // no finished match yet: the one they have now
        open = open || w.now || w.saved;
    }
    float x = o.left + 24, r = o.right - 20, y = o.top + 14;
    std::wstring title = account_.empty() ? std::wstring(L"FIBS results") : L"FIBS results  \u2022  " + wide(account_);
    if (!ratingHist_.empty()) {
        wchar_t rb[60];
        swprintf(rb, 60, L"  \u2022  rating %.2f", ratingHist_.back().rating);
        title += rb;
    }
    text(title, D2D1::RectF(x, y, r - 390, y + 28), fmtBold_.Get(), kText);
    y += 36;
    wchar_t buf[300];
    // ---- totals
    ResultCount people, bots, all;  // bots: also whoever FIBS lists as computer_player, computer_assisted or GNU_2PLY_BOT (PlayerKind keeps them apart)
    for (const auto& [n, w] : byName) {
        (w.kind == PlayerKind::Person ? people : bots) += w.r;
        all += w.r;
    }
    struct Tot { const wchar_t* who; const ResultCount* c; };
    const Tot tots[] = {{L"People", &people}, {L"Bots", &bots}, {L"All", &all}};
    const float tc[] = {x, x + 90, x + 160, x + 270, x + 340, x + 450, x + 530, x + 650};
    const wchar_t* th[] = {L"Totals", L"Matches", L"Match win rate", L"Games", L"Game win rate", L"Points", L"Gammons, BG", L"Rating"};
    for (int i = 0; i < 8; ++i) text(th[i], D2D1::RectF(tc[i], y, tc[i] + 118, y + 18), fmtSmall_.Get(), kDim);
    y += 19;
    for (const Tot& t : tots) {
        const ResultCount& c = *t.c;
        if (!c.matches() && !c.games()) continue;
        const bool sum = t.c == &all;
        if (sum) {  // the total stands apart, under a line
            y += 3;
            fillRect(D2D1::RectF(x, y, r, y + 1.5f), rgb(0x8A8F99));
            y += 4;
        }
        auto cell = [&](int i, const std::wstring& s, D2D1_COLOR_F col) {
            text(s, D2D1::RectF(tc[i], y, tc[i] + 118, y + 18), fmtSmall_.Get(), col);
        };
        cell(0, t.who, sum ? kHint : kText);
        cell(1, wl(c.matchesWon, c.matchesLost), kText);
        cell(2, winRateText(c.matchesWon, c.matchesLost), kText);
        cell(3, wl(c.gamesWon, c.gamesLost), kText);
        cell(4, winRateText(c.gamesWon, c.gamesLost), kText);
        cell(5, wl(c.pointsWon, c.pointsLost), kText);
        if (c.gammonGames) cell(6, wl(c.gammonsWon, c.gammonsLost) + L", " + wl(c.backgammonsWon, c.backgammonsLost), kText);
        if (c.ratedMatches) {
            swprintf(buf, 300, L"%+.1f", c.ratingPoints);
            cell(7, buf, c.ratingPoints >= 0 ? green : red);
        }
        y += 18;
    }
    y += 12;
    // ---- one row per opponent, sorted by the heading clicked
    std::vector<const Row*> rows;
    for (const auto& [n, w] : byName) rows.push_back(&w);
    auto winRate = [](const Row* w) { return w->r.matches() ? double(w->r.matchesWon) / w->r.matches() : -1.0; };
    // rating points per rated match, and points won less points lost per game
    auto perMatch = [](const Row* w) { return w->rated ? (w->up - w->down) / w->rated : -1e9; };
    auto perGame = [](const Row* w) { return w->r.games() ? double(w->r.pointsWon - w->r.pointsLost) / w->r.games() : -1e9; };
    auto value = [&](const Row* w) -> double {
        switch (oppSort_) {
            case 1: return double(w->last);
            case 2: return w->r0;
            case 3: return w->r1;
            case 4: return w->r.matches();
            case 5: return winRate(w);
            case 6: return w->r.games();
            case 7: return perGame(w);
            case 8: return w->up;
            case 9: return w->down;
            case 10: return w->up - w->down;
            default: return perMatch(w);
        }
    };
    std::stable_sort(rows.begin(), rows.end(), [&](const Row* a, const Row* b) {
        if (oppSort_ == 0) {
            int c = _stricmp(a->name.c_str(), b->name.c_str());
            return oppSortDesc_ ? c > 0 : c < 0;
        }
        double va = value(a), vb = value(b);
        return oppSortDesc_ ? va > vb : va < vb;
    });
    // people first, then the bots, each under a heading (nullptr) and sorted in themselves
    const auto firstBot = std::stable_partition(rows.begin(), rows.end(), [](const Row* w) { return w->kind == PlayerKind::Person; });
    const int humans = int(firstBot - rows.begin()), machines = int(rows.end() - firstBot);
    if (machines) rows.insert(firstBot, nullptr);
    if (humans) rows.insert(rows.begin(), nullptr);
    // widths at the smallest window; wider windows spread them
    const float cw[kOppCols] = {158, 80, 50, 56, 66, 168, 66, 58, 50, 50, 50, 64};
    float cx[kOppCols + 1] = {x}, total = 0;
    for (float w : cw) total += w;
    const float spread = std::clamp((r - x) / total, 0.9f, 1.25f);
    for (int c = 0; c < kOppCols; ++c) cx[c + 1] = cx[c] + cw[c] * spread;
    const wchar_t* heads[kOppCols] = {L"Opponent", L"Last played", L"First", L"Latest", L"Matches", L"Win rate", L"Games", L"Pts/game", L"Won", L"Lost", L"Net", L"Per match"};
    text(L"Their rating", D2D1::RectF(cx[2], y - 13, cx[4], y + 3), fmtTinyL_.Get(), kDim);
    text(L"My rating points", D2D1::RectF(cx[8], y - 13, r, y + 3), fmtTinyL_.Get(), kDim);
    for (int c = 0; c < kOppCols; ++c) {
        std::wstring h = heads[c];
        if (c == oppSort_) h += oppSortDesc_ ? L" \u25BE" : L" \u25B4";
        oppHead_[c] = D2D1::RectF(cx[c], y, cx[c + 1] - 4, y + 18);
        text(h, oppHead_[c], fmtSmall_.Get(), c == oppSort_ ? kText : kDim);
    }
    y += 20;
    fillRect(D2D1::RectF(x, y, r, y + 1), rgb(0x3A3D44));
    y += 4;
    if (rows.empty())
        text(assistedPage_ ? L"No matches with suggestions on this account." : L"No FIBS matches played by hand on this account yet.",
             D2D1::RectF(x, y + 6, r, y + 26), fmtSmall_.Get(), kDim);
    const float rowH = 20;
    const int fit = std::max(1, int((o.bottom - (open ? 52 : 34) - y) / rowH)), n = int(rows.size());
    oppScroll_ = std::clamp(oppScroll_, 0, std::max(0, n - fit));
    for (int i = oppScroll_; i < n && i < oppScroll_ + fit; ++i, y += rowH) {
        if (!rows[i]) {
            const bool first = i == 0 && humans;
            text(first ? L"People (" + std::to_wstring(humans) + L")" : L"Bots (" + std::to_wstring(machines) + L")", D2D1::RectF(x, y + 1, r, y + rowH), fmtSmall_.Get(), kHint);
            fillRect(D2D1::RectF(x + 90, y + rowH / 2, r, y + rowH / 2 + 1), rgb(0x3A3D44));
            continue;
        }
        const Row& w = *rows[i];
        auto cell = [&](int c, const std::wstring& s, D2D1_COLOR_F col) {
            text(s, D2D1::RectF(cx[c], y + 1, cx[c + 1] - 6, y + rowH), fmtSmall_.Get(), col);
        };
        if ((i & 1) == 0) fillRect(D2D1::RectF(x - 6, y, r, y + rowH), rgb(0x1C1E23));
        cell(0, wide(w.name) + personMark(w.name), kText);
        oppName_.push_back({D2D1::RectF(cx[0] - 6, y, cx[1] - 6, y + rowH), w.name});
        if (w.last) {
            time_t t = time_t(w.last);
            tm d{};
            localtime_s(&d, &t);
            swprintf(buf, 300, L"%04d-%02d-%02d", d.tm_year + 1900, d.tm_mon + 1, d.tm_mday);
            cell(1, buf, kDim);
        }
        if (w.r0 > 0) {
            swprintf(buf, 300, L"%.0f", w.r0);
            cell(2, buf, kDim);
        }
        if (w.r1 > 0) {
            swprintf(buf, 300, L"%.0f", w.r1);
            cell(3, buf, kDim);
        }
        const std::wstring mark = w.now || w.saved ? L" *" : L"";
        if (!w.r.matches() && !mark.empty()) {
            cell(4, L"0\u20130" + mark, kText);
            text((w.now ? L"in progress, " : L"saved at ") + wl(w.ours, w.theirs), D2D1::RectF(cx[5], y + 1, cx[6] - 6, y + rowH), fmtSmall_.Get(), kDim);
        }
        if (w.r.matches()) {
            cell(4, wl(w.r.matchesWon, w.r.matchesLost) + mark, kText);
            // bar: filled to the win share, a mark at 50%, the 95% range as a thin line
            const float bw = 70, bx = cx[5], by = y + rowH / 2 - 4;
            const double p = winRate(&w);
            const bool bar = w.r.matches() >= 5;  // (fewer say nothing yet: the number alone)
            if (bar) {
                fillRect(D2D1::RectF(bx, by, bx + bw, by + 8), rgb(0x2E3036));
                fillRect(D2D1::RectF(bx, by, bx + float(bw * p), by + 8), p >= 0.5 ? rgb(0x4CAF6A) : rgb(0xC9564B));
                double m = 1.96 * std::sqrt(p * (1 - p) / w.r.matches());
                fillRect(D2D1::RectF(bx + bw * float(std::max(0.0, p - m)), by + 3.5f, bx + bw * float(std::min(1.0, p + m)), by + 4.5f),
                         rgb(0xFFFFFF, 0.8f));
                fillRect(D2D1::RectF(bx + bw / 2 - 0.5f, by - 2, bx + bw / 2 + 0.5f, by + 10), rgb(0xD0D0D0));
            }
            swprintf(buf, 300, L"%.0f%%", p * 100);
            text(bar ? winRateText(w.r.matchesWon, w.r.matchesLost) : std::wstring(buf),
                 D2D1::RectF(bar ? bx + bw + 8 : bx, y + 1, cx[6] - 6, y + rowH), fmtSmall_.Get(), kDim);
        }
        if (w.r.games()) {
            cell(6, wl(w.r.gamesWon, w.r.gamesLost), kDim);
            swprintf(buf, 300, L"%+.2f", perGame(&w));
            cell(7, buf, w.r.pointsWon >= w.r.pointsLost ? green : red);
        }
        if (w.up + w.down > 0) {
            swprintf(buf, 300, L"+%.1f", w.up);
            cell(8, buf, w.up > 0 ? green : kDim);
            swprintf(buf, 300, L"\u2212%.1f", w.down);
            cell(9, buf, w.down > 0 ? red : kDim);
            swprintf(buf, 300, L"%+.1f", w.up - w.down);
            cell(10, buf, w.up >= w.down ? green : red);
            swprintf(buf, 300, L"%+.2f", perMatch(&w));
            cell(11, buf, w.up >= w.down ? green : red);
        }
    }
    std::wstring foot = L"Click a heading to sort, or a name to mark a friend, block, or write a note. Win rate bars appear from 5 matches (thin line: 95% range). Tab: Progress page. Esc: close.";
    if (n > fit)
        foot = L"Rows " + std::to_wstring(oppScroll_ + 1) + L"\u2013" + std::to_wstring(oppScroll_ + fit) + L" of " + std::to_wstring(n) +
               L" (mouse wheel or arrow keys).  " + foot;
    if (open)
        text(L"* A match is not finished. FIBS changes your rating and adds the match length to your experience only when a match ends.",
             D2D1::RectF(x, o.bottom - 42, r, o.bottom - 24), fmtTinyL_.Get(), kDim);
    text(foot, D2D1::RectF(x, o.bottom - 24, r, o.bottom - 6), fmtTinyL_.Get(), kDim);
}

// Blue arrows for the recommended play (from the start of the turn).
// "Suggestion:  8/5  6/5", each move in its colour.
void App::drawHintText(D2D1_RECT_F r) {
    const std::wstring& s = view_.hintText;
    ComPtr<IDWriteTextLayout> t;
    if (view_.hint.empty() || FAILED(dw_->CreateTextLayout(s.c_str(), UINT32(s.size()), fmtSmall_.Get(), r.right - r.left, r.bottom - r.top, t.GetAddressOf()))) {
        text(s, r, fmtSmall_.Get(), kHint);
        return;
    }
    t->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    size_t at = s.find(L"  ");
    for (int i = 0; at != std::wstring::npos; ++i) {
        const size_t end = s.find(L"  ", at + 2);
        ComPtr<ID2D1SolidColorBrush> b;
        rt_->CreateSolidColorBrush(rgb(kHintColours[i % 4]), b.GetAddressOf());
        const DWRITE_TEXT_RANGE range{UINT32(at + 2), UINT32((end == std::wstring::npos ? s.size() : end) - at - 2)};
        t->SetDrawingEffect(b.Get(), range);
        t->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, range);
        at = end;
    }
    brush_->SetColor(kHint);
    rt_->DrawTextLayout(D2D1::Point2F(r.left, r.top), t.Get(), brush_.Get());
}

void App::drawHint() {
    if (view_.hint.empty()) return;
    float innerT = by_ + frameY_, innerB = by_ + bh_ - frameY_;
    float barX = bx_ + frameX_ + 6 * colW_, trayX = barX + barW_ + 6 * colW_;
    auto center = [&](int mp) {
        if (mp == kBar) return D2D1::Point2F(barX + barW_ / 2, (innerT + innerB) / 2);
        if (mp == kOff) return D2D1::Point2F((trayX + bx_ + bw_) / 2, (innerT + innerB) / 2);
        int p0 = toDisplay(view_.hintSide, mp);
        float x = pointX(p0) + colW_ / 2;
        return D2D1::Point2F(x, pointTop(p0) ? innerT + ph_ * 0.55f : innerB - ph_ * 0.55f);
    };
    // Moves by the same checker share a lane, so its arrows join up; another checker gets a lane of its own,
    // which keeps arrows from the same point (and all four of a double) apart.
    const auto& hint = view_.hint;
    const int n = int(hint.size());
    std::vector<int> lane(n, -1), next(n, -1);
    int lanes = 0;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i && lane[i] < 0; ++j)
            if (next[j] < 0 && hint[j].to == hint[i].from) {
                next[j] = i;
                lane[i] = lane[j];
            }
        if (lane[i] < 0) lane[i] = lanes++;
    }
    for (int i = 0; i < n; ++i) {
        const float off = lane[i] - (lanes - 1) / 2.f;
        D2D1_POINT_2F a = center(hint[i].from), b = center(hint[i].to);
        a.x += 17 * off; b.x += 17 * off;
        a.y += 24 * off; b.y += 24 * off;
        const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
        const float ux = len > 1 ? dx / len : 0, uy = len > 1 ? dy / len : 0;
        if (next[i] >= 0 && len > 30) b = D2D1::Point2F(b.x - 13 * ux, b.y - 13 * uy);  // up to the number that follows
        // a light edge, a dark one, then the colour: that shows on every board
        const std::pair<D2D1_COLOR_F, float> coats[] = {{rgb(0xFFFFFF, 0.85f), 5.5f}, {rgb(0x10131A), 3.f}, {rgb(kHintColours[i % 4]), 0.f}};
        for (const auto& [colour, extra] : coats) {
            brush_->SetColor(colour);
            rt_->DrawLine(a, b, brush_.Get(), 3.5f + extra);
            if (len > 1)  // the arrow head
                for (float side : {-1.0f, 1.0f})
                    rt_->DrawLine(b, D2D1::Point2F(b.x - 15 * ux - side * 9 * uy, b.y - 15 * uy + side * 9 * ux), brush_.Get(), 3.5f + extra);
            rt_->FillEllipse(D2D1::Ellipse(a, 9 + extra / 2, 9 + extra / 2), brush_.Get());
        }
        text(std::to_wstring(i + 1), D2D1::RectF(a.x - 10, a.y - 10, a.x + 10, a.y + 9), fmtSmallCenter_.Get(), rgb(0x10131A));  // the order
    }
}

// A picture of the window in picture.bmp in the data folder (tests ask for it; it also works while the
// display is off, when Windows shows nothing of the window's own drawing).
void App::savePicture() {
    auto drop = [&] { rt_.Reset(); hwndRt_.Reset(); brush_.Reset(); gradW_.Reset(); gradB_.Reset(); };
    drop();
    RECT rc;
    GetClientRect(hwnd_, &rc);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), rc.right, -rc.bottom, 1, 32, BI_RGB};
    void* bits = nullptr;
    HDC mem = CreateCompatibleDC(nullptr);
    if (HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0)) {
        HGDIOBJ old = SelectObject(mem, bmp);
        printDc_ = mem;
        paint();
        printDc_ = nullptr;
        GdiFlush();
        DWORD size = DWORD(rc.right) * rc.bottom * 4, head = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
        BITMAPFILEHEADER fh{0x4D42, head + size, 0, 0, head};
        std::ofstream f(dataDir_ / L"picture.bmp", std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(&fh), sizeof fh);
        f.write(reinterpret_cast<const char*>(&bi.bmiHeader), sizeof bi.bmiHeader);
        f.write(static_cast<const char*>(bits), size);
        SelectObject(mem, old);
        DeleteObject(bmp);
    }
    DeleteDC(mem);
    {   // where the buttons are, for the test that no two overlap
        std::ofstream b(dataDir_ / L"buttons.txt", std::ios::trunc);
        for (const Button& x : buttons_) b << x.id << ' ' << x.r.left << ' ' << x.r.top << ' ' << x.r.right << ' ' << x.r.bottom << ' ' << x.enabled << ' ' << toUtf8(x.label) << '\n';
    }
    {   // the rolls known, for the tests: side, dice, still theirs, can't move, checkers waiting; then what the dice area shows
        std::ofstream b(dataDir_ / L"rolls.txt", std::ios::trunc);
        for (int s = 0; s < 2; ++s)
            if (const ShownRoll& r = view_.rolls[s]; r.d[0]) b << s << ' ' << r.d[0] << r.d[1] << ' ' << rollLive(r) << ' ' << r.cant << ' ' << rollHeld_ << '\n';
        b << "dice ";
        for (int d : view_.dice) b << d;
        b << ' ' << view_.diceSide << '\n';
        b << "hint " << toUtf8(view_.hintText) << '\n';
        for (const Move& m : view_.hint) b << "arrow " << int(m.from) << ' ' << int(m.to) << '\n';
    }
    drop();  // the window's own drawing is set up again at the next paint
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::paint() {
    updateDock();
    createDeviceResources();
    if (!rt_) return;
    rt_->BeginDraw();
    rt_->Clear(kBg);
    buildView();
    // Animate whenever the shown board changes (local or online, any player).
    bool online = onlineView();
    std::string diceKey;
    for (int d : view_.dice) diceKey += char('0' + d);
    if (!diceKey.empty()) diceKey += char('a' + view_.diceSide);
    const bool quiet = overlay_ == OvReplay || !haveShown_ || online != shownOnline_;
    if (!quiet && !diceKey.empty() && diceKey != soundDice_) play(Sound::Dice);
    soundDice_ = diceKey;
    // a roll is seen before its checkers move; our own turn never waits for it
    const ULONGLONG rolledAt = std::max(view_.rolls[0].at, view_.rolls[1].at), rolledFor = GetTickCount64() - rolledAt;
    rollHeld_ = !quiet && rolledAt && rolledFor < rollHold() && !view_.ts && !(view_.board == shownBoard_);
    if (rollHeld_) view_.board = shownBoard_;
    if (rolledAt && rolledFor < rollHold()) SetTimer(hwnd_, TIMER_ROLL, UINT(rollHold() - rolledFor) + 5, nullptr);
    if (!haveShown_ || online != shownOnline_) {
        shownBoard_ = view_.board;
        soundDice_ = diceKey;
        haveShown_ = true;
        shownOnline_ = online;
        flights_.clear();
    } else if (!(view_.board == shownBoard_)) {
        startAnimation(shownBoard_, view_.board);
        shownBoard_ = view_.board;
    }
    if (animating() && float(GetTickCount64() - animStart_) >= animEnd_) flights_.clear();
    if (animating()) view_.board = restBoard_;
    if (boardFits_ && overlay_ != OvCard) {  // the edge that can be dragged
        brush_->SetColor(edge_ ? kSel : rgb(0x6A6E78));
        const float gx = panelLeft_ ? panel_.right + 5 : panel_.left - 5, gy = (panel_.top + panel_.bottom) / 2;
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(gx - 1.5f, gy - 22, gx + 1.5f, gy + 22), 1.5f, 1.5f), brush_.Get());
    }
    drawBrand();
    drawBoard();
    drawHighlights();
    const int liftSide = drag_.side >= 0 ? drag_.side : view_.ts ? view_.ts->side() : -1;
    const bool lifted = drag_.from >= 0 && drag_.moved && liftSide >= 0 && view_.board.p[liftSide][drag_.from] > 0;
    const Board whole = view_.board;
    if (lifted) --view_.board.p[liftSide][drag_.from];
    drawCheckers();
    view_.board = whole;
    if (animating()) drawFlights();
    drawHint();
    if (overlay_ != OvCard) drawParty();
    if (lifted) drawChecker(drag_.at.x, drag_.at.y, liftSide, 0, -1, 1);
    if (boardPage()) {
        rebuildButtons();
        if (overlay_ == OvWatch) drawWatchPanel();
        else if (overlay_ == OvQuiz) drawQuizPanel();
        else if (overlay_ == OvSetup) drawSetupPanel();
        else drawReplayPanel();
    } else drawPanel();
    if (dockShown_ && !boardPage()) {
        float x = panel_.left + 14, r = panel_.right - 10, y = dockTop_;
        if (!conn_.active())
            text(reconnecting() ? L"reconnecting..." : L"not connected", D2D1::RectF(r - 96, y + 4, r, y + 22), fmtSmall_.Get(), rgb(0xFFA94D));
        // who reads what is typed below
        const float ly = panel_.bottom - 10 - 28 - 19;
        const std::wstring opp = widenName(online_.bs.opponent);
        text(dockPublic_ ? (publicMuted() ? L"Public chat is muted" : L"To EVERYONE on FIBS:") : opp.empty() ? L"To your opponent:" : L"To " + opp + L":",
             D2D1::RectF(x - 2, ly, r, ly + 18), fmtSmall_.Get(), dockPublic_ ? rgb(0xC0B4FF) : kText);
    }
    if (overlay_ == OvStats) drawStatsOverlay();
    else if (overlay_ == OvRecords) drawRecordsOverlay();
    else if (overlay_ == OvNewMatch) drawNewMatchOverlay();
    else if (overlay_ == OvCard) drawCard();
    else if (overlay_ == OvFibsRecord) drawFibsRecordOverlay();
    else if (overlay_ == OvOptions) drawOptionsOverlay();
    else if (overlay_ == OvBoards) drawBoardsOverlay();
    else if (overlay_ == OvPicker) drawPicker();
    else if (overlay_ == OvMatches) drawMatches();
    else if (overlay_ == OvMistakes) drawMistakes();
    else if (overlay_ == OvGuide) drawGuide();
    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        rt_.Reset();
        hwndRt_.Reset();
        brush_.Reset();
        gradW_.Reset();
        gradB_.Reset();
    }
}

// ------------------------------------------------------------------ FIBS results: page tabs and progress page
void App::drawFibsRecordOverlay() {
    D2D1_RECT_F o = D2D1::RectF(std::min(board_.left, panel_.left) + 10, board_.top + 10, std::max(board_.right, panel_.right) - 10, board_.bottom - 10);
    if (resultsPage_ == 1) {
        drawFibsOpponents();
    } else if (resultsPage_ == 2) {
        fillRect(o, rgb(0x15161A));
        drawPerformance(o);
    } else {
        fillRect(o, rgb(0x15161A));
        drawFibsProgress(o);
    }
    if (resultsPage_ == 1) resultsTab_[2] = D2D1::RectF(0, 0, 0, 0);
    if (resultsPage_ != 0) resultsTab_[3] = D2D1::RectF(0, 0, 0, 0);
    // tabs, top right
    const wchar_t* names[3] = {L"Progress", L"Opponents", L"Performance"};
    float tx = o.right - 20 - 3 * 104;
    for (int i = 0; i < 3; ++i) {
        D2D1_RECT_F t = D2D1::RectF(tx + i * 104, o.top + 12, tx + i * 104 + 98, o.top + 38);
        resultsTab_[i == 2 ? 5 : i] = t;
        bool on = resultsPage_ == i;
        fillRect(t, on ? rgb(0x2D6CDF) : rgb(0x2A2C32));
        text(names[i], t, fmtSmallCenter_.Get(), on ? rgb(0xFFFFFF) : kDim);
    }
    // matches by hand or with suggestions: never mixed, and only asked once there are both
    resultsTab_[4] = D2D1::RectF(0, 0, 0, 0);
    if (assistedPage_ || anyAssisted()) {
        D2D1_RECT_F t = D2D1::RectF(tx - 160, o.top + 12, tx - 12, o.top + 38);
        resultsTab_[4] = t;
        fillRect(t, assistedPage_ ? rgb(0x2D6CDF) : rgb(0x2A2C32));
        text(assistedPage_ ? L"With suggestions (M)" : L"Played by hand (M)", t, fmtSmallCenter_.Get(), assistedPage_ ? rgb(0xFFFFFF) : kDim);
    }
}

void App::drawFibsProgress(D2D1_RECT_F o) {
    const D2D1_COLOR_F green = rgb(0x6FCF8A), red = rgb(0xE07A6E), greenBar = rgb(0x4CAF6A), redBar = rgb(0xC9564B);
    wchar_t buf[300];
    float x = o.left + 24, r = o.right - 20, y = o.top + 14;
    text(account_.empty() ? std::wstring(L"FIBS results")
                          : L"FIBS results  \u2022  " + std::wstring(account_.begin(), account_.end()),
         D2D1::RectF(x, y, r - 390, y + 28), fmtBold_.Get(), kText);
    y += 38;
    if (account_.empty() || (ratingHist_.empty() && matchHist_.empty())) {
        text(L"No rating history for this account yet. It is recorded from the next login on.",
             D2D1::RectF(x, y, r, y + 20), fmtSmall_.Get(), kDim);
        return;
    }
    long long now = (long long)time(nullptr);
    auto ratingAt = [&](long long t, double fallback) {  // the last rating known at time t
        double v = fallback;
        for (const auto& p : ratingHist_) {
            if (p.t > t) break;
            v = p.rating;
        }
        return v;
    };
    double cur = ratingHist_.empty() ? 0 : ratingHist_.back().rating;
    double start = ratingHist_.empty() ? 0 : ratingHist_.front().rating;
    double peak = start;
    long long peakT = ratingHist_.empty() ? 0 : ratingHist_.front().t;
    for (const auto& p : ratingHist_)
        if (p.rating > peak) { peak = p.rating; peakT = p.t; }
    int exp = ratingHist_.empty() ? 0 : ratingHist_.back().exp;
    // today (local midnight) and the last 7 days
    time_t tt = time_t(now);
    tm lt{};
    localtime_s(&lt, &tt);
    lt.tm_hour = lt.tm_min = lt.tm_sec = 0;
    long long midnight = (long long)mktime(&lt);
    long long weekAgo = now - 7 * 86400;
    double ratingToday = ratingAt(midnight, start), ratingWeek = ratingAt(weekAgo, start);
    int nToday = 0, nWeek = 0;
    // the matches of the page shown: playing time and rating gained
    double apChange = 0;
    long long apSecs = 0;
    int apN = 0, apWon = 0;
    double apExpected = 0;
    int apExpN = 0;
    for (const auto& m : matchHist_) {
        if (m.t >= midnight) ++nToday;
        if (m.t >= weekAgo) ++nWeek;
        if (m.assisted != assistedPage_) continue;
        ++apN;
        apWon += m.won;
        apChange += m.change;
        apSecs += m.seconds;
        if (m.expected > 0) { apExpected += m.expected; ++apExpN; }
    }
    // ---- tiles
    struct Tile { std::wstring label, value, sub; D2D1_COLOR_F col; };
    auto signedCol = [&](double v) { return v > 0.005 ? green : v < -0.005 ? red : kText; };
    auto dateText = [](long long t) {
        time_t tt2 = time_t(t);
        tm d{};
        localtime_s(&d, &tt2);
        static const wchar_t* mon[] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
        wchar_t b[40];
        swprintf(b, 40, L"%d %ls", d.tm_mday, mon[d.tm_mon]);
        return std::wstring(b);
    };
    std::vector<Tile> tiles;
    swprintf(buf, 300, L"%.2f", cur);
    std::wstring v1 = buf;
    swprintf(buf, 300, L"started at %.2f (%+.1f)", start, cur - start);
    tiles.push_back({L"Rating", v1, buf, kText});
    swprintf(buf, 300, L"%.2f", peak);
    tiles.push_back({L"Peak", buf, L"on " + dateText(peakT), kText});
    swprintf(buf, 300, L"%+.1f", cur - ratingToday);
    std::wstring v3 = buf;
    swprintf(buf, 300, L"%d match%ls", nToday, nToday == 1 ? L"" : L"es");
    tiles.push_back({L"Today", v3, buf, signedCol(cur - ratingToday)});
    swprintf(buf, 300, L"%+.1f", cur - ratingWeek);
    std::wstring v4 = buf;
    swprintf(buf, 300, L"%d match%ls", nWeek, nWeek == 1 ? L"" : L"es");
    tiles.push_back({L"Last 7 days", v4, buf, signedCol(cur - ratingWeek)});
    std::wstring v5 = std::to_wstring(exp);
    if (exp < 400) swprintf(buf, 300, L"changes \u00D7%.2f until 400", 2.0 - exp / 400.0);
    else swprintf(buf, 300, L"normal gains (400+)");
    tiles.push_back({L"Experience", v5, buf, kText});
    if (apSecs > 600) {
        double perHour = apChange / (apSecs / 3600.0);
        swprintf(buf, 300, L"%+.1f", perHour);
        std::wstring v6 = buf;
        swprintf(buf, 300, L"over %.1f h of play", apSecs / 3600.0);
        tiles.push_back({L"Rating per hour", v6, buf, signedCol(perHour)});
    } else {
        tiles.push_back({L"Rating per hour", L"\u2013", L"after 10 min of play", kDim});
    }
    {
        float gap = 8, tw = (r - x - gap * (tiles.size() - 1)) / tiles.size();
        for (size_t i = 0; i < tiles.size(); ++i) {
            float tx = x + i * (tw + gap);
            fillRect(D2D1::RectF(tx, y, tx + tw, y + 62), rgb(0x202227));
            text(tiles[i].label, D2D1::RectF(tx + 10, y + 5, tx + tw - 4, y + 21), fmtTinyL_.Get(), kDim);
            text(tiles[i].value, D2D1::RectF(tx + 10, y + 19, tx + tw - 4, y + 44), fmtBold_.Get(), tiles[i].col);
            text(tiles[i].sub, D2D1::RectF(tx + 10, y + 43, tx + tw - 4, y + 60), fmtTinyL_.Get(), kDim);
        }
        y += 74;
    }
    // ---- the matches shown in the charts: the latest ones that fit
    float axisW = 52;
    const bool perHour = progressPerHour_;
    const D2D1_COLOR_F hourCol = rgb(0xE8A23C), ratingCol = rgb(0x6FA8FF);
    float cx0 = x + axisW, cx1 = perHour ? r - 44 : r;  // rating per hour has its own scale on the right
    int maxN = std::max(10, int((cx1 - cx0) / 5));
    size_t n = matchHist_.size(), first = n > size_t(maxN) ? n - size_t(maxN) : 0;
    size_t shown = n - first;
    float bottomBlock = 122;  // stats lines and footer under the charts
    float barsH = 70;
    float lineTop = y + 20, lineBot = o.bottom - bottomBlock - barsH - 34;
    if (lineBot - lineTop < 80) lineBot = lineTop + 80;
    swprintf(buf, 300, shown < n ? L"Rating after each match  (latest %zu of %zu matches)" : n == 1 ? L"Rating after each match  (1 match)" : L"Rating after each match  (%zu matches)", shown, n);
    // rating per hour of play, for the matches shown
    std::vector<double> hourly;
    if (perHour) {
        std::vector<bg::TimedMatch> tm;
        for (const auto& m : matchHist_) tm.push_back({m.assisted == assistedPage_, m.seconds, m.change});
        hourly = bg::ratingPerHour(tm, 3600);
        hourly.erase(hourly.begin(), hourly.begin() + first);
        // legend
        auto key = [&](float kx, D2D1_COLOR_F c, const wchar_t* t, float to) {
            fillRect(D2D1::RectF(kx, y + 8, kx + 16, y + 11), c);
            text(t, D2D1::RectF(kx + 22, y, to, y + 18), fmtSmall_.Get(), kText);
        };
        key(x, ratingCol, L"Rating (left)", x + 130);
        if (!hourly.empty() && !std::isnan(hourly.back()))
            swprintf(buf, 300, L"Rating per hour (right), last 60 min of play: now %+.1f", hourly.back());
        else
            swprintf(buf, 300, L"Rating per hour (right): shown after 60 min of play");
        key(x + 130, hourCol, buf, r - 110);
    } else {
        text(buf, D2D1::RectF(x, y, r - 110, y + 18), fmtSmall_.Get(), kText);
    }
    {
        D2D1_RECT_F b = D2D1::RectF(r - 100, y, r, y + 18);
        resultsTab_[3] = b;
        fillRect(b, perHour ? rgb(0x2D6CDF) : rgb(0x2A2C32));
        text(L"Per hour (H)", b, fmtSmallCenter_.Get(), perHour ? rgb(0xFFFFFF) : kDim);
    }
    // rating before the first match shown, then after each
    std::vector<double> pts;
    long long firstT = shown ? matchHist_[first].t - std::max(1, matchHist_[first].seconds) : now;
    pts.push_back(ratingAt(firstT, start));
    for (size_t i = first; i < n; ++i) {
        long long until = i + 1 < n ? matchHist_[i + 1].t - std::max(1, matchHist_[i + 1].seconds) : now;
        double base = pts.back() + matchHist_[i].change;
        pts.push_back(ratingAt(until, base));
    }
    if (shown == 0) pts.push_back(cur);
    double lo = *std::min_element(pts.begin(), pts.end()), hi = *std::max_element(pts.begin(), pts.end());
    if (hi - lo < 20) { double c = (hi + lo) / 2; lo = c - 10; hi = c + 10; }
    double pad = (hi - lo) * 0.08;
    lo -= pad;
    hi += pad;
    auto py = [&](double v) { return float(lineBot - (v - lo) / (hi - lo) * (lineBot - lineTop)); };
    float step = shown ? (cx1 - cx0) / float(shown) : (cx1 - cx0);
    auto pxAt = [&](size_t k) { return cx0 + step * float(k); };  // k = 0 before the first match
    // grid: round steps
    double span = hi - lo, g = 10;
    for (double s : {5.0, 10.0, 25.0, 50.0, 100.0, 200.0, 500.0})
        if (span / s <= 6) { g = s; break; }
    {
    fillRect(D2D1::RectF(cx0, lineTop, cx1, lineBot), rgb(0x1B1D22));
    for (double v = std::ceil(lo / g) * g; v <= hi; v += g) {
        float gy = py(v);
        fillRect(D2D1::RectF(cx0, gy, cx1, gy + 1), rgb(0x2C2F36));
        swprintf(buf, 300, L"%.0f", v);
        text(buf, D2D1::RectF(x, gy - 8, cx0 - 6, gy + 8), fmtTinyR_.Get(), kDim);
    }
    // the starting rating, dashed
    if (start >= lo && start <= hi) {
        float sy = py(start);
        for (float dx = cx0; dx < cx1; dx += 10) fillRect(D2D1::RectF(dx, sy, std::min(cx1, dx + 5), sy + 1), rgb(0x8A8F98));
    }
    // rating per hour, under the rating line: right scale, always with zero on it
    double hLo = 0, hHi = 0;
    bool anyHour = false;
    for (double v : hourly)
        if (!std::isnan(v)) { hLo = std::min(hLo, v); hHi = std::max(hHi, v); anyHour = true; }
    if (anyHour) {
        if (hHi - hLo < 10) { hHi += 5; hLo -= 5; }
        double hPad = (hHi - hLo) * 0.08;
        hLo -= hPad;
        hHi += hPad;
        auto hy = [&](double v) { return float(lineBot - (v - hLo) / (hHi - hLo) * (lineBot - lineTop)); };
        double hs = 500;
        for (double s : {2.0, 5.0, 10.0, 25.0, 50.0, 100.0, 200.0})
            if ((hHi - hLo) / s <= 7) { hs = s; break; }
        for (double v = std::ceil(hLo / hs) * hs; v <= hHi; v += hs) {
            if (std::fabs(v) < 1e-9) swprintf(buf, 300, L"0");
            else swprintf(buf, 300, v > 0 ? L"+%.0f" : L"\u2212%.0f", std::fabs(v));
            float gy = hy(v);
            fillRect(D2D1::RectF(cx1, gy, cx1 + 4, gy + 1), hourCol);
            text(buf, D2D1::RectF(cx1 + 8, gy - 8, r + 8, gy + 8), fmtTinyL_.Get(), hourCol);
        }
        float zy = hy(0);
        for (float dx = cx0; dx < cx1; dx += 6) fillRect(D2D1::RectF(dx, zy, std::min(cx1, dx + 3), zy + 1), rgb(0xE8A23C, 0.75f));
        brush_->SetColor(hourCol);
        for (size_t k = 1; k < hourly.size(); ++k)
            if (!std::isnan(hourly[k - 1]))
                rt_->DrawLine(D2D1::Point2F(pxAt(k), hy(hourly[k - 1])), D2D1::Point2F(pxAt(k + 1), hy(hourly[k])), brush_.Get(), 1.5f);
    }
    brush_->SetColor(ratingCol);
    for (size_t k = 1; k < pts.size(); ++k)
        rt_->DrawLine(D2D1::Point2F(pxAt(k - 1), py(pts[k - 1])), D2D1::Point2F(pxAt(k), py(pts[k])), brush_.Get(), 2.0f);
    if (shown && shown <= 80)  // (none yet: the line is the rating so far, with no matches to mark)
        for (size_t k = 1; k < pts.size(); ++k) {
            brush_->SetColor(matchHist_[first + k - 1].won ? green : red);
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(pxAt(k), py(pts[k])), 2.6f, 2.6f), brush_.Get());
        }
    }
    // ---- the Matches / Games switch
    {
        D2D1_RECT_F sw = D2D1::RectF(r - 150, lineBot + 4, r, lineBot + 22);
        resultsTab_[2] = sw;
        float half = (sw.left + sw.right) / 2;
        fillRect(D2D1::RectF(sw.left, sw.top, half - 1, sw.bottom), !progressGames_ ? rgb(0x2D6CDF) : rgb(0x2A2C32));
        fillRect(D2D1::RectF(half + 1, sw.top, sw.right, sw.bottom), progressGames_ ? rgb(0x2D6CDF) : rgb(0x2A2C32));
        text(L"Matches", D2D1::RectF(sw.left, sw.top, half - 1, sw.bottom), fmtSmallCenter_.Get(), !progressGames_ ? rgb(0xFFFFFF) : kDim);
        text(L"Games (G)", D2D1::RectF(half + 1, sw.top, sw.right, sw.bottom), fmtSmallCenter_.Get(), progressGames_ ? rgb(0xFFFFFF) : kDim);
    }
    if (progressGames_) {
        drawProgressGames(x, r, cx0, cx1, lineBot, barsH, o);
        return;
    }
    // ---- wins and losses: one bar per match, its rating change
    float bTop = lineBot + 26, bBot = bTop + barsH, mid = (bTop + bBot) / 2;
    text(L"Matches won and lost  (bar = rating points won or lost)", D2D1::RectF(x, lineBot + 6, r - 160, lineBot + 24),
         fmtSmall_.Get(), kText);
    fillRect(D2D1::RectF(cx0, bTop, cx1, bBot), rgb(0x1B1D22));
    fillRect(D2D1::RectF(cx0, mid, cx1, mid + 1), rgb(0x3A3D45));
    double maxC = 1;
    for (size_t i = first; i < n; ++i) maxC = std::max(maxC, std::fabs(matchHist_[i].change));
    swprintf(buf, 300, L"+%.0f", maxC);
    text(buf, D2D1::RectF(x, bTop - 2, cx0 - 6, bTop + 14), fmtTinyR_.Get(), kDim);
    swprintf(buf, 300, L"\u2212%.0f", maxC);
    text(buf, D2D1::RectF(x, bBot - 14, cx0 - 6, bBot + 2), fmtTinyR_.Get(), kDim);
    float bw = std::max(2.0f, step * 0.7f);
    int lastDay = -1;
    float lastLabelX = -1000;
    for (size_t i = first; i < n; ++i) {
        const auto& m = matchHist_[i];
        float bx = pxAt(i - first) + (step - bw) / 2;
        float h = float(std::max(1.5, std::fabs(m.change) / maxC * (barsH / 2 - 3)));
        D2D1_COLOR_F c = m.assisted != assistedPage_ ? rgb(0x7A7E86) : m.won ? greenBar : redBar;
        if (m.change >= 0 && m.won) fillRect(D2D1::RectF(bx, mid - h, bx + bw, mid), c);
        else fillRect(D2D1::RectF(bx, mid + 1, bx + bw, mid + 1 + h), c);
        // a date under the first match of each day
        time_t t2 = time_t(m.t);
        tm d{};
        localtime_s(&d, &t2);
        int day = d.tm_year * 400 + d.tm_yday;
        if (day != lastDay) {
            lastDay = day;
            float lx = pxAt(i - first);
            fillRect(D2D1::RectF(lx, lineTop, lx + 1, bBot), rgb(0x33363E, 0.8f));
            if (lx - lastLabelX > 46) {
                text(dateText(m.t), D2D1::RectF(lx + 2, bBot + 2, lx + 60, bBot + 16), fmtTinyL_.Get(), kDim);
                lastLabelX = lx;
            }
        }
    }
    y = bBot + 22;
    // ---- stats lines
    auto line = [&](const std::wstring& label, const std::wstring& value, D2D1_COLOR_F col = {}) {
        text(label, D2D1::RectF(x, y, x + 120, y + 18), fmtSmall_.Get(), kDim);
        text(value, D2D1::RectF(x + 120, y, r, y + 18), fmtSmall_.Get(), col.a > 0 ? col : kText);
        y += 19;
    };
    {
        // recent form: the last 20 matches as squares, oldest first, and the streak
        std::vector<const MatchPoint*> ap;
        for (const auto& m : matchHist_)
            if (m.assisted == assistedPage_) ap.push_back(&m);
        text(L"Recent form", D2D1::RectF(x, y, x + 120, y + 18), fmtSmall_.Get(), kDim);
        size_t f0 = ap.size() > 20 ? ap.size() - 20 : 0;
        float sx = x + 120;
        for (size_t i = f0; i < ap.size(); ++i, sx += 13) fillRect(D2D1::RectF(sx, y + 4, sx + 10, y + 14), ap[i]->won ? greenBar : redBar);
        int streak = 0;
        for (size_t i = ap.size(); i-- > 0;) {
            if (ap[i]->won != ap.back()->won) break;
            ++streak;
        }
        if (ap.empty())
            text(matchHist_.empty() ? L"No FIBS matches yet." : assistedPage_ ? L"No matches with suggestions yet. M: matches played by hand." : L"No matches played by hand yet. M: matches with suggestions.",
                 D2D1::RectF(sx, y, r, y + 18), fmtSmall_.Get(), kDim);
        if (!ap.empty()) {
            swprintf(buf, 300, L"streak: %d %ls  (oldest left, latest right)", streak, ap.back()->won ? (streak == 1 ? L"win" : L"wins") : (streak == 1 ? L"loss" : L"losses"));
            text(buf, D2D1::RectF(sx + 8, y, r, y + 18), fmtSmall_.Get(), ap.back()->won ? green : red);
        }
        y += 19;
    }
    if (apExpN) {
        swprintf(buf, 300, L"won %d of %d match%ls (%.0f%%); FIBS's ratings expected %.1f wins (%.0f%%): %+.1f %ls", apWon, apN, apN == 1 ? L"" : L"es",
                 100.0 * apWon / apN, apExpected, 100.0 * apExpected / apExpN, apWon - apExpected,
                 apWon >= apExpected ? L"more than your rating predicts" : L"fewer than your rating predicts");
        line(L"Vs expectation", buf, apWon >= apExpected ? green : red);
    }
    {
        std::map<int, std::tuple<int, int, double, long long>> byLen;  // won, lost, change, seconds
        for (const auto& m : matchHist_) {
            if (m.assisted != assistedPage_) continue;
            auto& e = byLen[m.length];
            (m.won ? std::get<0>(e) : std::get<1>(e))++;
            std::get<2>(e) += m.change;
            std::get<3>(e) += m.seconds;
        }
        std::wstring s;
        for (auto& [len, e] : byLen) {
            int k = std::get<0>(e) + std::get<1>(e);
            swprintf(buf, 300, L"%ls%d pt: %d\u2013%d, %+.1f a match, %.1f min", s.empty() ? L"" : L"    ", len, std::get<0>(e),
                     std::get<1>(e), std::get<2>(e) / k, std::get<3>(e) / 60.0 / k);
            s += buf;
        }
        if (!s.empty()) line(L"By match length", s);
    }
    text(std::wstring(assistedPage_ || anyAssisted() ? L"Grey bars: matches of the other kind (by hand / with suggestions). " : L"") + L"Experience grows by the match length when a match ends. Tab: next page. Esc: close.",
         D2D1::RectF(x, o.bottom - 26, r, o.bottom - 6), fmtTinyL_.Get(), kDim);
}

// Progress page, Games view: one bar per game (points won or lost), and game stats.
void App::drawProgressGames(float x, float r, float cx0, float cx1, float lineBot, float barsH, D2D1_RECT_F o) {
    const D2D1_COLOR_F green = rgb(0x6FCF8A), red = rgb(0xE07A6E), greenBar = rgb(0x4CAF6A), redBar = rgb(0xC9564B);
    wchar_t buf[300];
    std::vector<const GamePoint*> gs;
    for (const auto& g : gameHist_)
        if (g.assisted == assistedPage_) gs.push_back(&g);
    float bTop = lineBot + 26, bBot = bTop + barsH, mid = (bTop + bBot) / 2;
    int maxN = std::max(10, int((cx1 - cx0) / 4));
    size_t n = gs.size(), first = n > size_t(maxN) ? n - size_t(maxN) : 0;
    swprintf(buf, 300, first ? L"Games won and lost  (bar = points; latest %zu of %zu games)" : n == 1 ? L"Games won and lost  (bar = points; 1 game)" : L"Games won and lost  (bar = points; %zu games)",
             first ? n - first : n, n);
    text(buf, D2D1::RectF(x, lineBot + 6, r - 160, lineBot + 24), fmtSmall_.Get(), kText);
    fillRect(D2D1::RectF(cx0, bTop, cx1, bBot), rgb(0x1B1D22));
    fillRect(D2D1::RectF(cx0, mid, cx1, mid + 1), rgb(0x3A3D45));
    int maxP = 1;
    for (size_t i = first; i < n; ++i) maxP = std::max(maxP, gs[i]->points);
    swprintf(buf, 300, L"+%d", maxP);
    text(buf, D2D1::RectF(x, bTop - 2, cx0 - 6, bTop + 14), fmtTinyR_.Get(), kDim);
    swprintf(buf, 300, L"\u2212%d", maxP);
    text(buf, D2D1::RectF(x, bBot - 14, cx0 - 6, bBot + 2), fmtTinyR_.Get(), kDim);
    float step = (cx1 - cx0) / float(std::max<size_t>(1, n - first)), bw = std::max(2.0f, step * 0.7f);
    for (size_t i = first; i < n; ++i) {
        const GamePoint& g = *gs[i];
        float bx = cx0 + step * float(i - first) + (step - bw) / 2;
        float h = float(g.points) / maxP * (barsH / 2 - 3);
        D2D1_COLOR_F c = g.won ? greenBar : redBar;
        if (g.kind >= 2) c = g.won ? rgb(0x8FE3A6) : rgb(0xF08C80);  // gammons brighter
        if (g.won) fillRect(D2D1::RectF(bx, mid - h, bx + bw, mid), c);
        else fillRect(D2D1::RectF(bx, mid + 1, bx + bw, mid + 1 + h), c);
    }
    float y = bBot + 22;
    auto line = [&](const std::wstring& label, const std::wstring& value, D2D1_COLOR_F col = {}) {
        text(label, D2D1::RectF(x, y, x + 120, y + 18), fmtSmall_.Get(), kDim);
        text(value, D2D1::RectF(x + 120, y, r, y + 18), fmtSmall_.Get(), col.a > 0 ? col : kText);
        y += 19;
    };
    if (n == 0) {
        line(L"Games", L"No games recorded yet.");
    } else {
        // recent form: last 30 games
        text(L"Recent form", D2D1::RectF(x, y, x + 120, y + 18), fmtSmall_.Get(), kDim);
        size_t f0 = n > 30 ? n - 30 : 0;
        float sx = x + 120;
        for (size_t i = f0; i < n; ++i, sx += 13) fillRect(D2D1::RectF(sx, y + 4, sx + 10, y + 14), gs[i]->won ? greenBar : redBar);
        int streak = 0;
        for (size_t i = n; i-- > 0;) {
            if (gs[i]->won != gs.back()->won) break;
            ++streak;
        }
        swprintf(buf, 300, L"streak: %d %ls", streak, gs.back()->won ? (streak == 1 ? L"win" : L"wins") : (streak == 1 ? L"loss" : L"losses"));
        text(buf, D2D1::RectF(sx + 8, y, r, y + 18), fmtSmall_.Get(), gs.back()->won ? green : red);
        y += 19;
        int won = 0, ptsW = 0, ptsL = 0, gW = 0, gL = 0, bW = 0, bL = 0, last50 = 0, last50W = 0;
        for (size_t i = 0; i < n; ++i) {
            const GamePoint& g = *gs[i];
            won += g.won;
            (g.won ? ptsW : ptsL) += g.points;
            if (g.kind == 2) (g.won ? gW : gL)++;
            if (g.kind == 3) (g.won ? bW : bL)++;
            if (i + 50 >= n) { ++last50; last50W += g.won; }
        }
        swprintf(buf, 300, L"won %d of %d (%.0f%%); last %d: %.0f%%.   Points %d\u2013%d, %+.2f a game", won, int(n), 100.0 * won / n,
                 last50, 100.0 * last50W / last50, ptsW, ptsL, double(ptsW - ptsL) / n);
        line(L"Games", buf);
        swprintf(buf, 300, L"gammons won %d, lost %d;  backgammons won %d, lost %d  (%.0f%% of games end in one)", gW, gL, bW, bL,
                 100.0 * (gW + gL + bW + bL) / n);
        line(L"Gammons", buf);
        std::map<int, std::pair<int, int>> byLen;
        for (auto* g : gs) (g->won ? byLen[g->length].first : byLen[g->length].second)++;
        std::wstring sl;
        for (auto& [len, wl] : byLen) {
            swprintf(buf, 300, L"%ls%d pt: %d\u2013%d (%.0f%%)", sl.empty() ? L"" : L"    ", len, wl.first, wl.second,
                     100.0 * wl.first / (wl.first + wl.second));
            sl += buf;
        }
        line(L"By match length", sl);
    }
    text(L"G or the switch: matches / games. Tab: Opponents page. Esc: close.",
         D2D1::RectF(x, o.bottom - 26, r, o.bottom - 6), fmtTinyL_.Get(), kDim);
}
