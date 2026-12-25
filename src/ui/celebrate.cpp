// The end of a game or a match: a short animation over the board. It only draws. Nothing waits for it, clicks go through it
// to what is under it, and the next game, a click or a key ends it.
#include <algorithm>
#include <cmath>

#include "ui/app.h"
#include "ui/scene_tools.h"

float App::partyLength() const { return party_.won ? (party_.match ? 5200.f : 2600.f) : party_.match ? 3200.f : 1900.f; }

bool App::celebrating() const { return party_.at && GetTickCount64() - party_.at < ULONGLONG(partyLength()); }

void App::celebrate(bool won, bool match, const std::wstring& line) {
    // (a match ends with its last game: one sound, and the longer animation)
    if (const ULONGLONG now = GetTickCount64(); now - endSoundAt_ > 1500) {
        endSoundAt_ = now;
        play(won ? Sound::Win : Sound::Loss);
    }
    party_ = Party{GetTickCount64(), won, match, line};
    if (!celebrate_) return endParty();
    BOOL moving = TRUE;  // Windows: Settings > Accessibility > Animation effects
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moving, 0);
    if (!moving || speed_ == 2) return endParty();
    SetTimer(hwnd_, TIMER_ANIM, 15, nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::endParty() {
    if (party_.at) InvalidateRect(hwnd_, nullptr, FALSE);
    party_.at = 0;
}

void App::drawParty() {
    if (!celebrating() || (overlay_ && overlay_ != OvCard)) return;
    const float t = float(GetTickCount64() - party_.at), len = partyLength(), x = t / len;
    const float fade = std::min({1.f, t / 220, (len - t) / 500});  // in and out
    const D2D1_RECT_F b = board_;
    const float W = b.right - b.left, H = b.bottom - b.top, cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2, u = H / 100;
    rt_->PushAxisAlignedClip(b, D2D1_ANTIALIAS_MODE_ALIASED);
    if (party_.won) {
        glow(cx, cy, W * 0.62f, H * 0.62f, rgb(0xFFDFA0, 0.26f * fade));
        // one band of light across the board
        const float sweep = std::min(1.f, t / 1300), sx = b.left - 0.3f * W + 1.6f * W * sweep * (2 - sweep);
        for (int i = 0; i < 9; ++i) {
            const float half = (1.5f + 2.4f * i) * u, lean = 14 * u;
            poly({D2D1::Point2F(sx - half + lean, b.top), D2D1::Point2F(sx + half + lean, b.top), D2D1::Point2F(sx + half - lean, b.bottom), D2D1::Point2F(sx - half - lean, b.bottom)}, rgb(0xFFF3D0, 0.035f * (1 - sweep * 0.6f)));
        }
        // gold leaf, turning as it falls
        const int n = party_.match ? 110 : 34;
        Dice d{party_.match ? 71u : 23u};
        for (int i = 0; i < n; ++i) {
            const float start = d() * (party_.match ? 0.55f : 0.30f), life = d.in(0.40f, 0.62f), fx = d(), sway = d.in(1.5f, 5) * u, turn = d.in(5, 13), size = d.in(0.9f, 2.0f) * u, ph = d() * 6.28f;
            const unsigned c = d() < 0.55f ? 0xE9BE55 : d() < 0.5f ? 0xFFF0C4 : 0xC7902E;
            const float k = (x - start) / life;
            if (k <= 0 || k >= 1) continue;
            const float px = b.left + fx * W + sway * std::sin(ph + k * 7), py = b.top - 3 * u + k * (H + 6 * u) * (0.75f + 0.25f * k), face = std::cos(ph + k * turn * 2), lean = 0.5f * std::sin(ph + k * 5);
            const float w = size * std::max(0.12f, std::fabs(face)), h = size * 0.72f, a = fade * std::min({1.f, k * 8, (1 - k) * 5});
            poly({D2D1::Point2F(px - w, py - h * 0.2f + lean * w), D2D1::Point2F(px - w * 0.1f, py - h), D2D1::Point2F(px + w, py + h * 0.2f - lean * w), D2D1::Point2F(px + w * 0.1f, py + h)}, rgb(face > 0 ? shade(c, 0.25f) : c, a));
        }
    } else {  // the lights go down for a moment
        fillRect(b, rgb(0x060A14, (party_.match ? 0.50f : 0.36f) * fade));
        glow(cx, cy, W * 0.40f, H * 0.34f, rgb(0x7FA0C8, 0.10f * fade));
    }
    if (overlay_ != OvCard && !party_.line.empty()) {  // (after a match the card says it)
        const float half = std::min(190.f, W * 0.36f), rise = 8 * (1 - std::min(1.f, t / 260));
        const D2D1_RECT_F r = D2D1::RectF(cx - half, cy - 23 + rise, cx + half, cy + 23 + rise);
        brush_->SetColor(rgb(0x14151A, 0.90f * fade));
        rt_->FillRoundedRectangle(D2D1::RoundedRect(r, 23, 23), brush_.Get());
        brush_->SetColor(party_.won ? rgb(0xE9BE55, fade) : rgb(0x7C8CA6, 0.8f * fade));
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(r, 23, 23), brush_.Get(), 1.6f);
        text(party_.line, r, fmtCenter_.Get(), party_.won ? rgb(0xFFE9B8, fade) : rgb(0xD4DBE8, fade));
    }
    rt_->PopAxisAlignedClip();
}

