// The board and checkers in each style. All art is drawn here, from shapes.
#include "ui/boards.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "ui/app.h"

using namespace bg;

namespace {
constexpr float kPi = 3.14159265f;

// The same "random" number for the same place every time, so the grain and the pen strokes hold still.
float noise(int a, int b = 0) {
    unsigned h = unsigned(a) * 374761393u + unsigned(b) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}
D2D1_POINT_2F pt(float x, float y) { return D2D1::Point2F(x, y); }
D2D1_POINT_2F mix(D2D1_POINT_2F a, D2D1_POINT_2F b, float t) { return pt(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }
}  // namespace

// ------------------------------------------------------------------ colours
void App::setLook(const BoardLook& l) {
    look_ = l;
    gradW_.Reset();
    gradB_.Reset();
    if (!rt_) return;
    auto grad = [&](std::initializer_list<std::pair<float, unsigned>> stops, ComPtr<ID2D1RadialGradientBrush>& out) {
        std::vector<D2D1_GRADIENT_STOP> st;
        for (auto [pos, c] : stops) st.push_back({pos, rgb(c)});
        ComPtr<ID2D1GradientStopCollection> coll;
        rt_->CreateGradientStopCollection(st.data(), UINT32(st.size()), coll.GetAddressOf());
        if (coll)
            rt_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(), D2D1::Point2F(), 1, 1),
                                           coll.Get(), out.ReleaseAndGetAddressOf());
    };
    if (l.art == BoardArt::Classic) {
        grad({{0.0f, 0xFFFFFF}, {0.45f, 0xF3EEE2}, {0.85f, 0xD8CDB6}, {1.0f, 0xB5A88E}}, gradW_);
        grad({{0.0f, 0x6E6E6E}, {0.40f, 0x333333}, {0.85f, 0x161616}, {1.0f, 0x050505}}, gradB_);
        return;
    }
    for (int s = 0; s < 2; ++s) {
        const unsigned c = s == 0 ? l.light : l.dark;
        grad({{0.0f, shade(c, 0.40f)}, {0.45f, shade(c, 0.06f)}, {0.85f, shade(c, -0.16f)}, {1.0f, shade(c, -0.34f)}}, s == 0 ? gradW_ : gradB_);
    }
}

// ------------------------------------------------------------------ shapes
void App::line(D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_COLOR_F c, float w) {
    brush_->SetColor(c);
    rt_->DrawLine(a, b, brush_.Get(), w);
}

void App::poly(const std::vector<D2D1_POINT_2F>& p, D2D1_COLOR_F c, float stroke) {
    ComPtr<ID2D1PathGeometry> g;
    ComPtr<ID2D1GeometrySink> s;
    if (p.size() < 3 || FAILED(d2d_->CreatePathGeometry(g.GetAddressOf())) || FAILED(g->Open(s.GetAddressOf()))) return;
    s->BeginFigure(p[0], D2D1_FIGURE_BEGIN_FILLED);
    s->AddLines(p.data() + 1, UINT32(p.size() - 1));
    s->EndFigure(D2D1_FIGURE_END_CLOSED);
    s->Close();
    brush_->SetColor(c);
    if (stroke > 0) rt_->DrawGeometry(g.Get(), brush_.Get(), stroke);
    else rt_->FillGeometry(g.Get(), brush_.Get());
}

// A line as a hand draws it: it wanders a little and ends don't quite meet.
void App::penLine(D2D1_POINT_2F a, D2D1_POINT_2F b, int seed, float w, float wander, float alpha) {
    const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
    if (len < 1) return;
    const int n = std::clamp(int(len / 14), 2, 40);
    D2D1_POINT_2F last = a;
    for (int i = 0; i <= n; ++i) {
        const float off = (noise(seed, i) - 0.5f) * 2 * wander;
        D2D1_POINT_2F q = mix(a, b, float(i) / n);
        q.x += -dy / len * off;
        q.y += dx / len * off;
        if (i) line(last, q, rgb(0x33271D, alpha), w * (0.75f + 0.5f * noise(seed + 7, i)));
        last = q;
    }
}

