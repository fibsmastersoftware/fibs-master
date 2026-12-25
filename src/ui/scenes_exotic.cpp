// The exotic boards: twelve more pictures behind the whole playing area (scenes.cpp has the first six). Drawn here from
// shapes, with the same "random" numbers every time. What matters lies between the points, where nothing covers it.
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "ui/app.h"
#include "ui/scene_tools.h"

void App::drawExotic(int scene, D2D1_RECT_F R) {
    using P = D2D1_POINT_2F;
    const float W = R.right - R.left, H = R.bottom - R.top, u = H / 100;  // u: a hundredth of the height
    auto X = [&](float f) { return R.left + f * W; };
    auto Y = [&](float f) { return R.top + f * H; };
    auto oval = [&](float x, float y, float rx, float ry, D2D1_COLOR_F c) {
        brush_->SetColor(c);
        rt_->FillEllipse(D2D1::Ellipse(pt(x, y), rx, ry), brush_.Get());
    };
    auto ring = [&](float x, float y, float r, D2D1_COLOR_F c, float w) {
        brush_->SetColor(c);
        rt_->DrawEllipse(D2D1::Ellipse(pt(x, y), r, r), brush_.Get(), w);
    };
    auto stop = [](float at, unsigned c, float a = 1) { return D2D1_GRADIENT_STOP{at, rgb(c, a)}; };
    // points on a circle whose radius changes with the angle
    auto round = [&](float x, float y, int n, const std::function<float(float)>& radius, float turn = 0) {
        std::vector<P> p;
        for (int i = 0; i < n; ++i) {
            const float a = turn + 2 * kPi * i / n, r = radius(a - turn);
            p.push_back(pt(x + r * std::cos(a), y + r * std::sin(a)));
        }
        return p;
    };
    auto path = [&](const std::vector<P>& p, D2D1_COLOR_F c, float w) {
        for (size_t i = 1; i < p.size(); ++i) line(p[i - 1], p[i], c, w);
    };
    auto land = [&](const std::function<float(float)>& f, D2D1_COLOR_F c) {
        std::vector<P> p = {pt(R.left, R.bottom)};
        for (int i = 0; i <= 140; ++i) p.push_back(pt(X(i / 140.f), Y(f(i / 140.f))));
        p.push_back(pt(R.right, R.bottom));
        poly(p, c);
    };
    auto shadeEdges = [&](unsigned c, float a) {  // darker towards the four sides
        for (int i = 0; i < 8; ++i) {
            brush_->SetColor(rgb(c, a * (1 - i / 8.f)));
            const float in = i * 1.1f * u;
            rt_->DrawRectangle(D2D1::RectF(R.left + in, R.top + in, R.right - in, R.bottom - in), brush_.Get(), 1.2f * u);
        }
    };
    Dice d{unsigned(scene) * 97 + 13};
    rt_->PushAxisAlignedClip(R, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    switch (scene) {
        case 6: {  // Riad: glazed star tiles
            fillRect(R, rgb(0xEBDDBF));
            const float s = H / 6;
            const int nx = int(W / s) + 2;
            const float x0 = (R.left + R.right) / 2 - nx * s / 2;
            const unsigned cross[] = {0x1E7F78, 0x237F86, 0x1B6F6C}, star[] = {0x1D4F8C, 0x24599A, 0x18437A};
            for (int j = -1; j <= 6; ++j)
                for (int i = 0; i <= nx; ++i) {  // the crosses between the stars
                    const float x = x0 + i * s, y = R.top + (j + 0.5f) * s, k = s * 0.5f;
                    const unsigned c = cross[int(d() * 2.99f)];
                    std::vector<P> p;
                    for (int q = 0; q < 4; ++q) {
                        const float a = q * kPi / 2, ca = std::cos(a), sa = std::sin(a);
                        for (auto [px, py] : {std::pair{0.46f, -0.17f}, {0.70f, 0.f}, {0.46f, 0.17f}, {0.19f, 0.19f}})
                            p.push_back(pt(x + k * 1.25f * (px * ca - py * sa), y + k * 1.25f * (px * sa + py * ca)));
                    }
                    poly(p, rgb(c));
                    poly(p, rgb(0xFFF6DF, 0.9f), 0.45f * u);
                    oval(x, y, s * 0.09f, s * 0.09f, rgb(0xE0A030));
                }
            for (int j = 0; j <= 6; ++j)
                for (int i = 0; i < nx; ++i) {
                    const float x = x0 + (i + 0.5f) * s, y = R.top + j * s;
                    auto pointed = [&](float r, float in) {
                        std::vector<P> p;
                        for (int k = 0; k < 16; ++k) p.push_back(pt(x + s * (k % 2 ? r * in : r) * std::cos(k * kPi / 8), y + s * (k % 2 ? r * in : r) * std::sin(k * kPi / 8)));
                        return p;
                    };
                    poly(pointed(0.47f, 0.765f), rgb(star[int(d() * 2.99f)]));
                    poly(pointed(0.47f, 0.765f), rgb(0xFFF6DF, 0.9f), 0.45f * u);
                    poly(pointed(0.33f, 0.765f), rgb(0xF6EBD0));
                    poly(pointed(0.29f, 0.72f), rgb(0xBF4B2A));
                    poly(pointed(0.19f, 0.62f), rgb(0xE9B23F));
                    oval(x, y, s * 0.055f, s * 0.055f, rgb(0x1D4F8C));
                    glow(x - s * 0.14f, y - s * 0.16f, s * 0.22f, s * 0.12f, rgb(0xFFFFFF, 0.22f));  // the glaze
                }
            glow(X(0.3f), Y(0.1f), 80 * u, 50 * u, rgb(0xFFF1C8, 0.22f));
            shadeEdges(0x1A1208, 0.10f);
            break;
        }
        case 7: {  // Great Wave: flat colours, in the manner of a woodblock print
            fillDown(R, {stop(0, 0xC9B98F), stop(0.25f, 0xE9DDBE), stop(0.6f, 0xF1E6C9), stop(1, 0xE3D3A8)});
            oval(X(0.72f), Y(0.36f), 13 * u, 13 * u, rgb(0xC8402F));
            for (int i = 0; i < 7; ++i) {  // bands of cloud
                const float y = Y(0.10f + 0.065f * i), x = X(d.in(0.05f, 0.75f)), w = d.in(22, 46) * u;
                brush_->SetColor(rgb(i % 2 ? 0xFBF4DF : 0xD8C79C, 0.75f));
                rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + 1.7f * u), 0.85f * u, 0.85f * u), brush_.Get());
            }
            const P top = pt(X(0.50f), Y(0.36f));  // the snowy mountain far away
            poly({pt(top.x - 34 * u, Y(0.62f)), pt(top.x - 12 * u, Y(0.45f)), pt(top.x - 3 * u, top.y), pt(top.x + 3 * u, top.y), pt(top.x + 12 * u, Y(0.45f)), pt(top.x + 34 * u, Y(0.62f))}, rgb(0x5C7A93));
            poly({pt(top.x - 10 * u, Y(0.432f)), pt(top.x - 3 * u, top.y), pt(top.x + 3 * u, top.y), pt(top.x + 10 * u, Y(0.432f)), pt(top.x + 6 * u, Y(0.422f)), pt(top.x + 3.5f * u, Y(0.45f)), pt(top.x, Y(0.42f)), pt(top.x - 4 * u, Y(0.455f)), pt(top.x - 6.5f * u, Y(0.42f))}, rgb(0xFBF6E6));
            const float r = 7.4f * u;  // the sea: rows of round scales, the nearest last
            for (int row = 0; row < 14; ++row) {
                const float y = Y(0.60f) + row * r * 0.5f;
                for (float x = R.left - (row % 2 ? r : 0); x < R.right + r; x += 2 * r) {
                    const unsigned deep = blend(0x3E7FA6, 0x123A66, row / 13.f);
                    oval(x, y, r, r, rgb(0xF5EFDC));
                    oval(x, y, r * 0.92f, r * 0.92f, rgb(deep));
                    oval(x, y, r * 0.68f, r * 0.68f, rgb(0xF5EFDC));
                    oval(x, y, r * 0.60f, r * 0.60f, rgb(deep));
                    oval(x, y, r * 0.36f, r * 0.36f, rgb(0xF5EFDC));
                    oval(x, y, r * 0.28f, r * 0.28f, rgb(deep));
                }
            }
            auto wave = [&](float x, float y, float s, float dir) {  // a breaker that curls over
                auto at = [&](float a, float b) { return pt(x + dir * a * s, y - b * s); };
                std::vector<P> body = {at(-2.6f, -1.2f)};
                auto outer = [&](float t) {  // its back, and round the curl
                    if (t < 0.6f) { const float k = t / 0.6f; return at(-2.6f + 2.5f * k, -0.7f + 2.0f * k * k * (1.6f - 0.6f * k)); }
                    const float a = (t - 0.6f) / 0.4f * 1.25f * kPi;
                    return at(-0.1f + 0.95f * std::sin(a), 0.35f + 0.95f * std::cos(a) * (1 - 0.1f * a));
                };
                for (int i = 0; i <= 50; ++i) body.push_back(outer(i / 50.f));
                for (int i = 0; i <= 24; ++i) { const float a = 1.25f * kPi - i / 24.f * 1.7f * kPi; body.push_back(at(0.02f + 0.55f * std::sin(a), 0.32f + 0.55f * std::cos(a))); }
                for (int i = 0; i <= 20; ++i) { const float k = i / 20.f; body.push_back(at(-0.52f + 0.35f * k + 1.9f * k * k, 0.45f - 1.2f * k - 0.45f * k * k)); }
                poly(body, rgb(0x16406E));
                for (int n = 1; n <= 5; ++n) {  // the pale stripes that follow it up
                    std::vector<P> p;
                    for (int i = 0; i <= 34; ++i) {
                        const float t = 0.12f + 0.62f * i / 34.f;
                        const P o = outer(t);
                        const float in = 0.115f * n * s * std::min(1.f, 1.25f - std::fabs(t - 0.4f));
                        p.push_back(pt(o.x + dir * in * 0.55f, o.y + in));
                    }
                    path(p, rgb(n % 2 ? 0x8FC0D4 : 0xF5EFDC, 0.95f), s * 0.045f);
                }
                for (int i = 0; i <= 46; ++i) {  // foam: fingers along the edge of the curl
                    const float t = 0.40f + 0.60f * i / 46.f;
                    const P o = outer(t);
                    const float f = s * (0.06f + 0.10f * std::max(0.f, t - 0.45f)) * d.in(0.7f, 1.3f);
                    oval(o.x + d.in(-0.03f, 0.05f) * s * dir, o.y + d.in(-0.04f, 0.05f) * s, f, f, rgb(0xFBF6E6));
                    if (t > 0.62f && i % 2 == 0) {
                        const float a = d.in(0.2f, 1.1f);
                        for (int k = 1; k <= 3; ++k) oval(o.x + dir * std::cos(a) * f * 1.1f * k, o.y + std::sin(a) * f * 1.1f * k, f * (0.62f - 0.13f * k), f * (0.62f - 0.13f * k), rgb(0xFBF6E6));
                    }
                }
                for (int i = 0; i < 40; ++i) { const float a = d.in(-0.6f, 2.2f), q = d.in(1.1f, 1.7f), z = d.in(0.012f, 0.03f) * s; const P o = at(-0.1f + q * std::sin(a), 0.35f + q * std::cos(a)); oval(o.x, o.y, z, z, rgb(0xFBF6E6)); }
            };
            wave(X(0.22f), Y(0.56f), 19 * u, 1);
            wave(X(0.90f), Y(0.64f), 10 * u, -1);
            for (int i = 0; i < 60; ++i) line(pt(R.left, Y(i / 60.f)), pt(R.right, Y(i / 60.f + 0.004f)), rgb(0x7A5F34, 0.05f), 0.5f * u);  // the grain of the block
            break;
        }
        case 8: {  // Volcano
            fillDown(R, {stop(0, 0x120812), stop(0.35f, 0x3A0F18), stop(0.62f, 0x8A2415), stop(1, 0x2A0A0A)});
            const float cx = X(0.62f), cy = Y(0.34f);
            for (int i = 0; i < 90; ++i) {  // the cloud over it, lit from below
                const float t = d(), x = cx + (d() - 0.5f + 0.5f * t) * 60 * u * (0.25f + t), y = cy - t * 38 * u, r = d.in(4, 12) * u * (0.6f + t);
                glow(x, y, r * 1.4f, r, rgb(blend(0xC2421C, 0x2A1420, std::min(1.f, t * 1.5f + d.in(-0.1f, 0.2f))), 0.38f));
            }
            glow(cx, cy, 46 * u, 34 * u, rgb(0xFF6A1E, 0.6f), 0.1f);
            auto slope = [&](float f) {  // two ridges and the cone
                const float q = std::fabs(f - 0.62f), cone = 0.35f + 1.35f * q - 0.75f * q * q;
                return std::min(q < 0.035f ? 0.365f : cone, 0.72f + 0.05f * hills(f * 4, 3)) + 0.006f * std::sin(f * 190);
            };
            land([](float f) { return 0.63f + 0.05f * hills(f * 4, 1.1f); }, rgb(0x4A1518));
            land(slope, rgb(0x1E0C10));
            std::function<void(float, float, float, float, int)> flow = [&](float x, float y, float w, float lean, int left) {  // lava running down
                std::vector<P> p = {pt(x, y)};
                const int n = int(d.in(9, 15));
                for (int i = 0; i < n; ++i) {
                    x += (lean + d.in(-0.9f, 0.9f)) * 1.7f * u;
                    y += d.in(1.6f, 3.4f) * u;
                    p.push_back(pt(x, y));
                    if (left && i > 2 && d() < 0.16f) flow(x, y, w * 0.6f, lean + (d() < 0.5f ? -0.8f : 0.8f), left - 1);
                }
                path(p, rgb(0xFF3A0A, 0.16f), w * 5);
                path(p, rgb(0xFF5A10, 0.45f), w * 2.2f);
                path(p, rgb(0xFF8A1E), w);
                path(p, rgb(0xFFE07A), w * 0.38f);
            };
            for (float k : {-1.0f, -0.35f, 0.15f, 0.6f, 1.15f}) flow(cx + k * 3.4f * u, cy + 1.2f * u, 1.15f * u, k * 0.75f, 2);
            for (int i = 0; i < 16; ++i) {  // the fountain
                const float a = d.in(-0.5f, 0.5f), len = d.in(6, 17) * u;
                std::vector<P> p;
                for (int k = 0; k <= 10; ++k) { const float t = k / 10.f; p.push_back(pt(cx + std::sin(a) * len * t * 1.5f, cy + 1.5f * u - len * (1.9f * t - 1.2f * t * t))); }
                path(p, rgb(0xFF7A1A, 0.5f), 0.9f * u);
                path(p, rgb(0xFFE58A, 0.9f), 0.32f * u);
            }
            land([](float f) { return 0.83f + 0.045f * hills(f * 5, 5.2f); }, rgb(0x0E0608));
            for (int i = 0; i < 26; ++i) {  // cracks in the cooled rock
                float x = X(d()), y = Y(d.in(0.88f, 0.99f));
                std::vector<P> p = {pt(x, y)};
                for (int k = 0; k < 6; ++k) p.push_back(pt(x += d.in(-1, 4) * u, y += d.in(-1.1f, 1.1f) * u));
                path(p, rgb(0xFF4A10, 0.25f), 1.4f * u);
                path(p, rgb(0xFFA040, 0.9f), 0.32f * u);
            }
            for (int i = 0; i < 240; ++i) {  // sparks
                const float s = d.in(0.10f, 0.34f) * u;
                oval(X(d()), Y(d.in(0.02f, 0.9f)), s, s, rgb(d() < 0.5f ? 0xFFB347 : 0xFF6A2A, d.in(0.35f, 1)));
            }
            break;
        }
        case 9: {  // Stained Glass: a rose window in each half
            const unsigned jewel[] = {0x1C3FAA, 0xB3182B, 0x0F7A4E, 0xE0A21A, 0x6A1F9A, 0x137C9E, 0xD8591C, 0x2A2E8E};
            const D2D1_COLOR_F lead = rgb(0x14120F);
            const float pane = 11 * u, wide = pane * 0.8f;
            for (int j = -1; j < 11; ++j)  // the panes around them
                for (int i = -1; i * wide < W + wide; ++i) {
                    const float x = R.left + i * wide + (j % 2 ? wide / 2 : 0), y = R.top + j * pane / 2 + pane / 2;
                    const std::vector<P> p = {pt(x, y - pane / 2), pt(x + wide / 2, y), pt(x, y + pane / 2), pt(x - wide / 2, y)};
                    const unsigned c = blend(d() < 0.5f ? 0x24559E : 0x1E7A86, 0x9CC6D8, d() * 0.55f);
                    poly(p, rgb(c));
                    glow(x, y, wide * 0.42f, pane * 0.4f, rgb(0xFFFFFF, 0.20f));
                    poly(p, lead, 0.55f * u);
                }
            for (float cx : {X(0.2325f), X(0.7675f)}) {
                const float cy = Y(0.5f), rr[] = {0, 6.5f * u, 15 * u, 25 * u, 35 * u, 45 * u};
                const int parts[] = {1, 8, 16, 16, 32};
                oval(cx, cy, rr[5] + 1.6f * u, rr[5] + 1.6f * u, lead);
                for (int k = 4; k >= 0; --k)
                    for (int i = 0; i < parts[k]; ++i) {
                        const float a1 = 2 * kPi * i / parts[k], a2 = 2 * kPi * (i + 1) / parts[k], am = (a1 + a2) / 2;
                        const unsigned c = k == 0 ? 0xF4C63A : jewel[(i % 2 ? k * 3 + 1 : k * 2) % 8];
                        std::vector<P> p;
                        for (int q = 0; q <= 8; ++q) { const float a = a1 + (a2 - a1) * q / 8; p.push_back(pt(cx + rr[k + 1] * std::cos(a), cy + rr[k + 1] * std::sin(a))); }
                        for (int q = 8; q >= 0; --q) { const float a = a1 + (a2 - a1) * q / 8; p.push_back(pt(cx + rr[k] * std::cos(a), cy + rr[k] * std::sin(a))); }
                        poly(p, rgb(shade(c, d.in(-0.12f, 0.16f))));
                        const float mid = (rr[k] + rr[k + 1]) / 2;
                        glow(cx + mid * std::cos(am), cy + mid * std::sin(am), 4.5f * u, 4.5f * u, rgb(shade(c, 0.6f), 0.55f));
                        poly(p, lead, 0.6f * u);
                        if (k == 2 || k == 4) {  // a small round pane in each
                            const float x = cx + mid * std::cos(am), y = cy + mid * std::sin(am), r = k == 2 ? 2.2f * u : 1.7f * u;
                            oval(x, y, r, r, rgb(k == 2 ? 0xF2B83A : 0x5FB8E0));
                            glow(x - r * 0.2f, y - r * 0.2f, r, r, rgb(0xFFFFFF, 0.35f));
                            ring(x, y, r, lead, 0.5f * u);
                        }
                    }
                for (int i = 0; i < 8; ++i) oval(cx + 3.6f * u * std::cos(i * kPi / 4), cy + 3.6f * u * std::sin(i * kPi / 4), 1.5f * u, 1.5f * u, rgb(0xC43A1E));
            }
            glow(X(0.35f), Y(0.05f), 90 * u, 70 * u, rgb(0xFFF6D8, 0.22f));
            break;
        }
        case 10: {  // Persian Carpet
            fillRect(R, rgb(0x7E1620));
            auto flower = [&](float x, float y, float s, unsigned petal, unsigned heart) {
                for (int i = 0; i < 8; ++i) oval(x + s * 0.62f * std::cos(i * kPi / 4), y + s * 0.62f * std::sin(i * kPi / 4), s * 0.36f, s * 0.36f, rgb(petal));
                oval(x, y, s * 0.48f, s * 0.48f, rgb(shade(petal, -0.35f)));
                oval(x, y, s * 0.30f, s * 0.30f, rgb(heart));
            };
            const unsigned petals[] = {0xE8C98A, 0xD9774F, 0x7FA6B8, 0xF1E3C0};
            for (int j = 0; j < 11; ++j)  // the field: vines and flowers, mirrored left and right
                for (int i = 0; i < 9; ++i) {
                    const float fx = (i + 0.5f + (j % 2 ? 0.25f : -0.25f)) / 18, fy = (j + 0.5f) / 11, s = 1.5f * u;
                    const unsigned c = petals[(i * 3 + j * 5) % 4];
                    for (int side : {0, 1}) {
                        const float x = X(side ? 1 - fx : fx), y = Y(fy), dir = side ? -1.f : 1.f;
                        std::vector<P> vine;
                        for (int k = 0; k <= 16; ++k) { const float a = k / 16.f * 4.4f; vine.push_back(pt(x + dir * (1.2f + a * 1.05f) * u * std::cos(a), y + (1.2f + a * 1.05f) * u * std::sin(a))); }
                        path(vine, rgb(0x3E6B4A), 0.42f * u);
                        for (int k : {5, 9, 13}) oval(vine[k].x, vine[k].y, 0.85f * u, 0.5f * u, rgb(0x5E8F5C));
                        flower(x, y, s, c, 0x2B2A55);
                    }
                }
            auto lobes = [](int n, float r, float deep) { return [=](float a) { return r * (1 - deep + deep * std::fabs(std::cos(a * n / 2.f))); }; };
            for (float f : {0.2325f, 0.7675f}) {  // a medallion in each half
                const float x = X(f), y = Y(0.5f);
                struct Layer { float r, deep; int n; unsigned c; };
                for (const Layer& l : {Layer{25, 0.20f, 16, 0xE8C98A}, {24, 0.20f, 16, 0x1C2A57}, {19.5f, 0.16f, 16, 0xD9B36A}, {18.7f, 0.16f, 16, 0x9E2A2A}, {13.5f, 0.22f, 8, 0xF1E3C0}, {12.7f, 0.22f, 8, 0x2F6470}, {7.6f, 0.25f, 8, 0xE8C98A}, {6.8f, 0.25f, 8, 0x7E1620}})
                    poly(round(x, y, 240, lobes(l.n, l.r * u, l.deep)), rgb(l.c));
                for (int i = 0; i < 16; ++i) { const float a = i * kPi / 8; flower(x + 21.2f * u * std::cos(a), y + 21.2f * u * std::sin(a), 1.15f * u, petals[i % 2 ? 0 : 1], 0xF1E3C0); }
                for (int i = 0; i < 16; ++i) { const float a = (i + 0.5f) * kPi / 8; oval(x + 15.4f * u * std::cos(a), y + 15.4f * u * std::sin(a), 0.75f * u, 0.75f * u, rgb(0xF1E3C0)); }
                for (int i = 0; i < 8; ++i) { const float a = i * kPi / 4; flower(x + 9.4f * u * std::cos(a), y + 9.4f * u * std::sin(a), 1.35f * u, 0xD9774F, 0xF1E3C0); }
                flower(x, y, 3.4f * u, 0xE8C98A, 0x1C2A57);
            }
            auto frame = [&](float in, float w, unsigned c) {
                brush_->SetColor(rgb(c));
                const float m = (in + w / 2) * u;
                rt_->DrawRectangle(D2D1::RectF(R.left + m, R.top + m, R.right - m, R.bottom - m), brush_.Get(), w * u);
            };
            frame(0, 1.2f, 0xE8C98A);  // the borders
            frame(1.2f, 5.2f, 0x1C2A57);
            frame(6.4f, 0.7f, 0xE8C98A);
            frame(7.1f, 1.5f, 0x9E3A2A);
            frame(8.6f, 0.4f, 0xE8C98A);
            auto border = [&](P a, P b) {
                const float len = std::hypot(b.x - a.x, b.y - a.y);
                const int n = std::max(2, int(len / (5.2f * u)));
                for (int i = 0; i <= n; ++i) {
                    const float t = float(i) / n, x = a.x + (b.x - a.x) * t, y = a.y + (b.y - a.y) * t;
                    if (i % 2) poly({pt(x - 1.5f * u, y), pt(x, y - 1.5f * u), pt(x + 1.5f * u, y), pt(x, y + 1.5f * u)}, rgb(0xC8583A));
                    else flower(x, y, 1.6f * u, 0xE8C98A, 0x9E2A2A);
                }
            };
            const float m = 3.8f * u;
            border(pt(R.left + m, R.top + m), pt(R.right - m, R.top + m));
            border(pt(R.left + m, R.bottom - m), pt(R.right - m, R.bottom - m));
            border(pt(R.left + m, R.top + m), pt(R.left + m, R.bottom - m));
            border(pt(R.right - m, R.top + m), pt(R.right - m, R.bottom - m));
            for (float y = R.top; y < R.bottom; y += 0.8f * u) line(pt(R.left, y), pt(R.right, y), rgb(0x000000, 0.10f), 0.25f * u);  // the weave
            for (float x = R.left; x < R.right; x += 0.8f * u) line(pt(x, R.top), pt(x, R.bottom), rgb(0xFFF0D0, 0.05f), 0.25f * u);
            break;
        }
        case 11: {  // On the Nile: painted on papyrus
            fillDown(R, {stop(0, 0xE6C98E), stop(0.5f, 0xF0DCA8), stop(1, 0xDDBB7C)});
            for (int i = 0; i < 260; ++i) {  // its fibres, both ways
                const bool up = i % 2 == 0;
                const float a = d(), b = d(), len = d.in(0.1f, 0.5f);
                line(pt(X(up ? a : b), Y(up ? b : a)), pt(X(up ? a + 0.002f : b + len), Y(up ? b + len : a + 0.002f)), rgb(d() < 0.5f ? 0xB98F4E : 0xFFF2CC, 0.22f), 0.3f * u);
            }
            const float sx = X(0.27f), sy = Y(0.36f);
            for (int i = 0; i < 24; ++i) { const float a = i * kPi / 12; poly({pt(sx + 11 * u * std::cos(a - 0.05f), sy + 11 * u * std::sin(a - 0.05f)), pt(sx + (i % 2 ? 15 : 19) * u * std::cos(a), sy + (i % 2 ? 15 : 19) * u * std::sin(a)), pt(sx + 11 * u * std::cos(a + 0.05f), sy + 11 * u * std::sin(a + 0.05f))}, rgb(0xD98A2B, 0.8f)); }
            oval(sx, sy, 9.6f * u, 9.6f * u, rgb(0xC8502A));
            ring(sx, sy, 9.6f * u, rgb(0xE9B23F), 1.1f * u);
            for (auto [f, h] : {std::pair{0.88f, 25.f}, {0.58f, 22.f}, {0.735f, 34.f}}) {  // pyramids
                const float x = X(f), foot = Y(0.60f), hh = h * u, half = hh * 0.92f;
                poly({pt(x, foot - hh), pt(x + half, foot), pt(x - half, foot)}, rgb(0xD9A24A));
                poly({pt(x, foot - hh), pt(x + half, foot), pt(x + half * 0.25f, foot)}, rgb(0x9C5F2C));
                for (int k = 1; k < 12; ++k) { const float t = k / 12.f; line(pt(x - half * t, foot - hh * (1 - t)), pt(x + half * 0.25f * t, foot - hh * (1 - t)), rgb(0x9C5F2C, 0.45f), 0.25f * u); }
                poly({pt(x, foot - hh), pt(x + half * 0.13f, foot - hh * 0.87f), pt(x - half * 0.13f, foot - hh * 0.87f)}, rgb(0xF6E2A6));
            }
            fillRect(D2D1::RectF(R.left, Y(0.595f), R.right, Y(0.64f)), rgb(0x6E8B3D));
            fillRect(D2D1::RectF(R.left, Y(0.64f), R.right, R.bottom), rgb(0x2E8C93));
            for (int j = 0; j < 14; ++j) {  // painted water: zigzags
                std::vector<P> p;
                const float y = Y(0.662f + 0.026f * j);
                for (int i = 0; i <= 90; ++i) p.push_back(pt(X(i / 90.f), y + (i % 2 ? 0.75f : -0.75f) * u));
                path(p, rgb(j % 2 ? 0x1B6670 : 0x8CCBC4, 0.75f), 0.4f * u);
            }
            auto palm = [&](float x, float foot, float h, float lean) {
                D2D1_POINT_2F last = pt(x, foot);
                for (int k = 1; k <= 12; ++k) { const float t = k / 12.f; const P q = pt(x + lean * h * t * t, foot - h * t); line(last, q, rgb(k % 2 ? 0x7A4A26 : 0x8F5B30), h * 0.055f * (1.25f - 0.5f * t)); last = q; }
                for (int i = 0; i < 9; ++i) {
                    const float a = kPi * (1.08f + 0.105f * i * 1.0f), len = h * 0.44f;
                    std::vector<P> f = {last};
                    for (int k = 1; k <= 8; ++k) { const float t = k / 8.f; f.push_back(pt(last.x + len * t * std::cos(a), last.y + len * (t * std::sin(a) + 0.75f * t * t))); }
                    path(f, rgb(0x3F6B2E), h * 0.022f);
                    for (int k = 2; k <= 8; ++k) line(f[k], pt(f[k].x + (f[k].x > last.x ? -0.02f : 0.02f) * h, f[k].y + h * 0.085f), rgb(0x56863A), h * 0.018f);
                }
                for (int i = 0; i < 4; ++i) oval(last.x + (i - 1.5f) * h * 0.028f, last.y + h * 0.045f, h * 0.022f, h * 0.022f, rgb(0xB4552A));
            };
            palm(X(0.06f), Y(0.63f), 27 * u, 0.10f);
            palm(X(0.115f), Y(0.625f), 20 * u, 0.16f);
            palm(X(0.955f), Y(0.63f), 24 * u, -0.12f);
            {   // a boat under sail
                const float x = X(0.36f), y = Y(0.665f);
                std::vector<P> hull;
                for (int i = 0; i <= 20; ++i) { const float t = i / 10.f - 1; hull.push_back(pt(x + 17 * u * t, y - 5.5f * u * t * t * t * t)); }
                for (int i = 20; i >= 0; --i) { const float t = i / 10.f - 1; hull.push_back(pt(x + 16 * u * t, y + 3.6f * u * (1 - t * t) - 5 * u * t * t * t * t)); }
                poly(hull, rgb(0x8A4B22));
                poly(hull, rgb(0x4A2412), 0.4f * u);
                line(pt(x - 2 * u, y + 1 * u), pt(x - 2 * u, y - 24 * u), rgb(0x4A2412), 0.7f * u);
                poly({pt(x - 11 * u, y - 5 * u), pt(x + 1 * u, y - 27 * u), pt(x + 11 * u, y - 3.5f * u)}, rgb(0xFAF1D8));
                for (int k = 1; k < 4; ++k) line(pt(x + (1 - 3 * k) * u, y - (27 - 5.5f * k) * u), pt(x + (1 + 2.5f * k) * u, y - (27 - 5.9f * k) * u), rgb(0xC8502A), 0.7f * u);
            }
            for (int i = 0; i < 46; ++i) {  // papyrus reeds in front
                const float x = X(d()), h = d.in(8, 17) * u, foot = Y(1.0f), lean = d.in(-2, 2) * u;
                if (x > X(0.2f) && x < X(0.62f)) continue;
                line(pt(x, foot), pt(x + lean, foot - h), rgb(0x3F6B2E), 0.5f * u);
                for (int k = -4; k <= 4; ++k) line(pt(x + lean, foot - h), pt(x + lean + k * 0.75f * u, foot - h - (3.4f - 0.09f * k * k) * u), rgb(0x6E9A45), 0.35f * u);
            }
            for (bool low : {false, true}) {  // a frieze above and below
                const float y1 = low ? R.bottom - 5 * u : R.top, y2 = y1 + 5 * u;
                fillRect(D2D1::RectF(R.left, y1, R.right, y2), rgb(0x1F3F66));
                for (float x = R.left + 2.5f * u; x < R.right; x += 5 * u) {
                    for (int k = -2; k <= 2; ++k) poly({pt(x, y2 - 0.7f * u), pt(x + (k * 0.85f - 0.45f) * u, y1 + (1.1f + 0.3f * std::abs(k)) * u), pt(x + (k * 0.85f + 0.45f) * u, y1 + (1.1f + 0.3f * std::abs(k)) * u)}, rgb(k % 2 ? 0x2E8C93 : 0xE9B23F));
                    oval(x + 2.5f * u, (y1 + y2) / 2, 0.8f * u, 0.8f * u, rgb(0xC8502A));
                }
                line(pt(R.left, low ? y1 : y2), pt(R.right, low ? y1 : y2), rgb(0xE9B23F), 0.7f * u);
            }
            break;
        }
        case 12: {  // Koi Pond, seen from above
            fillDown(R, {stop(0, 0x0F5A5E), stop(0.5f, 0x0B4A54), stop(1, 0x083A48)});
            for (int i = 0; i < 70; ++i) { const float s = d.in(1.5f, 5) * u; oval(X(d()), Y(d()), s * 1.3f, s, rgb(blend(0x1C5A56, 0x0A2F38, d()), 0.35f)); }  // stones on the bottom
            for (int i = 0; i < 26; ++i) glow(X(d()), Y(d()), d.in(8, 26) * u, d.in(3, 9) * u, rgb(0x4FC0B4, 0.10f));
            for (int i = 0; i < 130; ++i) {  // light playing on the water
                const float x = X(d()), y = Y(d()), w = d.in(1.5f, 6) * u;
                std::vector<P> p;
                for (int k = 0; k <= 8; ++k) p.push_back(pt(x + w * k / 8, y + 0.7f * u * std::sin(k * 0.8f + i)));
                path(p, rgb(0xB8F0E4, 0.12f), 0.3f * u);
            }
            auto koi = [&](float x, float y, float s, float heading, float bend, unsigned base, unsigned spot) {
                std::vector<P> spine;
                std::vector<float> way;
                float a = heading;
                for (int i = 0; i <= 30; ++i) {
                    spine.push_back(pt(x, y));
                    way.push_back(a);
                    a += bend * (0.03f + 0.10f * i / 30.f);
                    x -= std::cos(a) * s * 0.115f;
                    y -= std::sin(a) * s * 0.115f;
                }
                auto width = [&](float t) { return s * 0.40f * std::pow(std::sin(kPi * std::min(1.f, 0.16f + 0.80f * t)), 0.8f) * (1.15f - 0.55f * t); };
                auto side = [&](int i, float out, float back) { return pt(spine[i].x - std::sin(way[i]) * out - std::cos(way[i]) * back, spine[i].y + std::cos(way[i]) * out - std::sin(way[i]) * back); };
                for (int i = 0; i <= 30; ++i) oval(spine[i].x + 1.4f * u, spine[i].y + 2.2f * u, width(i / 30.f) * 1.05f, width(i / 30.f) * 1.05f, rgb(0x031C24, 0.10f));
                const D2D1_COLOR_F fin = rgb(blend(base, 0xFFFFFF, 0.3f), 0.55f);
                for (float q : {-1.f, 1.f}) {
                    for (auto [at, size] : {std::pair{8, 0.62f}, {19, 0.36f}}) {  // rounded, swept back
                        std::vector<P> f = {side(at, 0, 0)};
                        for (int k = 0; k <= 12; ++k) { const float b = 0.10f + 1.15f * k / 12, r = s * size * 1.65f * (0.72f + 0.28f * std::sin(kPi * k / 12)); f.push_back(side(at, q * r * std::cos(b), r * std::sin(b))); }
                        poly(f, fin);
                    }
                    poly({side(29, 0, 0), side(30, q * s * 0.30f, s * 0.55f), side(30, q * s * 0.42f, s * 1.0f), side(30, q * s * 0.05f, s * 0.45f)}, fin);
                }
                for (int i = 30; i >= 0; --i) oval(spine[i].x, spine[i].y, width(i / 30.f), width(i / 30.f), rgb(shade(base, -0.10f)));
                for (int i = 30; i >= 0; --i) oval(spine[i].x, spine[i].y, width(i / 30.f) * 0.86f, width(i / 30.f) * 0.86f, rgb(base));
                for (int k = 0; k < 7; ++k) {  // its patches
                    const int i = int(2 + k * 3.7f);
                    const float w = width(i / 30.f), o = d.in(-0.3f, 0.3f) * w;
                    const P q = side(i, o, 0);
                    if (k != 2 && k != 5) oval(q.x, q.y, w * d.in(0.5f, 0.68f), w * d.in(0.5f, 0.68f), rgb(spot, 0.95f));
                }
                std::vector<P> back(spine.begin() + 7, spine.begin() + 24);
                path(back, rgb(0xFFFFFF, 0.30f), s * 0.07f);
                for (float q : {-1.f, 1.f}) { const P e = side(2, q * s * 0.20f, 0); oval(e.x, e.y, s * 0.045f, s * 0.045f, rgb(0x12100E)); }
            };
            koi(X(0.31f), Y(0.455f), 7.6f * u, -0.25f, 1.0f, 0xFFF6EA, 0xE8501E);
            koi(X(0.10f), Y(0.60f), 6.2f * u, 2.7f, -0.8f, 0xF28A1E, 0xFFD27A);
            koi(X(0.66f), Y(0.56f), 7.8f * u, 0.35f, -1.1f, 0xFFF3E2, 0xD8361E);
            koi(X(0.93f), Y(0.44f), 6.4f * u, -0.9f, 0.9f, 0xF7F0E6, 0x22262C);
            koi(X(0.62f), Y(0.30f), 5.4f * u, 3.4f, 1.0f, 0xF6C53A, 0xFFE9A0);
            koi(X(0.40f), Y(0.80f), 6.0f * u, 0.2f, 0.9f, 0xE8501E, 0xFFF1DC);
            koi(X(0.17f), Y(0.20f), 6.0f * u, 0.6f, -1.0f, 0xFFF6EA, 0xE8501E);
            koi(X(0.88f), Y(0.80f), 5.8f * u, 3.9f, 0.7f, 0xF28A1E, 0xFFF1DC);
            auto pad = [&](float x, float y, float r, float turn, unsigned c) {
                auto leaf = [&](float k, float dx, float dy) {
                    std::vector<P> p = {pt(x + dx, y + dy)};
                    for (int i = 0; i <= 40; ++i) { const float a = turn + 0.22f + (2 * kPi - 0.44f) * i / 40; p.push_back(pt(x + dx + r * k * std::cos(a), y + dy + r * k * std::sin(a))); }
                    return p;
                };
                poly(leaf(1, 0.9f * u, 1.5f * u), rgb(0x03202A, 0.45f));
                poly(leaf(1, 0, 0), rgb(shade(c, -0.25f)));
                poly(leaf(0.94f, 0, 0), rgb(c));
                for (int i = 0; i < 11; ++i) { const float a = turn + 0.4f + (2 * kPi - 0.8f) * i / 10; line(pt(x, y), pt(x + r * 0.86f * std::cos(a), y + r * 0.86f * std::sin(a)), rgb(shade(c, 0.35f), 0.55f), 0.25f * u); }
            };
            const float pads[][4] = {{0.03f, 0.42f, 6, 1}, {0.44f, 0.58f, 5.5f, 4}, {0.40f, 0.68f, 4, 2.2f}, {0.80f, 0.36f, 6.4f, 0.4f}, {0.735f, 0.41f, 4.2f, 3}, {0.97f, 0.63f, 6.5f, 2.6f}, {0.23f, 0.93f, 7.5f, 5}, {0.30f, 0.05f, 7, 0.8f}, {0.60f, 0.94f, 6.5f, 1.8f}, {0.70f, 0.08f, 6, 5.2f}, {0.02f, 0.08f, 7, 0.6f}};
            for (const auto& q : pads) pad(X(q[0]), Y(q[1]), q[2] * u, q[3], blend(0x3E8F46, 0x6FB04E, d()));
            auto lotus = [&](float x, float y, float s, unsigned c) {
                for (int layer = 0; layer < 3; ++layer)
                    for (int i = 0; i < 8; ++i) {
                        const float a = (i + layer * 0.5f) * kPi / 4, r = s * (1 - 0.27f * layer), w = 0.30f;
                        poly({pt(x, y), pt(x + r * 0.62f * std::cos(a - w), y + r * 0.62f * std::sin(a - w)), pt(x + r * std::cos(a), y + r * std::sin(a)), pt(x + r * 0.62f * std::cos(a + w), y + r * 0.62f * std::sin(a + w))}, rgb(blend(c, 0xFFFFFF, 0.28f * layer)));
                    }
                oval(x, y, s * 0.2f, s * 0.2f, rgb(0xF4C63A));
            };
            lotus(X(0.81f), Y(0.365f), 4.2f * u, 0xF08AB4);
            lotus(X(0.035f), Y(0.43f), 3.8f * u, 0xF6B7CE);
            lotus(X(0.445f), Y(0.585f), 3.4f * u, 0xF08AB4);
            lotus(X(0.60f), Y(0.93f), 4 * u, 0xF6B7CE);
            for (auto [f, g] : {std::pair{0.54f, 0.45f}, {0.24f, 0.62f}, {0.90f, 0.57f}})
                for (int k = 1; k < 5; ++k) ring(X(f), Y(g), k * 2.1f * u, rgb(0xD6FFF6, 0.34f - 0.07f * k), 0.35f * u);
            break;
        }
        case 13: {  // Crystal Cave
            fillDown(R, {stop(0, 0x0C0620), stop(0.5f, 0x24104A), stop(1, 0x0A0A2A)});
            for (int i = 0; i < 60; ++i) glow(X(d()), Y(d.in(0.2f, 0.8f)), d.in(10, 28) * u, d.in(8, 20) * u, rgb(d() < 0.5f ? 0x6A3AD0 : 0x1E8FC0, 0.10f));
            auto crystal = [&](float x, float y, float len, float wide, float a, unsigned c) {  // it grows from (x, y) at the angle a
                const float ca = std::cos(a), sa = std::sin(a);
                auto at = [&](float along, float across) { return pt(x + len * along * ca - wide * across * sa, y + len * along * sa + wide * across * ca); };
                poly({at(0, -1), at(0.78f, -1), at(1, -0.15f), at(0.78f, 0.05f), at(0, -0.1f)}, rgb(shade(c, 0.30f)));
                poly({at(0, -0.12f), at(0.78f, 0.03f), at(0.84f, 0.62f), at(0, 0.55f)}, rgb(c));
                poly({at(0, 0.53f), at(0.84f, 0.60f), at(0.76f, 1), at(0, 1)}, rgb(shade(c, -0.42f)));
                poly({at(0.78f, 0.05f), at(1, -0.15f), at(0.84f, 0.62f)}, rgb(shade(c, 0.12f)));
                poly({at(1, -0.15f), at(0.76f, 1), at(0.84f, 0.60f)}, rgb(shade(c, -0.25f)));
                line(at(0.05f, -0.1f), at(0.78f, 0.04f), rgb(0xFFFFFF, 0.55f), 0.22f * u);
                line(at(0.78f, 0.04f), at(1, -0.15f), rgb(0xFFFFFF, 0.8f), 0.25f * u);
                line(at(0.1f, -0.7f), at(0.6f, -0.7f), rgb(0xFFFFFF, 0.35f), wide * 0.14f);
            };
            const unsigned gem[] = {0x8A4AE0, 0xB06AF0, 0x5A3AC8, 0x2FA0D8, 0x48D0D8, 0xD060C8};
            auto cluster = [&](float x, float y, float s, float up, unsigned tint) {
                glow(x, y + std::sin(up) * s * 0.4f, s * 1.5f, s * 1.3f, rgb(tint, 0.55f), 0.05f);
                for (int i = 0; i < 9; ++i) {
                    const float off = (i % 2 ? 1 : -1) * (0.95f - i * 0.11f) + d.in(-0.08f, 0.08f);
                    crystal(x + off * s * 0.42f * std::fabs(std::sin(up)), y + off * s * 0.42f * std::fabs(std::cos(up)), s * (0.42f + 0.075f * i) * d.in(0.85f, 1.15f), s * (0.065f + 0.007f * i), up + off * 0.75f * (std::sin(up) < 0 ? 1 : -1), gem[(int(tint) + i * 5) % 6]);
                }
            };
            land([](float f) { return 0.80f + 0.05f * hills(f * 4, 2.2f); }, rgb(0x140A30));
            for (int i = 0; i < 6; ++i) cluster(X(0.09f + 0.165f * i + d.in(-0.02f, 0.02f)), Y(0.0f), d.in(26, 36) * u, kPi / 2, gem[i]);
            cluster(X(0.17f), Y(0.80f), 38 * u, -kPi / 2, 0xB06AF0);
            cluster(X(0.80f), Y(0.82f), 40 * u, -kPi / 2, 0x48D0D8);
            cluster(X(0.35f), Y(0.86f), 27 * u, -kPi / 2, 0x2FA0D8);
            cluster(X(0.64f), Y(0.88f), 27 * u, -kPi / 2, 0xD060C8);
            cluster(X(0.97f), Y(0.90f), 28 * u, -kPi / 2, 0x8A4AE0);
            cluster(X(0.02f), Y(0.92f), 28 * u, -kPi / 2, 0x48D0D8);
            land([](float f) { return 0.91f + 0.035f * hills(f * 6, 4.4f); }, rgb(0x0B0620));
            for (int i = 0; i < 80; ++i) {  // sparkle
                const float x = X(d()), y = Y(d()), s = d.in(0.4f, 1.6f) * u;
                poly({pt(x - s, y), pt(x, y - s * 0.12f), pt(x + s, y), pt(x, y + s * 0.12f)}, rgb(0xFFFFFF, 0.7f));
                poly({pt(x, y - s), pt(x + s * 0.12f, y), pt(x, y + s), pt(x - s * 0.12f, y)}, rgb(0xFFFFFF, 0.7f));
            }
            break;
        }
        case 14: {  // Glowing Forest
            fillDown(R, {stop(0, 0x04121E), stop(0.45f, 0x0C3A44), stop(0.7f, 0x0E4A4A), stop(1, 0x041618)});
            glow(X(0.55f), Y(0.42f), 90 * u, 40 * u, rgb(0x5FE0C0, 0.30f));
            for (int row = 0; row < 4; ++row)  // trunks, the nearest last, with mist between them
                for (int i = 0; i < 13 - row * 2; ++i) {
                    const float x = X((i + d()) / (13 - row * 2)), w = (1.4f + 1.5f * row) * d.in(0.8f, 1.3f) * u, foot = Y(0.70f + 0.07f * row);
                    const unsigned c = blend(0x1C5A5C, 0x03100F, row / 3.f);
                    if (row == 3 && x > X(0.12f) && x < X(0.88f)) continue;
                    poly({pt(x - w * 0.6f, R.top), pt(x + w * 0.6f, R.top), pt(x + w * 0.75f, foot - 9 * u), pt(x + w * 1.9f, foot + 1 * u), pt(x - w * 1.9f, foot + 1 * u), pt(x - w * 0.75f, foot - 9 * u)}, rgb(c));
                    for (int k = 0; k < 3; ++k) { const float y = Y(d.in(0.05f, 0.42f)), dir = d() < 0.5f ? -1.f : 1.f; path({pt(x, y + 5 * u), pt(x + dir * 5 * u, y), pt(x + dir * 13 * u, y - 5 * u)}, rgb(c), w * 0.35f); }
                    if (i % 3 == 0) glow(X(d()), foot, 40 * u, 6 * u, rgb(0x6FE8D0, 0.10f));
                }
            for (int i = 0; i < 6; ++i) poly({pt(X(0.30f + 0.06f * i), R.top), pt(X(0.33f + 0.06f * i), R.top), pt(X(0.28f + 0.10f * i), Y(0.78f)), pt(X(0.20f + 0.10f * i), Y(0.78f))}, rgb(0xC8FFF0, 0.05f));
            land([](float f) { return 0.70f + 0.03f * hills(f * 5, 1.4f); }, rgb(0x0A3230));
            land([](float f) { return 0.79f + 0.03f * hills(f * 5, 3.7f); }, rgb(0x072420));
            auto mushroom = [&](float x, float foot, float h, unsigned c) {
                const float w = h * d.in(0.42f, 0.56f), top = foot - h;
                glow(x, top, w * 3.2f, w * 2.8f, rgb(c, 0.42f), 0.05f);
                poly({pt(x - w * 0.13f, top), pt(x + w * 0.13f, top), pt(x + w * 0.20f, foot), pt(x - w * 0.20f, foot)}, rgb(blend(c, 0xF4FFFA, 0.72f)));
                std::vector<P> cap;
                for (int i = 0; i <= 24; ++i) { const float a = kPi + kPi * i / 24; cap.push_back(pt(x + w * std::cos(a), top + w * 0.15f + w * 0.92f * std::sin(a))); }
                for (int i = 24; i >= 0; --i) { const float t = i / 12.f - 1; cap.push_back(pt(x + w * t, top + w * 0.15f + w * 0.16f * (1 - t * t))); }
                poly(cap, rgb(c));
                for (int i = -4; i <= 4; ++i) line(pt(x + w * 0.21f * i, top + w * (0.24f - 0.008f * i * i)), pt(x + w * 0.03f * i, top + w * 0.05f), rgb(0xFFFFFF, 0.25f), 0.2f * u);
                glow(x - w * 0.28f, top - w * 0.42f, w * 0.5f, w * 0.3f, rgb(0xFFFFFF, 0.6f));
                for (int i = 0; i < 6; ++i) { const float a = kPi * d.in(1.12f, 1.88f), q = d.in(0.35f, 0.82f), s = w * d.in(0.05f, 0.11f); oval(x + w * q * std::cos(a), top + w * 0.1f + w * 0.85f * q * std::sin(a), s, s * 0.8f, rgb(0xF4FFFA, 0.9f)); }
            };
            const unsigned glowing[] = {0x2FE0C8, 0x7A6CFF, 0xFF6FB0, 0x4FC8FF, 0xB8F05A};
            for (int i = 0; i < 12; ++i) mushroom(X((i + d.in(0.2f, 0.8f)) / 12), Y(0.77f), d.in(4, 8) * u, glowing[int(d() * 4.99f)]);
            mushroom(X(0.12f), Y(0.88f), 31 * u, 0x2FE0C8);
            mushroom(X(0.215f), Y(0.90f), 19 * u, 0x7A6CFF);
            mushroom(X(0.36f), Y(0.89f), 25 * u, 0xFF6FB0);
            mushroom(X(0.63f), Y(0.88f), 24 * u, 0x4FC8FF);
            mushroom(X(0.79f), Y(0.90f), 33 * u, 0xB48CFF);
            mushroom(X(0.90f), Y(0.91f), 20 * u, 0x2FE0C8);
            land([](float f) { return 0.90f + 0.02f * hills(f * 6, 0.4f); }, rgb(0x03120F));
            for (int i = 0; i < 90; ++i) {  // ferns and grass
                const float x = X(d()), h = d.in(3, 9) * u, lean = d.in(-3, 3) * u;
                path({pt(x, R.bottom), pt(x + lean * 0.3f, R.bottom - h * 0.6f - 4 * u), pt(x + lean, R.bottom - h - 4 * u)}, rgb(i % 3 ? 0x0A3A30 : 0x1C6A54), 0.45f * u);
            }
            for (int i = 0; i < 90; ++i) {  // fireflies
                const float x = X(d()), y = Y(d.in(0.05f, 0.92f)), s = d.in(0.18f, 0.42f) * u;
                glow(x, y, s * 6, s * 6, rgb(0xE8FF9A, 0.35f));
                oval(x, y, s, s, rgb(0xFBFFD8));
            }
            break;
        }
        case 15: {  // Lantern Night
            const float shore = 0.66f;
            fillDown(R, {stop(0, 0x0A0F2E), stop(0.4f, 0x1E2458), stop(0.66f, 0x5A3468), stop(0.67f, 0x2A2450), stop(1, 0x0A0C28)});
            for (int i = 0; i < 260; ++i) { const float s = d.in(0.08f, 0.24f) * u; oval(X(d()), Y(d() * 0.5f), s, s, rgb(0xFFFFFF, d.in(0.3f, 0.9f))); }
            land([](float f) { return 0.56f + 0.05f * hills(f * 4, 2.6f); }, rgb(0x2A2050));
            land([](float f) { return 0.61f + 0.03f * hills(f * 5, 0.7f); }, rgb(0x1C1640));
            fillDown(D2D1::RectF(R.left, Y(shore), R.right, R.bottom), {stop(0, 0x4A3468), stop(0.4f, 0x232050), stop(1, 0x0A0C28)});
            auto pagoda = [&](float x, float s, int floors) {
                const unsigned c = 0x120C28;
                float y = Y(shore) + 0.5f * u, w = 8 * s;
                for (int k = 0; k < floors; ++k) {
                    const float h = 5.4f * s;
                    fillRect(D2D1::RectF(x - w * 0.62f, y - h, x + w * 0.62f, y), rgb(c));
                    for (int i = -2; i <= 2; ++i) fillRect(D2D1::RectF(x + i * w * 0.23f - w * 0.07f, y - h * 0.72f, x + i * w * 0.23f + w * 0.07f, y - h * 0.18f), rgb(i % 2 ? 0xFFB347 : 0xFFD98A, 0.9f));
                    y -= h;
                    poly({pt(x - w * 1.22f, y - 1.5f * s), pt(x - w * 0.95f, y + 0.3f * s), pt(x + w * 0.95f, y + 0.3f * s), pt(x + w * 1.22f, y - 1.5f * s), pt(x + w * 0.60f, y - 2.4f * s), pt(x - w * 0.60f, y - 2.4f * s)}, rgb(0x3A1432));
                    y -= 2.2f * s;
                    w *= 0.80f;
                }
                line(pt(x, y), pt(x, y - 6 * s), rgb(c), 0.5f * s);
                oval(x, y - 6 * s, 0.6f * s, 0.6f * s, rgb(0xFFB347));
            };
            pagoda(X(0.75f), 1.0f * u, 5);
            pagoda(X(0.88f), 0.62f * u, 3);
            pagoda(X(0.09f), 0.72f * u, 4);
            auto lantern = [&](float x, float y, float s, float a, bool water) {
                const float tilt = d.in(-0.10f, 0.10f);
                glow(x, y, s * 3.4f, s * 3.4f, rgb(0xFF9A3C, 0.40f * a), 0.05f);
                auto at = [&](float px, float py) { return pt(x + s * (px - py * tilt), y + s * (py + px * tilt)); };
                poly({at(-0.62f, -0.95f), at(0, -1.12f), at(0.62f, -0.95f), at(0.80f, 0.1f), at(0.48f, 0.95f), at(-0.48f, 0.95f), at(-0.80f, 0.1f)}, rgb(0xF2742B, a));
                poly({at(-0.36f, -0.88f), at(0.36f, -0.88f), at(0.46f, 0.1f), at(0.30f, 0.93f), at(-0.30f, 0.93f), at(-0.46f, 0.1f)}, rgb(0xFFA64A, a));
                if (s > 1.4f * u) glow(x, y + s * 0.45f, s * 0.7f, s * 0.75f, rgb(0xFFF3B8, 0.95f * a), 0.2f);
                line(at(-0.48f, 0.95f), at(0.48f, 0.95f), rgb(0x8A3416, a), s * 0.12f);
                if (water && y < Y(shore)) for (int k = 0; k < 7; ++k) { const float yy = Y(shore) + (Y(shore) - y) * 0.45f + k * 1.1f * u, half = s * d.in(0.3f, 1.0f); line(pt(x - half, yy), pt(x + half, yy), rgb(0xFFA64A, 0.35f * a), 0.4f * u); }
            };
            for (int i = 0; i < 75; ++i) lantern(X(d()), Y(d.in(0.03f, 0.58f)), d.in(0.45f, 1.0f) * u, 0.75f, false);
            for (int i = 0; i < 24; ++i) lantern(X(d()), Y(d.in(0.05f, 0.60f)), d.in(1.3f, 2.2f) * u, 0.95f, true);
            const float near_[][3] = {{0.27f, 0.47f, 4.4f}, {0.40f, 0.40f, 3.4f}, {0.15f, 0.36f, 3.6f}, {0.62f, 0.45f, 4.0f}, {0.93f, 0.42f, 4.4f}, {0.34f, 0.20f, 4.8f}, {0.60f, 0.16f, 4.2f}, {0.86f, 0.15f, 4.6f}, {0.07f, 0.13f, 4.6f}};
            for (const auto& q : near_) lantern(X(q[0]), Y(q[1]), q[2] * u, 1, true);
            for (int i = 0; i < 220; ++i) { const float f = d(), y = Y(shore + (1 - shore) * f), len = d.in(1, 6) * u; const float x = X(d()); line(pt(x, y), pt(x + len, y), rgb(d() < 0.4f ? 0xFFB05A : 0x0A0A24, 0.22f), 0.3f * u); }
            for (int i = 0; i < 13; ++i) {  // and some that float on the river
                const float x = X((i + d.in(0.1f, 0.9f)) / 13), y = Y(d.in(0.70f, 0.97f)), s = (1.2f + (y - Y(0.70f)) / H * 6) * u;
                glow(x, y + s, s * 3.6f, s * 1.3f, rgb(0xFF9A3C, 0.45f));
                poly({pt(x - s * 1.2f, y + s * 0.7f), pt(x + s * 1.2f, y + s * 0.7f), pt(x + s * 0.8f, y + s * 1.05f), pt(x - s * 0.8f, y + s * 1.05f)}, rgb(0xD0486A));
                fillRect(D2D1::RectF(x - s * 0.62f, y - s * 0.7f, x + s * 0.62f, y + s * 0.7f), rgb(0xFFB85A));
                glow(x, y + s * 0.1f, s * 0.7f, s * 0.8f, rgb(0xFFF6CC, 0.95f), 0.2f);
            }
            break;
        }
        case 16: {  // Clockwork
            fillDown(R, {stop(0, 0x2A221C), stop(0.5f, 0x3A2E24), stop(1, 0x1C1612)});
            for (int j = 0; j < 4; ++j)  // riveted plates
                for (int i = 0; i < 6; ++i) {
                    const float x = X(i / 6.f), y = Y(j / 4.f), w = W / 6, h = H / 4;
                    fillRect(D2D1::RectF(x + 0.3f * u, y + 0.3f * u, x + w - 0.3f * u, y + h - 0.3f * u), rgb(blend(0x33291F, 0x463729, d())));
                    for (int k = 0; k < 14; ++k) { const float yy = y + h * d(); line(pt(x + 1 * u, yy), pt(x + w - 1 * u, yy), rgb(0xE0C090, 0.035f), 0.4f * u); }
                    for (float a : {0.06f, 0.94f}) for (float b : {0.08f, 0.92f}) { oval(x + w * a, y + h * b, 0.9f * u, 0.9f * u, rgb(0x15100C)); oval(x + w * a - 0.12f * u, y + h * b - 0.12f * u, 0.7f * u, 0.7f * u, rgb(0x8A6A40)); }
                }
            auto gear = [&](float x, float y, float r, int teeth, float turn, unsigned c, int spokes) {
                const float deep = std::min(0.14f, 2.6f * u / r);
                std::vector<P> edge;
                for (int i = 0; i < teeth; ++i)
                    for (auto [f, out] : {std::pair{0.f, 0.f}, {0.14f, 1.f}, {0.42f, 1.f}, {0.56f, 0.f}}) {
                        const float a = turn + 2 * kPi * (i + f) / teeth, q = r * (1 - deep + deep * out);
                        edge.push_back(pt(x + q * std::cos(a), y + q * std::sin(a)));
                    }
                std::vector<P> under = edge;
                for (P& p : under) p.x += 0.9f * u, p.y += 1.3f * u;
                poly(under, rgb(0x000000, 0.45f));
                poly(edge, rgb(c));
                poly(edge, rgb(shade(c, 0.45f), 0.8f), 0.3f * u);
                ring(x, y, r * (0.90f - deep), rgb(shade(c, -0.35f)), 0.45f * u);
                const float in = r * (0.80f - deep), hub = r * 0.24f;
                for (int i = 0; i < spokes; ++i) {  // the openings between the spokes
                    const float a1 = turn + 2 * kPi * (i + 0.13f) / spokes, a2 = turn + 2 * kPi * (i + 0.87f) / spokes;
                    std::vector<P> hole;
                    for (int k = 0; k <= 10; ++k) { const float a = a1 + (a2 - a1) * k / 10; hole.push_back(pt(x + in * std::cos(a), y + in * std::sin(a))); }
                    for (int k = 10; k >= 0; --k) { const float a = a1 + 0.1f + (a2 - a1 - 0.2f) * k / 10; hole.push_back(pt(x + hub * 1.35f * std::cos(a), y + hub * 1.35f * std::sin(a))); }
                    poly(hole, rgb(0x1A130E));
                    poly(hole, rgb(shade(c, -0.5f)), 0.4f * u);
                }
                glow(x - r * 0.35f, y - r * 0.4f, r * 0.75f, r * 0.6f, rgb(0xFFF0C0, 0.20f));
                oval(x, y, hub, hub, rgb(shade(c, -0.2f)));
                ring(x, y, hub, rgb(shade(c, 0.4f)), 0.35f * u);
                oval(x, y, hub * 0.5f, hub * 0.5f, rgb(0x2A1E14));
                line(pt(x - hub * 0.32f, y - hub * 0.2f), pt(x + hub * 0.32f, y + hub * 0.2f), rgb(shade(c, 0.3f)), hub * 0.16f);
            };
            const unsigned brass = 0xB58A3E, copper = 0xA85A34, steel = 0x7C8288, gold = 0xD0A84A;
            gear(X(0.02f), Y(0.20f), 19 * u, 24, 0.1f, steel, 5);
            gear(X(0.97f), Y(0.84f), 21 * u, 26, 0.0f, steel, 6);
            gear(X(0.60f), Y(0.86f), 17 * u, 22, 0.2f, copper, 5);
            gear(X(0.40f), Y(0.10f), 16 * u, 20, 0.0f, copper, 4);
            gear(X(0.20f), Y(0.52f), 24 * u, 32, 0.0f, brass, 6);
            gear(X(0.405f), Y(0.46f), 9.5f * u, 13, 0.12f, gold, 4);
            gear(X(0.075f), Y(0.86f), 13 * u, 18, 0.05f, copper, 5);
            gear(X(0.77f), Y(0.45f), 26 * u, 34, 0.04f, gold, 7);
            gear(X(0.575f), Y(0.53f), 8.5f * u, 12, 0.0f, steel, 3);
            gear(X(0.955f), Y(0.50f), 10 * u, 14, 0.1f, copper, 4);
            gear(X(0.92f), Y(0.12f), 13 * u, 18, 0.1f, brass, 5);
            gear(X(0.34f), Y(0.88f), 12 * u, 16, 0.1f, brass, 4);
            {   // a clock face on the largest
                const float x = X(0.77f), y = Y(0.45f), r = 11.5f * u;
                oval(x, y, r * 1.08f, r * 1.08f, rgb(0x5A3E1C));
                oval(x, y, r, r, rgb(0xF2E6C8));
                for (int i = 0; i < 60; ++i) { const float a = i * kPi / 30, in = i % 5 ? 0.90f : 0.78f; line(pt(x + r * in * std::cos(a), y + r * in * std::sin(a)), pt(x + r * 0.95f * std::cos(a), y + r * 0.95f * std::sin(a)), rgb(0x2A1E14), (i % 5 ? 0.16f : 0.5f) * u); }
                line(pt(x, y), pt(x + r * 0.45f * std::cos(3.67f), y + r * 0.45f * std::sin(3.67f)), rgb(0x2A1E14), 0.8f * u);
                line(pt(x, y), pt(x + r * 0.72f * std::cos(5.76f), y + r * 0.72f * std::sin(5.76f)), rgb(0x2A1E14), 0.5f * u);
                oval(x, y, 0.9f * u, 0.9f * u, rgb(0xA85A34));
            }
            shadeEdges(0x000000, 0.18f);
            break;
        }
        default: {  // Peacock: feathers over feathers
            fillDown(R, {stop(0, 0x05303A), stop(1, 0x04222E)});
            const float s = H / 5.2f, step = s * 0.86f;
            for (int row = 0; row < 9; ++row)
                for (int i = -1; i * step < W + step; ++i) {
                    const float x = R.left + i * step + (row % 2 ? step / 2 : 0), y = R.top - s * 0.30f + row * s * 0.62f;
                    for (int k = -15; k <= 15; ++k) {  // the barbs, from the quill outwards
                        const float a = kPi / 2 + k * 0.105f, len = s * (0.98f - 0.0011f * k * k) * d.in(0.94f, 1.04f), side = k * 0.012f * s;
                        const unsigned c = blend(k % 2 ? 0x0E7A5E : 0x1C9A66, 0xB59A3A, 0.30f * d());
                        path({pt(x, y - s * 0.25f), pt(x + std::cos(a) * len * 0.45f + side, y + std::sin(a) * len * 0.38f), pt(x + std::cos(a) * len * 0.62f + side * 2, y + std::sin(a) * len * 0.80f)}, rgb(c, 0.95f), 0.95f * u);
                    }
                    const float ey = y + s * 0.36f;  // the eye
                    glow(x, ey, s * 0.50f, s * 0.52f, rgb(0x02161C, 0.55f), 0.55f);
                    oval(x, ey, s * 0.335f, s * 0.38f, rgb(0xC9A23A));
                    oval(x, ey, s * 0.300f, s * 0.345f, rgb(0x3FA35A));
                    oval(x, ey + s * 0.02f, s * 0.245f, s * 0.285f, rgb(0xB4702A));
                    oval(x, ey + s * 0.03f, s * 0.195f, s * 0.225f, rgb(0x18B0B8));
                    oval(x, ey + s * 0.045f, s * 0.130f, s * 0.150f, rgb(0x141E72));
                    poly({pt(x - s * 0.06f, ey - s * 0.13f), pt(x, ey - s * 0.02f), pt(x + s * 0.06f, ey - s * 0.13f)}, rgb(0x18B0B8));
                    glow(x - s * 0.08f, ey - s * 0.10f, s * 0.16f, s * 0.12f, rgb(0xE8FFFF, 0.45f));
                }
            glow(X(0.3f), Y(0.2f), 80 * u, 45 * u, rgb(0x9CF0D8, 0.13f));
            shadeEdges(0x001014, 0.14f);
        }
    }
    rt_->PopAxisAlignedClip();
}
