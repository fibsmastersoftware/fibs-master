// The scenic boards: one picture behind the whole playing area, drawn here from shapes. The same
// "random" numbers every time, so a scene never changes between two drawings.
#include "ui/boards.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "ui/app.h"
#include "ui/scene_tools.h"

void App::fillDown(D2D1_RECT_F r, const std::vector<D2D1_GRADIENT_STOP>& stops) {
    ComPtr<ID2D1GradientStopCollection> c;
    ComPtr<ID2D1LinearGradientBrush> b;
    rt_->CreateGradientStopCollection(stops.data(), UINT32(stops.size()), c.GetAddressOf());
    if (!c) return;
    rt_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(pt(r.left, r.top), pt(r.left, r.bottom)), c.Get(), b.GetAddressOf());
    if (b) rt_->FillRectangle(r, b.Get());
}

// Soft light (or a soft cloud): full in the middle, nothing at the edge.
void App::glow(float x, float y, float rx, float ry, D2D1_COLOR_F c, float core) {
    D2D1_COLOR_F none = c, half = c;
    none.a = 0;
    half.a = c.a * 0.42f;
    const D2D1_GRADIENT_STOP st[4] = {{0, c}, {core, c}, {core + (1 - core) * 0.45f, half}, {1, none}};
    ComPtr<ID2D1GradientStopCollection> coll;
    ComPtr<ID2D1RadialGradientBrush> b;
    rt_->CreateGradientStopCollection(st, 4, coll.GetAddressOf());
    if (!coll) return;
    rt_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(pt(x, y), pt(0, 0), rx, ry), coll.Get(), b.GetAddressOf());
    if (b) rt_->FillEllipse(D2D1::Ellipse(pt(x, y), rx, ry), b.Get());
}