// Wood grain inside r: long wavering lines, across or upright.
void App::grain(D2D1_RECT_F r, bool upright, int seed, unsigned c, float strength) {
    rt_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const float w = r.right - r.left, h = r.bottom - r.top, across = upright ? w : h, along = upright ? h : w;
    const int lines = std::max(3, int(across / 3.4f)), steps = std::clamp(int(along / 26), 4, 40);
    for (int i = 0; i < lines; ++i) {
        const float base = across * (i + noise(seed, i)) / lines, amp = 1.2f + 3.5f * noise(seed + 1, i), ph = 6.3f * noise(seed + 2, i);
        const float a = strength * (0.25f + 0.75f * noise(seed + 3, i)), th = 0.5f + 1.2f * noise(seed + 4, i);
        D2D1_POINT_2F last{};
        for (int k = 0; k <= steps; ++k) {
            const float t = float(k) / steps, off = base + amp * std::sin(ph + t * 5 + 0.05f * i);
            D2D1_POINT_2F q = upright ? pt(r.left + off, r.top + t * h) : pt(r.left + t * w, r.top + off);
            if (k) line(last, q, rgb(noise(seed + 5, i) < 0.3f ? shade(c, 0.5f) : c, a), th);
            last = q;
        }
    }
    rt_->PopAxisAlignedClip();
}

// Gold rays opening from (x, y) towards up (-1) or down (+1).
void App::fan(float x, float y, float size, float dir, D2D1_COLOR_F c) {
    for (int i = -3; i <= 3; ++i) {
        const float a = i * 0.27f;
        line(pt(x + 0.22f * size * std::sin(a), y + dir * 0.22f * size * std::cos(a)), pt(x + size * std::sin(a), y + dir * size * std::cos(a)), c, 1.4f);
    }
    for (float rr : {0.22f, 0.72f, 1.0f}) {
        D2D1_POINT_2F last{};
        for (int k = 0; k <= 16; ++k) {
            const float a = (-3 + 6.f * k / 16) * 0.27f;
            D2D1_POINT_2F q = pt(x + rr * size * std::sin(a), y + dir * rr * size * std::cos(a));
            if (k) line(last, q, c, rr == 1.0f ? 2.0f : 1.2f);
            last = q;
        }
    }
}