D2D1_RECT_F App::cardRect() const {
    const float cx = (board_.left + board_.right) / 2, cy = (board_.top + board_.bottom) / 2, h = 254 + 18.f * card_.lines.size();
    return D2D1::RectF(cx - 175, cy - h / 2, cx + 175, cy + h / 2);
}

// The end of a match: the score between two gold branches, or plain steel after a loss.
void App::drawCard() {
    fillRect(D2D1::RectF(board_.left, board_.top, board_.right, board_.bottom), rgb(0x0E0F12, 0.45f));
    drawParty();
    const D2D1_RECT_F c = cardRect();
    const float cx = (c.left + c.right) / 2;
    const bool won = card_.won;
    const D2D1_COLOR_F edge = won ? rgb(0xE0B04A) : rgb(0x72839E), bright = won ? rgb(0xFFE3A0) : rgb(0xD5DEEB), dim = rgb(0xA3A7B0);
    D2D1_MATRIX_3X2_F before;
    rt_->GetTransform(&before);
    if (celebrating()) {  // it comes forward a little
        const float t = std::min(1.f, float(GetTickCount64() - party_.at) / 260), s = 1 - 0.10f * (1 - t) * (1 - t);
        rt_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(cx, (c.top + c.bottom) / 2)) * *D2D1::Matrix3x2F::ReinterpretBaseType(&before));
    }
    auto rounded = [&](float in, float radius, D2D1_COLOR_F col, float w) {
        const D2D1_ROUNDED_RECT r = D2D1::RoundedRect(D2D1::RectF(c.left + in, c.top + in, c.right - in, c.bottom - in), radius, radius);
        brush_->SetColor(col);
        if (w > 0) rt_->DrawRoundedRectangle(r, brush_.Get(), w);
        else rt_->FillRoundedRectangle(r, brush_.Get());
    };
    for (int i = 5; i > 0; --i) rounded(-1.8f * i, 14 + 1.8f * i, rgb(0x000000, 0.10f), 0);  // its shadow
    rounded(0, 14, won ? rgb(0x1B1814) : rgb(0x181B21), 0);
    rt_->PushAxisAlignedClip(D2D1::RectF(c.left + 5, c.top + 5, c.right - 5, c.bottom - 5), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    glow(cx, c.top + 74, 190, 100, won ? rgb(0xE0A63A, 0.30f) : rgb(0x6F8BB4, 0.20f));
    if (won && celebrating()) {  // one glint, with the band of light on the board
        const float k = float(GetTickCount64() - party_.at - 500.f) / 1100;
        if (k > 0 && k < 1) glow(c.left - 60 + (c.right - c.left + 120) * k, c.top + 80, 60, 150, rgb(0xFFF3D0, 0.22f));
    }
    rt_->PopAxisAlignedClip();
    rounded(0, 14, edge, 1.8f);
    rounded(5, 10, D2D1_COLOR_F{edge.r, edge.g, edge.b, 0.35f}, 1);

    text(card_.title, D2D1::RectF(c.left + 12, c.top + 13, c.right - 12, c.top + 43), fmtCardTitle_.Get(), bright);
    const float sy = c.top + 74, half = textWidth(card_.score, fmtCardScore_.Get()) / 2;
    text(card_.score, D2D1::RectF(c.left, sy - 28, c.right, sy + 28), fmtCardScore_.Get(), won ? rgb(0xFFF4D6) : rgb(0xE6EAF1));
    for (float side : {-1.f, 1.f}) {
        if (!won || card_.score.empty()) {  // a thin rule instead of a branch
            if (!card_.score.empty()) line(D2D1::Point2F(cx + side * (half + 16), sy + 2), D2D1::Point2F(cx + side * (half + 56), sy + 2), D2D1_COLOR_F{edge.r, edge.g, edge.b, 0.6f}, 1.2f);
            continue;
        }
        auto stem = [&](float t) {  // from below the score, out and up beside it
            const float a = 1.35f - 2.05f * t;
            return D2D1::Point2F(cx + side * (half - 8 + 34 * std::cos(a)), sy + 2 + 29 * std::sin(a));
        };
        for (int i = 0; i < 16; ++i) line(stem(i / 16.f), stem((i + 1) / 16.f), rgb(0xA87A28), 1.4f);
        for (int i = 0; i < 8; ++i) {
            const float t = 0.06f + 0.125f * i;
            const D2D1_POINT_2F p = stem(t), q = stem(t + 0.02f);
            const float way = std::atan2(q.y - p.y, q.x - p.x), len = 13.5f - 0.75f * i;
            for (float out : {-1.f, 1.f}) {
                const float a = way + out * 0.62f, ca = std::cos(a), sa = std::sin(a);
                auto at = [&](float x, float y) { return D2D1::Point2F(p.x + x * len * ca - y * len * sa, p.y + x * len * sa + y * len * ca); };
                poly({at(0, 0), at(0.3f, -0.20f), at(0.65f, -0.17f), at(1, 0), at(0.65f, 0.17f), at(0.3f, 0.20f)}, rgb(out * side > 0 ? 0xF1CC6C : 0xC9952F));
            }
        }
        const D2D1_POINT_2F tip = stem(1), was = stem(0.97f);
        const float dx = (tip.x - was.x) * 5, dy = (tip.y - was.y) * 5;
        poly({tip, D2D1::Point2F(tip.x + dx * 0.5f - dy * 0.2f, tip.y + dy * 0.5f + dx * 0.2f), D2D1::Point2F(tip.x + dx, tip.y + dy), D2D1::Point2F(tip.x + dx * 0.5f + dy * 0.2f, tip.y + dy * 0.5f - dx * 0.2f)}, rgb(0xF1CC6C));
    }
    float y = c.top + 107;
    text(card_.under, D2D1::RectF(c.left + 14, y, c.right - 14, y + 18), fmtSmallCenter_.Get(), dim);
    y += 23;

    double now = card_.rating, change = card_.change;
    if (card_.fibs) {
        now = ownFibsRating();
        change = card_.fibsRatingBefore > 0 && now > 0 ? now - card_.fibsRatingBefore : 0;
    }
    if (now > 0) {  // the rating, and what the match did to it
        wchar_t a[64], b[32];
        swprintf(a, 64, L"%ls %.*f", card_.fibs ? L"FIBS rating" : L"Local rating", card_.fibs ? 2 : 1, now);
        swprintf(b, 32, L"%+.*f", card_.fibs ? 2 : 1, change);
        const bool known = change != 0;
        if (!known && card_.fibs) wcscpy_s(b, L"updating...");
        if (!known && !card_.fibs) b[0] = 0;
        const float wa = textWidth(a, fmt_.Get()), wb = b[0] ? textWidth(b, fmtCenter_.Get()) + 20 : 0, x = cx - (wa + (wb ? wb + 10 : 0)) / 2;
        text(a, D2D1::RectF(x, y + 1, x + wa + 4, y + 23), fmt_.Get(), rgb(0xECECEC));
        if (wb) {
            const D2D1_RECT_F pill = D2D1::RectF(x + wa + 10, y + 1, x + wa + 10 + wb, y + 22);
            brush_->SetColor(!known ? rgb(0x34363C) : change > 0 ? rgb(0x1F5A37) : rgb(0x64302F));
            rt_->FillRoundedRectangle(D2D1::RoundedRect(pill, 10.5f, 10.5f), brush_.Get());
            text(b, pill, known ? fmtCenter_.Get() : fmtSmallCenter_.Get(), !known ? dim : change > 0 ? rgb(0xA8F0C0) : rgb(0xFFC2BC));
        }
    }
    y += 26;
    for (const auto& l : card_.lines) {
        text(l, D2D1::RectF(c.left + 14, y, c.right - 14, y + 18), fmtSmallCenter_.Get(), dim);
        y += 18;
    }

    for (const Button& b : buttons_) {  // what one does next stands out; the rest stays quiet
        const bool first = b.id == BTN_CARD_AGAIN || b.id == BTN_CARD_REMATCH;
        const D2D1_ROUNDED_RECT r = D2D1::RoundedRect(b.r, 7, 7);
        brush_->SetColor(!first ? rgb(0xFFFFFF, 0.06f) : !b.enabled ? rgb(0x3A3C42) : won ? rgb(0xE0B04A) : rgb(0x4E79C7));
        rt_->FillRoundedRectangle(r, brush_.Get());
        if (!first) {
            brush_->SetColor(D2D1_COLOR_F{edge.r, edge.g, edge.b, 0.45f});
            rt_->DrawRoundedRectangle(r, brush_.Get(), 1);
        }
        text(b.label, b.r, first ? fmtCenter_.Get() : fmtSmallCenter_.Get(), !b.enabled ? rgb(0x8A8D95) : first ? (won ? rgb(0x241A08) : rgb(0xFFFFFF)) : rgb(0xD6D8DD));
    }
    rt_->SetTransform(before);
}