void App::drawScene(int scene, D2D1_RECT_F R) {
    if (scene >= 6) return drawExotic(scene, R);
    const float W = R.right - R.left, H = R.bottom - R.top, u = H / 100;  // u: a hundredth of the height
    auto X = [&](float f) { return R.left + f * W; };
    auto Y = [&](float f) { return R.top + f * H; };
    auto oval = [&](float x, float y, float rx, float ry, D2D1_COLOR_F c) {
        brush_->SetColor(c);
        rt_->FillEllipse(D2D1::Ellipse(pt(x, y), rx, ry), brush_.Get());
    };
    auto stop = [](float at, unsigned c, float a = 1) { return D2D1_GRADIENT_STOP{at, rgb(c, a)}; };
    D2D1_MATRIX_3X2_F before;
    rt_->GetTransform(&before);
    // draws turned by `deg` around (x, y), with (0, 0) there
    auto turned = [&](float x, float y, float deg, const std::function<void()>& draw) {
        rt_->SetTransform(D2D1::Matrix3x2F::Rotation(deg) * D2D1::Matrix3x2F::Translation(x, y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&before));
        draw();
        rt_->SetTransform(before);
    };
    // the land below a line of heights f(0..1), as shares of the height
    auto land = [&](const std::function<float(float)>& f, D2D1_COLOR_F c) {
        std::vector<D2D1_POINT_2F> p = {pt(R.left, R.bottom)};
        const int n = 160;
        for (int i = 0; i <= n; ++i) p.push_back(pt(X(float(i) / n), Y(f(float(i) / n))));
        p.push_back(pt(R.right, R.bottom));
        poly(p, c);
    };
    auto stars = [&](int n, float bottom, unsigned seed) {
        Dice d{seed};
        for (int i = 0; i < n; ++i) {
            const float x = X(d()), y = Y(d() * bottom), s = 0.10f + 0.22f * d() * d(), a = d.in(0.35f, 1);
            oval(x, y, std::max(0.45f, s * u), std::max(0.45f, s * u), rgb(d() < 0.2f ? 0xBFD4FF : d() < 0.2f ? 0xFFE0B8 : 0xFFFFFF, a));
        }
    };
    rt_->PushAxisAlignedClip(R, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    switch (scene) {
        case 0: {  // Nebula
            fillDown(R, {stop(0, 0x070416), stop(0.5f, 0x0E0828), stop(1, 0x060a20)});
            stars(320, 1, 7);
            Dice d{41};
            // gas along a slanting band, in three colours that run into each other
            const unsigned gas[] = {0x7A35C8, 0xC2367A, 0x2F62D8, 0x9A3BD0, 0xE0563F, 0x2E8FD0};
            for (int i = 0; i < 170; ++i) {
                const float t = d(), off = (d() + d() + d() - 1.5f) * 0.42f;
                const float x = X(t), y = Y(0.72f - 0.46f * t + off + 0.06f * std::sin(t * 9));
                const float size = d.in(6, 24) * u;
                const int k = std::clamp(int(t * 3 + d.in(-0.7f, 0.7f)), 0, 2) + (d() < 0.4f ? 3 : 0);
                glow(x, y, size * d.in(1, 1.9f), size, rgb(gas[k], d.in(0.05f, 0.15f)));
            }
            for (int i = 0; i < 26; ++i) {  // the brightest wisps
                const float t = d();
                glow(X(t), Y(0.70f - 0.44f * t + d.in(-0.07f, 0.07f)), d.in(4, 15) * u, d.in(1.5f, 5) * u, rgb(d() < 0.5f ? 0xFFB3D9 : 0xB9CCFF, 0.13f));
            }
            for (int i = 0; i < 34; ++i) {  // dark dust in front
                const float t = d();
                glow(X(t), Y(0.76f - 0.46f * t + d.in(-0.05f, 0.09f)), d.in(5, 16) * u, d.in(2, 6) * u, rgb(0x05030E, 0.26f));
            }
            stars(170, 1, 99);
            for (int i = 0; i < 15; ++i) {  // bright stars with a cross of light
                const float x = X(d()), y = Y(d()), s = d.in(1.4f, 3.6f) * u;
                glow(x, y, s * 1.5f, s * 1.5f, rgb(0xCFE0FF, 0.45f));
                poly({pt(x - s, y), pt(x, y - s * 0.09f), pt(x + s, y), pt(x, y + s * 0.09f)}, rgb(0xFFFFFF, 0.8f));
                poly({pt(x, y - s), pt(x + s * 0.09f, y), pt(x, y + s), pt(x - s * 0.09f, y)}, rgb(0xFFFFFF, 0.8f));
                oval(x, y, s * 0.2f, s * 0.2f, rgb(0xFFFFFF));
            }
            const float px = X(0.76f), py = Y(0.47f), pr = 10.5f * u;  // the planet and its rings
            glow(px, py, pr * 1.7f, pr * 1.7f, rgb(0xF2B27A, 0.22f), 0.5f);
            auto ring = [&](bool front) {
                turned(px, py, -18, [&] {
                    rt_->PushAxisAlignedClip(front ? D2D1::RectF(-4 * pr, 0, 4 * pr, 4 * pr) : D2D1::RectF(-4 * pr, -4 * pr, 4 * pr, 0), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    for (int i = 0; i < 22; ++i) {
                        const float k = 1.42f + i * 0.036f;
                        const float a = i == 11 || i == 12 ? 0.05f : 0.30f + 0.35f * std::fabs(std::sin(i * 1.7f));
                        brush_->SetColor(rgb(i % 3 ? 0xE9C9A0 : 0xC79A78, a));
                        rt_->DrawEllipse(D2D1::Ellipse(pt(0, 0), pr * k, pr * k * 0.27f), brush_.Get(), pr * 0.034f);
                    }
                    rt_->PopAxisAlignedClip();
                });
            };
            ring(false);
            oval(px, py, pr, pr, rgb(0xD98F5C));
            turned(px, py, -18, [&] {  // its bands
                for (int i = -9; i <= 9; ++i) {
                    const float y = i / 10.f, half = std::sqrt(1 - y * y);
                    oval(0, y * pr, half * pr, pr * 0.055f, rgb(i % 3 == 0 ? 0xF4C795 : i % 2 ? 0xB8683F : 0xE2A06C, 0.55f));
                }
            });
            for (int i = 0; i < 12; ++i) {  // the night side
                const float k = i / 12.f;
                ComPtr<ID2D1EllipseGeometry> disc, lit;
                ComPtr<ID2D1PathGeometry> dark;
                ComPtr<ID2D1GeometrySink> sink;
                d2d_->CreateEllipseGeometry(D2D1::Ellipse(pt(px, py), pr, pr), disc.GetAddressOf());
                d2d_->CreateEllipseGeometry(D2D1::Ellipse(pt(px - pr * (0.18f + 0.5f * k), py - pr * (0.12f + 0.34f * k)), pr * 1.12f, pr * 1.12f), lit.GetAddressOf());
                d2d_->CreatePathGeometry(dark.GetAddressOf());
                if (!disc || !lit || !dark || FAILED(dark->Open(sink.GetAddressOf()))) break;
                disc->CombineWithGeometry(lit.Get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, 0.1f, sink.Get());
                sink->Close();
                brush_->SetColor(rgb(0x140818, 0.17f));
                rt_->FillGeometry(dark.Get(), brush_.Get());
            }
            ring(true);
            break;
        }
        case 1: {  // Under the Sea
            fillDown(R, {stop(0, 0x5FD0CE), stop(0.18f, 0x2AA5B8), stop(0.5f, 0x0E6E98), stop(0.8f, 0x07406C), stop(1, 0x052B4E)});
            Dice d{12};
            glow(X(0.32f), Y(-0.05f), 70 * u, 34 * u, rgb(0xE8FFF4, 0.55f));
            for (int i = 0; i < 17; ++i) {  // sunbeams, spreading downwards
                const float x = d.in(-0.02f, 0.75f), w = d.in(0.008f, 0.03f), lean = (x - 0.3f) * 0.55f + 0.05f, len = d.in(0.55f, 0.95f);
                for (int k = 0; k < 4; ++k) {  // fading with depth
                    const float t = len * (1 - k * 0.2f);
                    poly({pt(X(x), Y(-0.02f)), pt(X(x + w), Y(-0.02f)), pt(X(x + w * (1 + 2 * t) + lean * t), Y(t)), pt(X(x + lean * t - w * t), Y(t))},
                         rgb(0xE9FFF6, 0.022f));
                }
            }
            for (int layer = 0; layer < 2; ++layer)  // reefs far away
                land([&](float x) { return 0.80f + 0.05f * layer + 0.05f * hills(x * 3, 2.0f + layer * 3); }, rgb(layer ? 0x0A4470 : 0x0C5682, 0.75f));
            auto fish = [&](float x, float y, float s, float dir, unsigned c, float a) {
                oval(x, y, s, s * 0.42f, rgb(c, a));
                poly({pt(x - dir * s * 0.8f, y), pt(x - dir * s * 1.65f, y - s * 0.5f), pt(x - dir * s * 1.4f, y), pt(x - dir * s * 1.65f, y + s * 0.5f)}, rgb(c, a));
                poly({pt(x + dir * s * 0.25f, y - s * 0.36f), pt(x - dir * s * 0.35f, y - s * 0.78f), pt(x - dir * s * 0.5f, y - s * 0.28f)}, rgb(shade(c, -0.15f), a));
                if (s > 1.3f * u) {
                    fillRect(D2D1::RectF(x - s * 0.08f, y - s * 0.39f, x + s * 0.10f, y + s * 0.39f), rgb(0xFFFFFF, a * 0.7f));
                    oval(x + dir * s * 0.62f, y - s * 0.08f, s * 0.11f, s * 0.11f, rgb(0xFFFFFF, a));
                    oval(x + dir * s * 0.65f, y - s * 0.08f, s * 0.06f, s * 0.06f, rgb(0x0A1A26, a));
                }
            };
            for (int i = 0; i < 46; ++i) {  // a shoal in the distance
                const float a = d() * 2 * kPi, r = std::sqrt(d());
                fish(X(0.66f + 0.13f * r * std::cos(a)), Y(0.42f + 0.075f * r * std::sin(a) + 0.03f * std::cos(a)), d.in(0.7f, 1.1f) * u, -1, 0xBFEAF2, 0.55f);
            }
            for (int i = 0; i < 9; ++i) fish(X(0.12f + 0.032f * i + d.in(-0.01f, 0.01f)), Y(0.52f + d.in(-0.05f, 0.05f)), d.in(1.5f, 2.2f) * u, 1, i % 3 ? 0xFFB03A : 0xFF7F4A, 0.95f);
            fish(X(0.40f), Y(0.46f), 3 * u, 1, 0xFFD54A, 1);
            fish(X(0.87f), Y(0.55f), 2.7f * u, -1, 0xF06A8A, 1);
            // the sandy bed
            auto bed = [](float x) { return 0.90f + 0.022f * hills(x * 2.6f, 0.7f); };
            land(bed, rgb(0xC9B584));
            land([&](float x) { return bed(x) + 0.02f; }, rgb(0xB79F70, 0.8f));
            land([&](float x) { return bed(x) + 0.05f; }, rgb(0x9C855C, 0.7f));
            for (int i = 0; i < 240; ++i) {
                const float x = d();
                oval(X(x), Y(bed(x) + d.in(0.005f, 0.1f)), 0.22f * u, 0.14f * u, rgb(d() < 0.5f ? 0xF2E3B8 : 0x7C6844, 0.6f));
            }
            // coral: branches that split, and round ones
            std::function<void(float, float, float, float, float, unsigned)> branch = [&](float x, float y, float a, float len, float w, unsigned c) {
                const float x2 = x + len * std::sin(a), y2 = y - len * std::cos(a);
                line(pt(x, y), pt(x2, y2), rgb(c), w);
                oval(x2, y2, w * 0.55f, w * 0.55f, rgb(shade(c, 0.18f)));
                if (len < 1.1f * u) return;
                branch(x2, y2, a - d.in(0.25f, 0.6f), len * 0.72f, w * 0.74f, c);
                branch(x2, y2, a + d.in(0.25f, 0.6f), len * 0.72f, w * 0.74f, c);
            };
            const unsigned reef[] = {0xFF6F61, 0xF7A6B8, 0xB56BD6, 0xFF9A3C, 0xE8486E};
            for (int i = 0; i < 15; ++i) {
                const float x = (i + d.in(0.1f, 0.9f)) / 15;
                const unsigned c = reef[int(d() * 4.99f)];
                if (i % 3 == 2) {
                    const float r = d.in(2.4f, 4.4f) * u, y = Y(bed(x) + 0.012f);
                    oval(X(x), y, r * 1.25f, r, rgb(shade(c, -0.25f)));
                    oval(X(x) - r * 0.12f, y - r * 0.12f, r * 1.05f, r * 0.8f, rgb(c));
                    for (int k = 0; k < 16; ++k) oval(X(x) + r * d.in(-0.8f, 0.7f), y - r * d.in(-0.1f, 0.7f), r * 0.09f, r * 0.07f, rgb(shade(c, 0.4f), 0.8f));
                } else {
                    branch(X(x), Y(bed(x) + 0.03f), d.in(-0.15f, 0.15f), d.in(2.8f, 4.2f) * u, 0.95f * u, c);
                }
            }
            for (int i = 0; i < 26; ++i) {  // sea grass
                const float x = d(), h = d.in(5, 12) * u, sway = d.in(-1, 1) * 2 * u;
                D2D1_POINT_2F last = pt(X(x), Y(bed(x) + 0.04f));
                for (int k = 1; k <= 8; ++k) {
                    const float t = k / 8.f;
                    const D2D1_POINT_2F q = pt(X(x) + sway * std::sin(t * 4), Y(bed(x) + 0.04f) - h * t);
                    line(last, q, rgb(i % 2 ? 0x2E9C6A : 0x1F7F62, 0.9f), 0.65f * u * (1.1f - t));
                    last = q;
                }
            }
            for (int i = 0; i < 46; ++i) {  // bubbles
                const float col = 0.08f + 0.22f * int(d() * 4.99f), r = d.in(0.25f, 0.95f) * u;
                const float x = X(col + d.in(-0.018f, 0.018f)), y = Y(d.in(0.05f, 0.86f));
                brush_->SetColor(rgb(0xF0FFFF, 0.6f));
                rt_->DrawEllipse(D2D1::Ellipse(pt(x, y), r, r), brush_.Get(), std::max(0.7f, 0.12f * u));
                oval(x - r * 0.35f, y - r * 0.35f, r * 0.25f, r * 0.25f, rgb(0xFFFFFF, 0.8f));
            }
            break;
        }
        case 2: {  // Northern Lights
            fillDown(R, {stop(0, 0x050A1C), stop(0.45f, 0x0A2342), stop(0.75f, 0x15506A), stop(1, 0x1B5F70)});
            stars(420, 0.75f, 5);
            // curtains of light: many thin strips, green below and violet above
            const D2D1_GRADIENT_STOP st[5] = {stop(0, 0x9B5CFF, 0), stop(0.35f, 0x8C6CFF, 0.28f), stop(0.7f, 0x38E8A0, 0.55f), stop(0.93f, 0xA8FFD0, 0.75f), stop(1, 0x5CFFB0, 0)};
            ComPtr<ID2D1GradientStopCollection> coll;
            ComPtr<ID2D1LinearGradientBrush> b;
            rt_->CreateGradientStopCollection(st, 5, coll.GetAddressOf());
            if (coll) rt_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(pt(0, 0), pt(0, 1)), coll.Get(), b.GetAddressOf());
            if (b)
                for (int c = 0; c < 3; ++c) {
                    const int n = 230;
                    for (int i = 0; i < n; ++i) {
                        const float t = float(i) / n, wave = std::sin(t * (5 + c) + c * 2.1f) * 0.09f + std::sin(t * 13 + c) * 0.025f;
                        const float base = 0.40f + 0.12f * c + wave, tall = 0.30f + 0.10f * std::sin(t * 7 + c * 1.3f) + 0.05f * std::sin(t * 61 + c * 5);
                        b->SetStartPoint(pt(0, Y(base - tall)));
                        b->SetEndPoint(pt(0, Y(base)));
                        b->SetOpacity((c == 1 ? 0.75f : 0.5f) * (0.62f + 0.38f * std::sin(t * 47 + c * 3) * std::sin(t * 23)));
                        rt_->FillRectangle(D2D1::RectF(X(t), Y(base - tall), X(t + 1.6f / n), Y(base)), b.Get());
                    }
                    glow(X(0.2f + 0.3f * c), Y(0.38f + 0.1f * c), 60 * u, 16 * u, rgb(0x3CF0A8, 0.13f));
                }
            Dice d{77};
            // mountains: each peak has a lit and a dark side, and snow running down from the top
            for (int row = 0; row < 2; ++row) {
                const int n = row ? 6 : 8;
                for (int i = 0; i <= n; ++i) {
                    const float cx = X((i + d.in(-0.25f, 0.25f)) / n), top = Y((row ? 0.62f : 0.53f) + d.in(0, 0.09f)), foot = Y(row ? 0.92f : 0.84f);
                    const float half = (foot - top) * d.in(1.0f, 1.35f);
                    const unsigned rock = row ? 0x14304A : 0x25506C;
                    poly({pt(cx, top), pt(cx + half, foot), pt(cx - half, foot)}, rgb(rock));
                    poly({pt(cx, top), pt(cx + half * 0.12f, top + (foot - top) * 0.45f), pt(cx - half * 0.05f, foot), pt(cx - half, foot)}, rgb(shade(rock, 0.13f)));
                    std::vector<D2D1_POINT_2F> cap = {pt(cx, top)};
                    const float reach = 0.36f;
                    for (int k = 0; k <= 8; ++k) {  // a ragged lower edge
                        const float t = 1 - k / 4.f, depth = reach * (std::fabs(t) > 0.99f ? 1.f : (k % 2 ? d.in(0.55f, 0.8f) : d.in(0.95f, 1.35f)));
                        cap.push_back(pt(cx + half * reach * t, top + (foot - top) * std::max(std::fabs(t) * reach, depth)));
                    }
                    poly(cap, rgb(row ? 0xDDF1F4 : 0xB4D8DE));
                    poly({pt(cx, top), pt(cx + half * reach, top + (foot - top) * reach), pt(cx + half * 0.10f, top + (foot - top) * reach * 1.1f)}, rgb(0x6FA0B4, 0.65f));
                }
            }
            land([](float x) { return 0.86f + 0.02f * hills(x * 3, 1); }, rgb(0xA9D3D8));
            land([](float x) { return 0.90f + 0.02f * hills(x * 3, 4); }, rgb(0x86B6C2));
            for (int row = 0; row < 3; ++row)  // pines, the nearest last
                for (int i = 0; i < 34 - row * 6; ++i) {
                    const float x = X((i + d()) / (34 - row * 6)), foot = Y(0.89f + 0.05f * row + d.in(-0.01f, 0.01f)), h = d.in(6, 10) * (1 + 0.45f * row) * u;
                    const unsigned c = row == 0 ? 0x1D4653 : row == 1 ? 0x103240 : 0x081E2A;
                    fillRect(D2D1::RectF(x - h * 0.03f, foot - h * 0.1f, x + h * 0.03f, foot + h * 0.05f), rgb(shade(c, -0.4f)));
                    for (int k = 0; k < 5; ++k) {
                        const float y = foot - h * (0.08f + 0.17f * k), w = h * (0.27f - 0.045f * k);
                        poly({pt(x, y - h * 0.30f), pt(x + w, y), pt(x, y - h * 0.05f), pt(x - w, y)}, rgb(c));
                        line(pt(x - w * 0.9f, y - h * 0.015f), pt(x - w * 0.2f, y - h * 0.16f), rgb(0xCFEFF0, 0.28f), std::max(0.6f, h * 0.018f));
                    }
                }
            break;
        }
        case 3: {  // City at Night
            const float shore = 0.70f;
            fillDown(D2D1::RectF(R.left, R.top, R.right, Y(shore)), {stop(0, 0x160D33), stop(0.4f, 0x4A1F5C), stop(0.72f, 0xB2455A), stop(0.92f, 0xF08A4B), stop(1, 0xFFC27A)});
            stars(130, 0.32f, 21);
            Dice d{31};
            const float mx = X(0.70f), my = Y(0.36f), mr = 12.5f * u;
            glow(mx, my, mr * 2.7f, mr * 2.7f, rgb(0xFFE3B0, 0.40f), 0.25f);
            oval(mx, my, mr, mr, rgb(0xFFEBC6));
            for (int i = 0; i < 12; ++i) {  // the moon's seas
                const float a = d() * 2 * kPi, r = mr * 0.72f * std::sqrt(d()), s = mr * d.in(0.07f, 0.24f);
                oval(mx + r * std::cos(a), my + r * std::sin(a), s, s * 0.85f, rgb(0xDDBB90, 0.45f));
            }
            for (int i = 0; i < 9; ++i) glow(X(d()), Y(d.in(0.36f, 0.56f)), d.in(18, 40) * u, d.in(0.8f, 1.8f) * u, rgb(0x3A1848, 0.5f));
            struct Tower { float x, w, top; unsigned c; int kind; };
            std::vector<Tower> towers;
            for (int row = 0; row < 3; ++row) {
                for (float x = -0.02f; x < 1.0f;) {
                    const float w = d.in(0.022f, 0.05f) * (1 + 0.18f * row);
                    const float middle = 1 - std::fabs(x - 0.36f) * 1.1f;  // higher downtown
                    towers.push_back({x, w, shore - d.in(0.06f, 0.20f + 0.05f * row) * (0.55f + 0.9f * std::max(0.f, middle)) - (row == 0 ? 0.10f : 0.02f),
                                      row == 0 ? 0x5A2A5Cu : row == 1 ? 0x2E1740u : 0x160C26u, int(d() * 5)});
                    x += w * (row == 0 ? 0.95f : d.in(0.95f, 1.35f));
                }
            }
            auto city = [&](bool mirror) {
                Dice w{55};
                const float base = Y(shore);
                auto at = [&](float y) { return mirror ? base + (base - y) * 0.62f : y; };
                auto box = [&](float x1, float y1, float x2, float y2, D2D1_COLOR_F c) { fillRect(D2D1::RectF(x1, std::min(at(y1), at(y2)), x2, std::max(at(y1), at(y2))), c); };
                for (const Tower& t : towers) {
                    const float x1 = X(t.x), x2 = X(t.x + t.w), top = Y(t.top), mid = (x1 + x2) / 2;
                    box(x1, top, x2, base, rgb(t.c));
                    if (t.kind == 0) box(x1 + (x2 - x1) * 0.2f, top - 2.2f * u, x2 - (x2 - x1) * 0.2f, top, rgb(t.c));
                    if (t.kind == 1) {
                        poly({pt(x1, at(top)), pt(mid, at(top - 4 * u)), pt(x2, at(top))}, rgb(t.c));
                        line(pt(mid, at(top - 3 * u)), pt(mid, at(top - 7.5f * u)), rgb(t.c), std::max(0.8f, 0.3f * u));
                        oval(mid, at(top - 7.5f * u), 0.35f * u, 0.35f * u, rgb(0xFF5A4A));
                    }
                    const float cw = 1.15f * u, ch = 1.55f * u;
                    if (t.c == 0x5A2A5Cu) {  // far away: a few faint lights
                        for (float y = top + ch; y < base - ch; y += ch * 1.3f)
                            for (float x = x1 + cw * 0.6f; x < x2 - cw; x += cw * 1.2f)
                                if (w() < 0.25f) box(x, y, x + cw * 0.4f, y + ch * 0.35f, rgb(0xFFC98A, 0.5f));
                        continue;
                    }
                    for (float y = top + ch * 0.8f; y < base - ch; y += ch)
                        for (float x = x1 + cw * 0.5f; x < x2 - cw * 0.8f; x += cw) {
                            const float r = w();
                            if (r < 0.46f) box(x, y, x + cw * 0.55f, y + ch * 0.5f, rgb(r < 0.05f ? 0x9FD8FF : r < 0.25f ? 0xFFE3A0 : 0xFFB95E, 0.55f + 0.45f * w()));
                        }
                    line(pt(x1 + 0.5f, at(top)), pt(x1 + 0.5f, at(base)), rgb(0xFFB08A, 0.25f), 1);
                }
            };
            const D2D1_RECT_F water = D2D1::RectF(R.left, Y(shore), R.right, R.bottom);
            fillDown(water, {stop(0, 0xE88A55), stop(0.25f, 0x9A3F5C), stop(0.7f, 0x3A1A48), stop(1, 0x150C2A)});
            rt_->PushAxisAlignedClip(water, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            city(true);
            fillDown(water, {stop(0, 0x2A1238, 0.25f), stop(1, 0x120A24, 0.75f)});
            for (int i = 0; i < 520; ++i) {  // ripples cut the reflections
                const float f = d(), y = Y(shore + (1 - shore) * f), len = d.in(1, 6) * u * (0.5f + f), x = X(d());
                line(pt(x, y), pt(x + len, y), rgb(d() < 0.6f ? 0x1A0E2E : 0xF2A070, d.in(0.12f, 0.38f)), std::max(0.7f, 0.26f * u));
            }
            for (int i = 0; i < 80; ++i) {  // the moon on the water
                const float f = d(), y = Y(shore + (1 - shore) * f), half = d.in(1, 5) * u * (0.5f + f);
                const float x = mx + (d() - 0.5f) * mr * (0.7f + f);
                line(pt(x - half, y), pt(x + half, y), rgb(0xFFE6B8, 0.5f * (1 - f * 0.6f)), std::max(0.8f, 0.36f * u));
            }
            rt_->PopAxisAlignedClip();
            city(false);
            fillRect(D2D1::RectF(R.left, Y(shore) - 0.5f * u, R.right, Y(shore) + 0.35f * u), rgb(0x0E0818));
            break;
        }
        case 4: {  // Desert Sunset
            fillDown(R, {stop(0, 0x3B2260), stop(0.22f, 0x7E3170), stop(0.42f, 0xD9574F), stop(0.56f, 0xF79A45), stop(0.66f, 0xFFD27A), stop(1, 0xFFD27A)});
            stars(60, 0.18f, 3);
            Dice d{17};
            const float sx = X(0.33f), sy = Y(0.545f), sr = 8.5f * u;
            glow(sx, sy, 62 * u, 36 * u, rgb(0xFFE08A, 0.55f));
            glow(sx, sy, sr * 2.2f, sr * 2.2f, rgb(0xFFF3C0, 0.8f), 0.35f);
            oval(sx, sy, sr, sr, rgb(0xFFF6D2));
            for (int i = 0; i < 24; ++i) {  // thin clouds, lit from below
                const float x = X(d()), y = Y(d.in(0.12f, 0.50f)), w = d.in(10, 34) * u;
                glow(x, y, w, d.in(0.5f, 1.3f) * u, rgb(0x6B2A5E, 0.45f));
                glow(x, y + 0.6f * u, w * 0.8f, 0.55f * u, rgb(0xFFC07A, 0.55f));
            }
            for (int i = 0; i < 7; ++i) {  // rocks on the horizon
                const float x = X(d.in(0.58f, 1.02f)), w = d.in(3, 9) * u, h = d.in(3, 9) * u, y = Y(0.63f);
                poly({pt(x - w, y), pt(x - w * 0.8f, y - h), pt(x + w * 0.7f, y - h * d.in(0.85f, 1)), pt(x + w, y)}, rgb(0xA8474F, 0.8f));
            }
            const unsigned dune[] = {0xE58A4C, 0xCE6A3F, 0xAE4C38, 0x823332, 0x56222C};
            for (int k = 0; k < 5; ++k) {
                auto ridge = [k](float x) { return 0.605f + 0.082f * k + (0.022f + 0.008f * k) * hills(x * (2.0f + 0.3f * k), 1.3f + k * 2.4f); };
                land(ridge, rgb(dune[k]));
                // the slopes away from the sun lie in shadow, below each crest
                for (int s = 1; s <= 9; ++s)
                    land([&](float x) {
                        const float slope = (ridge(x + 0.01f) - ridge(x - 0.01f)) * 50;
                        return ridge(x) + 0.0075f * s + std::max(0.f, slope * (x > 0.33f ? -1.f : 1.f)) * 0.085f;
                    }, rgb(shade(dune[k], -0.30f), 0.10f));
                for (int i = 0; i < 160; ++i) {
                    const float t = i / 160.f;
                    line(pt(X(t), Y(ridge(t))), pt(X(t + 1 / 160.f), Y(ridge(t + 1 / 160.f))), rgb(0xFFE0A0, 0.75f - 0.12f * k), std::max(0.8f, 0.26f * u));
                }
                for (int i = 0; i < 26 && k > 1; ++i) {  // wind ripples
                    const float x = d(), y = d.in(0.025f, 0.07f), len = d.in(0.03f, 0.08f);
                    for (int s = 0; s < 6; ++s)
                        line(pt(X(x + len * s / 6), Y(ridge(x + len * s / 6) + y)), pt(X(x + len * (s + 1) / 6), Y(ridge(x + len * (s + 1) / 6) + y)), rgb(shade(dune[k], 0.22f), 0.35f), 0.8f);
                }
                if (k == 1) {  // a caravan on the second ridge
                    for (int i = 0; i < 4; ++i) {
                        const float f = 0.64f + 0.052f * i, s = (3.1f - 0.12f * i) * u, x = X(f), y = Y(ridge(f)) - s * 1.02f;
                        const D2D1_COLOR_F c = rgb(0x3A1626);
                        oval(x, y, s * 0.72f, s * 0.36f, c);
                        poly({pt(x - s * 0.42f, y - s * 0.2f), pt(x - s * 0.05f, y - s * 0.86f), pt(x + s * 0.34f, y - s * 0.2f)}, c);  // hump
                        poly({pt(x - s * 0.55f, y + s * 0.12f), pt(x - s * 0.98f, y - s * 0.62f), pt(x - s * 0.80f, y - s * 0.68f), pt(x - s * 0.38f, y - s * 0.16f)}, c);  // neck
                        oval(x - s * 1.03f, y - s * 0.68f, s * 0.25f, s * 0.12f, c);
                        for (float leg : {-0.50f, -0.34f, 0.36f, 0.52f}) line(pt(x + leg * s, y + s * 0.1f), pt(x + (leg + 0.05f * (i % 2 ? 1 : -1)) * s, y + s * 1.12f), c, s * 0.10f);
                        line(pt(x + s * 0.68f, y - s * 0.05f), pt(x + s * 0.80f, y + s * 0.38f), c, s * 0.05f);
                        if (i % 2 == 0) {  // a rider
                            poly({pt(x - s * 0.24f, y - s * 0.62f), pt(x - s * 0.05f, y - s * 1.42f), pt(x + s * 0.17f, y - s * 0.62f)}, c);
                            oval(x - s * 0.05f, y - s * 1.44f, s * 0.14f, s * 0.15f, c);
                        }
                    }
                }
            }
            break;
        }
        default: {  // Zen Garden
            fillDown(R, {stop(0, 0xE3D8C0), stop(0.5f, 0xD8CBAF), stop(1, 0xCBBD9E)});
            Dice d{9};
            for (int i = 0; i < 1500; ++i) oval(X(d()), Y(d()), 0.16f * u, 0.16f * u, rgb(d() < 0.5f ? 0xFFF8E6 : 0x9C8C6C, 0.35f));
            struct Stone { float x, y, rx, ry; } stones[2] = {{X(0.27f), Y(0.50f), 11 * u, 6.6f * u}, {X(0.73f), Y(0.545f), 7.4f * u, 4.8f * u}};
            const float gap = 2.1f * u;
            auto groove = [&](const std::vector<D2D1_POINT_2F>& p) {  // a furrow: dark on one side, light on the other
                for (size_t i = 1; i < p.size(); ++i) {
                    line(p[i - 1], p[i], rgb(0x8F7F60, 0.55f), 0.55f * u);
                    line(pt(p[i - 1].x, p[i - 1].y + 0.6f * u), pt(p[i].x, p[i].y + 0.6f * u), rgb(0xFFF9E8, 0.75f), 0.45f * u);
                }
            };
            const int rings = 5;
            // how far a place is from a stone: 1 at its edge
            auto closeTo = [&](const Stone& s, float x, float y, float extra) {
                const float a = (x - s.x) / (s.rx + extra), b = (y - s.y) / (s.ry + extra);
                return a * a + b * b;
            };
            for (float y = R.top + gap * 0.5f; y < R.bottom; y += gap) {  // straight furrows, up to the rings
                std::vector<D2D1_POINT_2F> run;
                for (float x = R.left; x <= R.right + 2; x += 0.8f * u) {
                    bool inside = false;
                    for (const Stone& s : stones) inside = inside || closeTo(s, x, y, gap * (rings + 0.4f)) < 1;
                    if (inside) {
                        groove(run);
                        run.clear();
                    } else {
                        run.push_back(pt(x, y + 0.35f * u * std::sin(x / (9 * u))));
                    }
                }
                groove(run);
            }
            for (const Stone& s : stones)
                for (int k = 1; k <= rings; ++k) {
                    std::vector<D2D1_POINT_2F> p;
                    for (int i = 0; i <= 90; ++i) {
                        const float a = 2 * kPi * i / 90;
                        p.push_back(pt(s.x + (s.rx + gap * k) * std::cos(a), s.y + (s.ry + gap * k) * std::sin(a)));
                    }
                    groove(p);
                }
            for (const Stone& s : stones) {
                glow(s.x + s.rx * 0.22f, s.y + s.ry * 0.5f, s.rx * 1.35f, s.ry * 1.1f, rgb(0x4A3D28, 0.55f), 0.5f);
                auto outline = [&](float k, float dx, float dy) {
                    std::vector<D2D1_POINT_2F> p;
                    for (int i = 0; i < 48; ++i) {
                        const float a = 2 * kPi * i / 48, r = k * (1 + 0.05f * std::sin(3 * a + s.x) + 0.035f * std::sin(5 * a + 1));
                        p.push_back(pt(s.x + dx * s.rx + s.rx * r * std::cos(a), s.y + dy * s.ry + s.ry * r * std::sin(a)));
                    }
                    return p;
                };
                poly(outline(1, 0, 0), rgb(0x4C4F50));
                for (int k = 1; k < 9; ++k) poly(outline(1 - k * 0.095f, -0.030f * k, -0.045f * k), rgb(blend(0x5A5E5E, 0xA3A8A2, k / 9.f), 0.6f));
                for (int i = 0; i < 90; ++i) {  // speckles
                    const float a = d() * 2 * kPi, r = 0.86f * std::sqrt(d());
                    oval(s.x + s.rx * r * std::cos(a), s.y + s.ry * r * std::sin(a), 0.2f * u, 0.15f * u, rgb(d() < 0.5f ? 0x2E3233 : 0xC8CCC4, 0.45f));
                }
                for (int i = 0; i < 150; ++i) {  // moss, thickest on the lower left
                    const float a = d.in(0.35f, 1.12f) * kPi, r = d.in(0.45f, 0.98f), sz = d.in(0.5f, 1.4f) * u;
                    oval(s.x + s.rx * r * std::cos(a), s.y + s.ry * r * std::sin(a), sz, sz * 0.6f, rgb(blend(0x4F7038, 0x8FAE55, d()), 0.7f));
                }
            }
            // a cherry branch from the upper right
            struct Twig { float x, y; };
            std::vector<Twig> tips;
            std::function<void(float, float, float, float, float, int)> grow = [&](float x, float y, float a, float len, float w, int left) {
                const int n = 7;
                for (int i = 0; i < n; ++i) {
                    a += d.in(-0.14f, 0.14f);
                    const float x2 = x + len / n * std::cos(a), y2 = y + len / n * std::sin(a);
                    line(pt(x + 0.8f * u, y + 1.3f * u), pt(x2 + 0.8f * u, y2 + 1.3f * u), rgb(0x5A4A30, 0.20f), w);  // its shadow
                    line(pt(x, y), pt(x2, y2), rgb(0x4A2E26), w);
                    line(pt(x, y - w * 0.25f), pt(x2, y2 - w * 0.25f), rgb(0x8A6252, 0.7f), w * 0.3f);
                    x = x2; y = y2; w *= 0.95f;
                    if (left < 3) tips.push_back({x, y});
                    if (left > 0 && (i == 2 || i == 4)) grow(x, y, a + (i == 2 ? 1 : -1) * d.in(0.45f, 0.85f), len * 0.52f, w * 0.6f, left - 1);
                }
                tips.push_back({x, y});
            };
            grow(X(1.02f), Y(0.10f), kPi - 0.42f, 74 * u, 2.3f * u, 2);
            auto petal = [&](float x, float y, float s, float deg, unsigned c, float al) { turned(x, y, deg, [&] { oval(0, -s * 0.62f, s * 0.42f, s * 0.62f, rgb(c, al)); }); };
            for (const Twig& t : tips) {
                if (d() < 0.35f) continue;
                const float s = d.in(1.1f, 2.0f) * u, x = t.x + d.in(-1.2f, 1.2f) * u, y = t.y + d.in(-1.2f, 1.2f) * u, turn = d() * 72;
                for (int k = 0; k < 5; ++k) petal(x, y, s, turn + 72 * k, k % 2 ? 0xFFC4D6 : 0xFFDCE7, 1);
                oval(x, y, s * 0.22f, s * 0.22f, rgb(0xD2527E));
                for (int k = 0; k < 5; ++k) oval(x + s * 0.42f * std::cos(k * 1.257f), y + s * 0.42f * std::sin(k * 1.257f), s * 0.07f, s * 0.07f, rgb(0xF2C14E));
            }
            for (int i = 0; i < 48; ++i) petal(X(d()), Y(d()), d.in(1.0f, 1.7f) * u, d() * 360, d() < 0.5f ? 0xF7AFC6 : 0xFFD3E0, 0.95f);
        }
    }
    rt_->PopAxisAlignedClip();
}