// ------------------------------------------------------------------ the board
void App::drawPoint(int p0, float x, bool top, float innerT, float innerB) {
    const float baseY = top ? innerT : innerB, dir = top ? 1.f : -1.f, tipY = baseY + dir * ph_;
    const float mid = x + colW_ / 2;
    const bool a = p0 % 2 != 0;
    const unsigned col = a ? look_.pointA : look_.pointB;
    const std::vector<D2D1_POINT_2F> tri = {pt(x + 1, baseY), pt(x + colW_ - 1, baseY), pt(mid, tipY)};
    // the triangle made smaller: `in` 0..1 towards its tip and middle
    auto nested = [&](float in) {
        return std::vector<D2D1_POINT_2F>{pt(x + 1 + (colW_ / 2 - 1) * in, baseY), pt(x + colW_ - 1 - (colW_ / 2 - 1) * in, baseY), pt(mid, tipY - dir * ph_ * in)};
    };
    switch (look_.art) {
        case BoardArt::Wood: {
            poly(tri, rgb(0x000000, 0.35f), 5);  // the groove it sits in
            poly(tri, rgb(col));
            for (int i = 1; i < 9; ++i) {  // grain running to the tip
                const float t = (i - 0.3f + 0.6f * noise(p0, i)) / 9.f, reach = 0.55f + 0.4f * noise(p0 + 40, i);
                const D2D1_POINT_2F b = mix(tri[0], tri[1], t);
                line(b, mix(b, tri[2], reach), rgb(shade(col, a ? 0.35f : -0.45f), 0.16f + 0.2f * noise(p0 + 80, i)), 0.9f);
            }
            poly(tri, rgb(0xD2A94E), 1.8f);
            poly(nested(0.05f), rgb(0xFFF0BF, 0.35f), 0.7f);
            break;
        }
        case BoardArt::Ink: {
            const int seed = p0 * 31;
            if (a) {  // hatched with the pen
                for (float d = 4; d < ph_ + colW_; d += 5.5f) {
                    // strokes slope across the point: clipped to its sides by hand
                    auto halfAt = [&](float yy) { return (colW_ / 2 - 2) * std::max(0.f, 1 - yy / ph_); };
                    const float y1 = std::min(d, ph_ - 3), y2 = std::max(0.f, d - colW_ * 0.45f);
                    if (y2 > ph_ - 5) break;
                    penLine(pt(mid - halfAt(y1), baseY + dir * y1), pt(mid + halfAt(y2), baseY + dir * y2), seed + int(d), 1.0f, 0.5f, 0.75f);
                }
            }
            penLine(tri[0], tri[2], seed + 1, 1.7f, 1.0f);
            penLine(tri[1], tri[2], seed + 2, 1.7f, 1.0f);
            penLine(pt(x + 2, baseY + dir * 1.5f), pt(x + colW_, baseY + dir * 1.5f), seed + 3, 1.4f, 0.8f);
            break;
        }
        case BoardArt::Deco: {
            const unsigned gold = look_.pointA, deep = look_.pointB;
            if (a) {
                poly(tri, rgb(gold));
                poly(nested(0.22f), rgb(deep));
                poly(nested(0.40f), rgb(gold));
                poly(nested(0.66f), rgb(deep));
            } else {
                poly(tri, rgb(deep));
                for (float in : {0.0f, 0.24f, 0.48f, 0.70f}) poly(nested(in), rgb(gold, in == 0 ? 1.f : 0.75f), in == 0 ? 1.8f : 1.2f);
            }
            break;
        }
        case BoardArt::Pixel: {
            const int rows = 10;
            const float cell = ph_ / rows, unit = colW_ / 11;
            for (int i = 0; i < rows; ++i) {
                const int wide = std::max(1, 10 - i);  // blocks across
                const float half = wide * unit / 2, y1 = baseY + dir * i * cell, y2 = baseY + dir * (i + 1) * cell;
                const D2D1_RECT_F r = D2D1::RectF(mid - half, std::min(y1, y2), mid + half, std::max(y1, y2));
                fillRect(r, rgb(i % 2 ? shade(col, -0.13f) : col));
                fillRect(D2D1::RectF(r.left, r.top, r.left + unit / 2, r.bottom), rgb(shade(col, 0.35f)));
                fillRect(D2D1::RectF(r.right - unit / 2, r.top, r.right, r.bottom), rgb(shade(col, -0.4f)));
            }
            break;
        }
        case BoardArt::Neon: {
            const auto in = nested(0.10f);
            poly(in, rgb(col, 0.07f));
            for (auto [w, al] : {std::pair{11.f, 0.07f}, {7.f, 0.13f}, {4.f, 0.30f}, {1.8f, 1.0f}}) poly(in, rgb(col, al), w);
            poly(in, rgb(0xFFFFFF, 0.55f), 0.7f);
            break;
        }
        case BoardArt::OldMac: {  // two colours mixed line by line, as on a screen with few colours
            const D2D1_ANTIALIAS_MODE aa = rt_->GetAntialiasMode();
            rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
            const float step = std::max(1.f, colW_ / 28);
            for (float d = 0; d < ph_; d += step) {
                const float half = (colW_ / 2 - 3) * (1 - d / ph_), y = baseY + dir * d;
                const D2D1_RECT_F r = D2D1::RectF(mid - half, std::min(y, y + dir * step), mid + half, std::max(y, y + dir * step));
                fillRect(r, rgb(int(d / step) % 2 ? shade(col, -0.38f) : col));
                fillRect(D2D1::RectF(mid + half * 0.35f, r.top, mid + half, r.bottom), rgb(shade(col, -0.55f), 0.55f));
            }
            rt_->SetAntialiasMode(aa);
            break;
        }
        case BoardArt::OldWin: {
            const D2D1_ANTIALIAS_MODE aa = rt_->GetAntialiasMode();
            rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
            poly(tri, rgb(col));
            poly(tri, rgb(0x000000), 1);
            rt_->SetAntialiasMode(aa);
            break;
        }
        case BoardArt::Terminal: {  // a column of dots, and of colons on every other point
            const float gap = std::max(5.f, ph_ / 14), dot = std::max(1.f, colW_ / 34);
            for (float d = gap / 2; d < ph_; d += gap)
                for (float side : {-1.f, 1.f}) {
                    if (!a && side > 0) continue;
                    const float cx = a ? mid + side * colW_ * 0.09f : mid, y = baseY + dir * d;
                    fillRect(D2D1::RectF(cx - dot, y - dot, cx + dot, y + dot), rgb(col));
                }
            break;
        }
        case BoardArt::Scene: {  // see-through, with a firmer edge
            const float solid = a ? look_.solidA : look_.solidB;
            poly(tri, rgb(col, solid));
            if (solid < 1) poly(tri, rgb(col, std::min(1.f, solid + 0.3f)), 1.2f);
            break;
        }
        default: poly(tri, rgb(col));
    }
}

// Everything that holds still: drawn once into a layer (drawBoard) and again only when the size,
// the board or the side to number changes.
void App::drawBoardArt(bool labels) {
    const float innerL = bx_ + frameX_, innerT = by_ + frameY_, innerB = by_ + bh_ - frameY_;
    const float barX = innerL + 6 * colW_, trayX = barX + barW_ + 6 * colW_;
    const D2D1_RECT_F whole = D2D1::RectF(bx_, by_, bx_ + bw_, by_ + bh_);
    const D2D1_RECT_F half[2] = {D2D1::RectF(innerL, innerT, barX, innerB), D2D1::RectF(barX + barW_, innerT, trayX, innerB)};
    const D2D1_RECT_F tray = D2D1::RectF(trayX + 3, innerT, bx_ + bw_ - 4, innerB);
    const BoardArt art = look_.art;
    const D2D1_ANTIALIAS_MODE aa = rt_->GetAntialiasMode();
    fillRect(whole, rgb(look_.frame));
    if (art == BoardArt::Wood) grain(whole, true, 11, shade(look_.frame, -0.55f), 0.55f);
    for (int i = 0; i < 2; ++i) {
        fillRect(half[i], rgb(look_.felt));
        if (art == BoardArt::Wood) {
            grain(half[i], false, 100 + i * 50, shade(look_.felt, -0.5f), 0.34f);
            brush_->SetColor(rgb(0x000000, 0.45f));
            rt_->DrawRectangle(half[i], brush_.Get(), 2.5f);
        }
    }
    if (art == BoardArt::Scene) {
        const D2D1_RECT_F all = D2D1::RectF(innerL, innerT, trayX, innerB);
        if (labels) sceneRect_ = all;
        if (look_.picture) drawPicture(look_, all, !labels);
        else drawScene(look_.scene, all);
        if (look_.dim > 0) fillRect(all, rgb(look_.felt, look_.dim));
        fillRect(D2D1::RectF(barX, innerT, barX + barW_, innerB), rgb(look_.frame, 0.86f));  // a hint of it behind the bar
        brush_->SetColor(rgb(shade(look_.frame, 0.35f)));
        for (const D2D1_RECT_F& r : half) rt_->DrawRectangle(D2D1::RectF(r.left - 0.5f, r.top - 0.5f, r.right + 0.5f, r.bottom + 0.5f), brush_.Get(), 1);
    }
    fillRect(tray, art == BoardArt::Classic ? rgb(0x4A3220) : art == BoardArt::Ink ? rgb(look_.felt) : rgb(shade(look_.frame, -0.25f)));

    if (art == BoardArt::Ink) {
        for (int i = 0; i < 260; ++i) {  // specks in the paper
            const float x = bx_ + bw_ * noise(i, 1), y = by_ + bh_ * noise(i, 2), s = 0.6f + 1.4f * noise(i, 3);
            brush_->SetColor(rgb(0x8A6A3A, 0.10f + 0.15f * noise(i, 4)));
            rt_->FillEllipse(D2D1::Ellipse(pt(x, y), s, s), brush_.Get());
        }
        int seed = 900;
        for (const D2D1_RECT_F& r : {half[0], half[1], tray, D2D1::RectF(whole.left + 3, whole.top + 3, whole.right - 3, whole.bottom - 3)}) {
            penLine(pt(r.left - 2, r.top), pt(r.right + 2, r.top), ++seed, 1.8f, 0.9f);
            penLine(pt(r.right, r.top - 2), pt(r.right, r.bottom + 2), ++seed, 1.8f, 0.9f);
            penLine(pt(r.right + 2, r.bottom), pt(r.left - 2, r.bottom), ++seed, 1.8f, 0.9f);
            penLine(pt(r.left, r.bottom + 2), pt(r.left, r.top - 2), ++seed, 1.8f, 0.9f);
        }
    } else if (art == BoardArt::Deco) {
        const D2D1_COLOR_F gold = rgb(look_.pointA);
        for (const D2D1_RECT_F& r : {half[0], half[1], tray}) {
            brush_->SetColor(gold);
            rt_->DrawRectangle(D2D1::RectF(r.left - 1.5f, r.top - 1.5f, r.right + 1.5f, r.bottom + 1.5f), brush_.Get(), 1.6f);
        }
        const float barMid = barX + barW_ / 2, size = barW_ * 0.85f;
        fan(barMid, innerB - 2, size, -1, gold);
        fan(barMid, innerT + 2, size, 1, gold);
        const D2D1_COLOR_F faint = rgb(look_.pointA, 0.30f);
        for (const D2D1_RECT_F& r : half) {  // a band of diamonds between the points
            const float my = (innerT + innerB) / 2, hgt = std::min(16.f, (innerB - innerT) / 2 - ph_ - 4);
            if (hgt > 4)
                for (int i = 0; i < 6; ++i) {
                    const float cx = r.left + colW_ * (i + 0.5f), wd = colW_ * 0.42f;
                    poly({pt(cx - wd, my), pt(cx, my - hgt), pt(cx + wd, my), pt(cx, my + hgt)}, faint, 1.3f);
                    poly({pt(cx - wd / 2, my), pt(cx, my - hgt / 2), pt(cx + wd / 2, my), pt(cx, my + hgt / 2)}, faint, 1.0f);
                }
        }
    } else if (art == BoardArt::Pixel) {
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        const float u = std::max(2.f, colW_ / 11);
        for (const D2D1_RECT_F& r : half)
            for (int j = 0; r.top + j * u * 4 < r.bottom - u; ++j)
                for (int i = 0; r.left + (i * 4 + (j % 2) * 2) * u < r.right - u; ++i) {
                    const float x = r.left + (i * 4 + (j % 2) * 2) * u, y = r.top + j * u * 4;
                    fillRect(D2D1::RectF(x, y, x + u, y + u), rgb(0x2B2150));
                }
        for (const D2D1_RECT_F& r : {half[0], half[1], tray}) {
            brush_->SetColor(rgb(0x5B47A8));
            rt_->DrawRectangle(D2D1::RectF(r.left - 1, r.top - 1, r.right + 1, r.bottom + 1), brush_.Get(), 3);
        }
    } else if (art == BoardArt::Neon) {
        for (const D2D1_RECT_F& r : {half[0], half[1], tray})
            for (auto [w, al] : {std::pair{9.f, 0.08f}, {5.f, 0.16f}, {1.5f, 0.9f}}) {
                brush_->SetColor(rgb(0x7C5CFF, al));
                rt_->DrawRectangle(r, brush_.Get(), w);
            }
    }

    if (art == BoardArt::OldMac) {
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        for (const D2D1_RECT_F& r : {half[0], half[1], tray}) {
            if (r.left == tray.left) fillRect(r, rgb(look_.felt));
            for (float y = r.top; y < r.bottom; y += 4) fillRect(D2D1::RectF(r.left, y, r.right, y + 1), rgb(0x1E4A26, 0.8f));
            brush_->SetColor(rgb(0x2F6B3A));
            rt_->DrawRectangle(D2D1::RectF(r.left - 1, r.top - 1, r.right + 1, r.bottom + 1), brush_.Get(), 1);
        }
        for (int i = 0; i < 3; ++i) {  // the grey bevel of the window
            brush_->SetColor(rgb(i == 0 ? 0xF0F0F0 : i == 1 ? 0xBDBDBD : 0x777777));
            rt_->DrawRectangle(D2D1::RectF(whole.left + i + 0.5f, whole.top + i + 0.5f, whole.right - i - 0.5f, whole.bottom - i - 0.5f), brush_.Get(), 1);
        }
    } else if (art == BoardArt::OldWin) {
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        fillRect(D2D1::RectF(whole.left, whole.top, whole.right, whole.top + 1), rgb(0x808080));
        fillRect(D2D1::RectF(whole.left, whole.top, whole.left + 1, whole.bottom), rgb(0x808080));
        fillRect(D2D1::RectF(whole.left, whole.bottom - 1, whole.right, whole.bottom), rgb(0xFFFFFF));
        fillRect(D2D1::RectF(whole.right - 1, whole.top, whole.right, whole.bottom), rgb(0xFFFFFF));
    } else if (art == BoardArt::Terminal) {
        const D2D1_COLOR_F c = rgb(look_.dark, 0.85f);
        const float dash = std::max(4.f, colW_ / 6), rule = std::max(1.f, colW_ / 45);
        auto rowOf = [&](float x1, float x2, float y) {  // +-----+
            for (float x = x1 + dash; x < x2 - dash; x += dash) line(pt(x, y), pt(x + dash * 0.6f, y), c, rule);
            for (float x : {x1, x2}) {
                line(pt(x - dash * 0.4f, y), pt(x + dash * 0.4f, y), c, rule);
                line(pt(x, y - dash * 0.4f), pt(x, y + dash * 0.4f), c, rule);
            }
        };
        auto colOf = [&](float x) {  // | | |
            for (float y = innerT + dash; y < innerB - dash; y += dash * 2) line(pt(x, y), pt(x, y + dash * 1.5f), c, rule);
        };
        for (const D2D1_RECT_F& r : {half[0], half[1], D2D1::RectF(tray.left, tray.top, tray.right - 4, tray.bottom)}) {
            rowOf(r.left, r.right, r.top - 1);
            rowOf(r.left, r.right, r.bottom + 1);
            colOf(r.left);
            colOf(r.right);
        }
        if (labels) text(L"BAR", D2D1::RectF(barX, by_, barX + barW_, innerT), fmtTiny_.Get(), c);
        for (float y = whole.top; y < whole.bottom; y += 3) fillRect(D2D1::RectF(whole.left, y, whole.right, y + 1), rgb(0x000000, 0.35f));
    }

    const D2D1_COLOR_F ink = art == BoardArt::Terminal ? rgb(look_.dark) : art == BoardArt::OldMac || art == BoardArt::OldWin ? rgb(0xD8D8D8) : luminance(look_.frame) > 0.5f ? rgb(0x33271D) : art == BoardArt::Deco ? rgb(look_.pointA) : rgb(0xE8D9B5);
    for (int p0 = 1; p0 <= 24; ++p0) {
        const float x = pointX(p0);
        const bool top = pointTop(p0);
        drawPoint(p0, x, top, innerT, innerB);
        if (!labels) continue;
        // point number from the point of view of the player on turn
        const int label = view_.labelSide == 0 ? p0 : 25 - p0;
        text(std::to_wstring(label), top ? D2D1::RectF(x, by_, x + colW_, innerT) : D2D1::RectF(x, innerB, x + colW_, by_ + bh_), fmtTiny_.Get(), ink);
    }
    rt_->SetAntialiasMode(aa);
    if (labels) text(L"OFF", D2D1::RectF(trayX, by_, bx_ + bw_, innerT), fmtTiny_.Get(), ink);
}

// Runs `draw` on a layer as big as the window and keeps the picture. Null if there is no layer.
ComPtr<ID2D1Bitmap> App::toLayer(const std::function<void()>& draw) {
    ComPtr<ID2D1BitmapRenderTarget> layer;
    ComPtr<ID2D1Bitmap> out;
    if (FAILED(rt_->CreateCompatibleRenderTarget(D2D1::SizeF(W_, H_), layer.GetAddressOf()))) return out;
    ComPtr<ID2D1RenderTarget> keep = rt_;
    rt_ = layer;
    rt_->BeginDraw();
    rt_->Clear(rgb(0x000000, 0));
    rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    draw();
    const bool ok = SUCCEEDED(rt_->EndDraw());
    rt_ = keep;
    if (ok) layer->GetBitmap(out.GetAddressOf());
    return out;
}

void App::drawBoard() {
    const BoardLook want = chosenLook(boardChoice_);
    if (!gradW_ || !(want == look_)) {
        setLook(want);
        boardLayer_.Reset();
    }
    const float key[6] = {W_, H_, bw_, dpiScale_, float(view_.labelSide), bx_};
    if (!boardLayer_ || memcmp(key, boardLayerKey_, sizeof key) != 0) {
        if (look_.picture) pictureBitmap(look_.picture, pictureSide(look_, sceneRect_));  // on the window itself, not on the layer
        boardLayer_ = toLayer([&] { drawBoardArt(true); });
        memcpy(boardLayerKey_, key, sizeof key);
    }
    if (boardLayer_) rt_->DrawBitmap(boardLayer_.Get(), board_, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, board_);
    else drawBoardArt(true);
}

// ------------------------------------------------------------------ checkers
// `lift` (0..1) raises a checker while it moves. Side 0 has the light checkers.
void App::drawChecker(float cx, float cy, int side, int count, float radius, float lift) {
    const float r = (radius > 0 ? radius : cd_ / 2 - 1) * (1.0f + 0.10f * lift);
    const D2D1_POINT_2F c = pt(cx, cy);
    const D2D1_ELLIPSE e = D2D1::Ellipse(c, r, r);
    const unsigned col = side == 0 ? look_.light : look_.dark;
    unsigned number = luminance(col) > 0.5f ? 0x1E1E1E : 0xF4F1EA;
    auto ring = [&](float rr, D2D1_COLOR_F k, float w) {
        brush_->SetColor(k);
        rt_->DrawEllipse(D2D1::Ellipse(c, rr, rr), brush_.Get(), w);
    };
    if (look_.art < BoardArt::Pixel || look_.art == BoardArt::Scene) {  // shadow
        brush_->SetColor(rgb(0x000000, (look_.art == BoardArt::Ink ? 0.18f : 0.35f) - 0.12f * lift));
        rt_->FillEllipse(D2D1::Ellipse(pt(cx + r * (0.08f + 0.25f * lift), cy + r * (0.12f + 0.35f * lift)), r, r), brush_.Get());
    }
    switch (look_.art) {
        case BoardArt::Ink: {
            brush_->SetColor(rgb(col));
            rt_->FillEllipse(e, brush_.Get());
            const D2D1_COLOR_F pen = side == 0 ? rgb(0x33271D) : rgb(0xEAD9B5);
            auto hand = [&](float rr, D2D1_COLOR_F k, float w, int seed) {  // a circle drawn by hand
                D2D1_POINT_2F first{}, last{};
                const int n = r > 14 ? 40 : 16;
                for (int i = 0; i <= n; ++i) {
                    const float a = 2 * kPi * i / n, q = rr * (1 + 0.022f * std::sin(3 * a + seed) + 0.014f * std::sin(7 * a + 2 * seed));
                    const D2D1_POINT_2F p = i == n ? first : pt(cx + q * std::cos(a), cy + q * std::sin(a));
                    if (i) line(last, p, k, w);
                    else first = p;
                    last = p;
                }
            };
            hand(r * 0.98f, rgb(0x33271D), 1.7f, 5 + side);
            if (r > 8) hand(r * 0.66f, pen, 1.1f, 15 + side);
            break;
        }
        case BoardArt::Pixel: {
            const D2D1_ANTIALIAS_MODE aa = rt_->GetAntialiasMode();
            rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
            static const float half[10] = {2.6f, 3.8f, 4.5f, 5, 5, 5, 5, 4.5f, 3.8f, 2.6f};  // a circle in ten rows of blocks
            const float u = r / 5;
            for (int pass = 0; pass < 2; ++pass)
                for (int i = 0; i < 10; ++i) {
                    const float w = half[i] * u, in = pass ? u * 0.6f : 0;
                    const float y = cy + (i - 5) * u + (i == 0 ? in : 0), y2 = cy + (i - 4) * u + (i == 9 ? -in : 0.5f);
                    fillRect(D2D1::RectF(cx - w + in, y, cx + w - in, y2),
                             pass == 0 ? rgb(shade(col, -0.62f)) : rgb(i < 3 ? shade(col, 0.35f) : i > 6 ? shade(col, -0.22f) : col));
                }
            fillRect(D2D1::RectF(cx - 2.6f * u, cy - 3 * u, cx - 1.2f * u, cy - 1.8f * u), rgb(0xFFFFFF, 0.9f));
            rt_->SetAntialiasMode(aa);
            break;
        }
        case BoardArt::Neon: {
            brush_->SetColor(rgb(0x0B0B12));
            rt_->FillEllipse(e, brush_.Get());
            brush_->SetColor(rgb(col, 0.13f));
            rt_->FillEllipse(e, brush_.Get());
            const float k = r * 0.84f, s = std::min(1.f, r / 22);
            ring(k, rgb(col, 0.12f), 9 * s);
            ring(k, rgb(col, 0.32f), 5.5f * s);
            ring(k, rgb(col), 2.6f * s);
            ring(k, rgb(0xFFFFFF, 0.6f), 0.8f * s);
            if (!count) ring(r * 0.42f, rgb(col, 0.75f), 1.4f * s);
            number = col;
            break;
        }
        case BoardArt::OldMac: {
            const D2D1_ANTIALIAS_MODE aa = rt_->GetAntialiasMode();
            rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
            std::vector<D2D1_POINT_2F> out, in;
            for (int i = 0; i < 8; ++i) {
                const float a = kPi * (i + 0.5f) / 4;
                out.push_back(pt(cx + r * 1.03f * std::cos(a), cy + r * 1.03f * std::sin(a)));
                in.push_back(pt(cx + r * 0.66f * std::cos(a), cy + r * 0.66f * std::sin(a)));
            }
            poly(out, rgb(shade(col, -0.18f)));
            poly({out[3], out[4], out[5], out[6], in[6], in[5], in[4], in[3]}, rgb(side == 0 ? 0xFFFFFF : 0xFF6A5E));  // lit from the upper left
            poly({out[7], out[0], out[1], out[2], in[2], in[1], in[0], in[7]}, rgb(shade(col, -0.45f)));
            poly(in, rgb(side == 0 ? 0xEDEDED : col));
            poly(out, rgb(0x000000), 1.5f);
            rt_->SetAntialiasMode(aa);
            break;
        }
        case BoardArt::OldWin: {  // two flat discs, one a little behind the other
            const float q = r * 0.94f, off = r * 0.09f;
            for (float d : {-off, off * 0.6f}) {
                const D2D1_ELLIPSE disc = D2D1::Ellipse(pt(cx + d, cy + d * 0.4f), q, q);
                brush_->SetColor(rgb(col));
                rt_->FillEllipse(disc, brush_.Get());
                brush_->SetColor(rgb(0x000000));
                rt_->DrawEllipse(disc, brush_.Get(), 1.2f);
            }
            break;
        }
        case BoardArt::Terminal: {  // O and X
            const float k = r * 0.62f, w = std::max(1.5f, r * 0.17f);
            brush_->SetColor(rgb(look_.felt));
            rt_->FillEllipse(D2D1::Ellipse(c, r * 0.95f, r * 0.95f), brush_.Get());
            if (side == 0) {
                ring(k * 1.1f, rgb(col, 0.25f), w * 2.2f);
                ring(k * 1.1f, rgb(col), w);
            } else
                for (auto [ww, al] : {std::pair{w * 2.2f, 0.25f}, {w, 1.0f}}) {
                    line(pt(cx - k * 0.85f, cy - k), pt(cx + k * 0.85f, cy + k), rgb(col, al), ww);
                    line(pt(cx + k * 0.85f, cy - k), pt(cx - k * 0.85f, cy + k), rgb(col, al), ww);
                }
            if (count) {  // the number instead of the middle
                brush_->SetColor(rgb(look_.felt));
                rt_->FillEllipse(D2D1::Ellipse(c, r * 0.46f, r * 0.46f), brush_.Get());
            }
            number = col;
            break;
        }
        default: {  // turned and polished: shading from the upper left, a rim, an inner ring, a highlight
            const bool classic = look_.art == BoardArt::Classic;
            ID2D1RadialGradientBrush* g = side == 0 ? gradW_.Get() : gradB_.Get();
            if (g) {
                g->SetCenter(c);
                g->SetGradientOriginOffset(pt(-0.38f * r, -0.42f * r));
                g->SetRadiusX(r * 1.08f);
                g->SetRadiusY(r * 1.08f);
                rt_->FillEllipse(e, g);
            } else {
                brush_->SetColor(rgb(col));
                rt_->FillEllipse(e, brush_.Get());
            }
            const bool light = luminance(col) > 0.5f;
            ring(r, classic ? (side == 0 ? rgb(0x8E826B) : rgb(0x000000, 0.9f)) : rgb(shade(col, -0.6f), 0.95f), 1.2f);
            const float ir = r * 0.68f;
            if (look_.art == BoardArt::Deco && r > 7) {  // a sunburst
                const D2D1_COLOR_F ray = side == 0 ? rgb(0xA07A2C) : rgb(look_.pointA);
                for (int i = 0; i < 16; ++i) {
                    const float a = kPi * i / 8, in = count ? 0.56f : 0.30f, out = i % 2 ? 0.66f : 0.84f;
                    line(pt(cx + in * r * std::cos(a), cy + in * r * std::sin(a)), pt(cx + out * r * std::cos(a), cy + out * r * std::sin(a)), ray, 1.2f);
                }
                ring(r * 0.90f, ray, 1.3f);
                if (!count) ring(r * 0.22f, ray, 1.3f);
            } else if (look_.art == BoardArt::Wood && ir > 4) {  // rings of the lathe and a brass inlay
                for (float q : {0.86f, 0.52f, 0.36f, 0.18f})
                    if (!count || q > 0.5f) ring(r * q, rgb(shade(col, light ? -0.35f : 0.35f), 0.45f), 0.9f);
                ring(ir, rgb(0xD2A94E), 1.6f);
            } else if (ir > 4) {
                ring(ir, classic ? (side == 0 ? rgb(0xA89C83, 0.85f) : rgb(0x000000, 0.75f)) : rgb(shade(col, -0.45f), 0.8f), 1.3f);
                brush_->SetColor(classic ? (side == 0 ? rgb(0xFFFFFF, 0.85f) : rgb(0x7A7A7A, 0.55f)) : rgb(shade(col, 0.55f), light ? 0.85f : 0.45f));
                rt_->DrawEllipse(D2D1::Ellipse(pt(cx + 0.8f, cy + 1.0f), ir, ir), brush_.Get(), 0.9f);
            }
            brush_->SetColor(rgb(0xFFFFFF, light ? 0.55f : 0.20f));
            rt_->FillEllipse(D2D1::Ellipse(pt(cx - 0.34f * r, cy - 0.40f * r), 0.26f * r, 0.16f * r), brush_.Get());
        }
    }
    if (count > 0) text(std::to_wstring(count), D2D1::RectF(cx - r, cy - r, cx + r, cy + r), fmtCenter_.Get(), rgb(number));
}

// A checker borne off, seen from its edge.
void App::drawSlab(D2D1_RECT_F r, int side) {
    const unsigned col = side == 0 ? look_.light : look_.dark;
    if (look_.art == BoardArt::Neon || look_.art == BoardArt::Terminal) {
        fillRect(r, rgb(col, 0.25f));
        brush_->SetColor(rgb(col));
        rt_->DrawRectangle(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), brush_.Get(), 1);
        return;
    }
    const bool classic = look_.art == BoardArt::Classic;
    if (look_.art == BoardArt::Ink || look_.art == BoardArt::OldWin) {
        fillRect(r, rgb(col));
        brush_->SetColor(rgb(look_.art == BoardArt::Ink ? 0x33271D : 0x808080));
        rt_->DrawRectangle(r, brush_.Get(), 1);
        return;
    }
    fillRect(r, classic ? (side == 0 ? rgb(0xE9E2D2) : rgb(0x1A1A1A)) : rgb(col));
    fillRect(D2D1::RectF(r.left, r.top, r.right, r.top + 1.5f), classic ? (side == 0 ? rgb(0xFFFFFF) : rgb(0x555555)) : rgb(shade(col, 0.5f)));
    fillRect(D2D1::RectF(r.left, r.bottom - 1.5f, r.right, r.bottom), classic ? (side == 0 ? rgb(0xB0A48A) : rgb(0x000000)) : rgb(shade(col, -0.5f)));
}

