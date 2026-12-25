// The three sets of sounds. Every one is made here from short noise bursts and tones: there are no sound files, and no
// melody that belongs to anybody.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>

#include "ui/sound.h"

namespace {
constexpr float kTau = 6.2831853f;
using Wave = std::vector<float>;

float noise(uint32_t& seed) {
    seed = seed * 1664525u + 1013904223u;
    return float(int32_t(seed)) / 2147483648.f;
}

float pick(std::initializer_list<float> v, int i) { return v.begin()[i]; }

// Adds f(seconds since `at`) for `len` seconds; the wave grows as needed.
template <class F>
void add(Wave& w, float at, float len, F f) {
    const size_t from = size_t(at * kSoundRate), n = size_t(len * kSoundRate);
    if (w.size() < from + n) w.resize(from + n);
    for (size_t i = 0; i < n; ++i) w[from + i] += f(float(i) / kSoundRate) * std::min(1.f, float(n - i) / 200.f);  // (no click at its end)
}

// A wooden knock: a burst of soft noise with a low tone under it.
void knock(Wave& w, float at, float loud, float pitch, uint32_t seed, float soft = 0.35f) {
    float low = 0;
    add(w, at, 0.09f, [&](float t) {
        low += soft * (noise(seed) - low);
        const float tone = std::sin(kTau * pitch * t) * std::exp(-t / 0.018f) + 0.4f * std::sin(kTau * pitch * 2.7f * t) * std::exp(-t / 0.008f);
        return loud * (0.9f * low * std::exp(-t / 0.006f) + 0.5f * tone);
    });
}

// A soft bell.
void bell(Wave& w, float at, float loud, float pitch, float fade = 0.13f) {
    add(w, at, fade * 5, [&](float t) { return loud * std::min(1.f, t / 0.006f) * std::exp(-t / fade) * (std::sin(kTau * pitch * t) + 0.25f * std::sin(kTau * pitch * 2 * t)); });
}

// A harp string: the high partials die away first.
void harp(Wave& w, float at, float loud, float pitch, float fade = 0.55f) {
    add(w, at, fade * 3.5f, [&](float t) {
        float s = 0;
        for (int k = 1; k <= 6; ++k) s += std::sin(kTau * pitch * k * (1 + 0.0004f * k * k) * t) * std::exp(-t * (0.6f + 0.9f * k) / fade) / float(k * k) * (k == 2 ? 1.6f : 1.f);
        return loud * std::min(1.f, t / 0.003f) * s;
    });
}

// A brass toy: pitch may slide, wobble and go "wah".
void horn(Wave& w, float at, float len, float loud, float from, float to, float wobble = 0, float wah = 0) {
    float phase = 0, soft = 0;
    add(w, at, len, [&](float t) {
        const float x = t / len, pitch = (from + (to - from) * x) * (1 + wobble * std::sin(kTau * 6.5f * t));
        phase += pitch / kSoundRate;
        phase -= std::floor(phase);
        const float open = wah > 0 ? 0.10f + 0.30f * std::fabs(std::sin(3.14159f * t * wah)) : 0.34f;
        soft += open * ((2 * phase - 1) - soft);
        return loud * soft * std::min({1.f, t / 0.02f, (len - t) / 0.05f});
    });
}

// A spring: boing.
void boing(Wave& w, float at, float loud, float pitch) {
    add(w, at, 0.42f, [&](float t) { return loud * std::exp(-t / 0.13f) * std::sin(kTau * pitch * t * (1 + 0.5f * t) + 3.2f * std::exp(-t / 0.2f) * std::sin(kTau * 23 * t)); });
}

// A drop: a tone that jumps up.
void bloop(Wave& w, float at, float loud, float from, float to) {
    float phase = 0;
    add(w, at, 0.085f, [&](float t) {
        const float x = t / 0.085f;
        phase += (from + (to - from) * x * x) / kSoundRate;
        return loud * std::sin(kTau * phase) * std::min(1.f, t / 0.004f) * (1 - x * x);
    });
}

void wood(Wave& w, Sound s, int count, float gap) {
    switch (s) {
        case Sound::Checker:
            for (int i = 0; i < count; ++i) knock(w, gap * i, 0.75f, 430.f + 35.f * (i % 2), 77u + i);
            break;
        case Sound::Dice: {
            const float at[] = {0, 0.045f, 0.075f, 0.13f, 0.165f, 0.23f, 0.29f, 0.37f};
            for (int i = 0; i < 8; ++i) knock(w, at[i], 0.6f - 0.05f * i, 1150.f + 170.f * ((i * 5) % 4), 900u + i);
            break;
        }
        case Sound::Turn: bell(w, 0, 0.32f, 659.3f); bell(w, 0.13f, 0.32f, 880.f); break;
        case Sound::Invitation: bell(w, 0, 0.32f, 784.f); bell(w, 0.12f, 0.32f, 987.8f); bell(w, 0.24f, 0.36f, 1174.7f); break;
        case Sound::Win:
            for (int i = 0; i < 4; ++i) bell(w, 0.13f * i, 0.26f, pick({523.3f, 659.3f, 784.f, 1046.5f}, i), i == 3 ? 0.34f : 0.17f);
            break;
        default: bell(w, 0, 0.28f, 440.f, 0.2f); bell(w, 0.24f, 0.28f, 349.2f, 0.34f);
    }
}

// Ivory on felt, dice in a leather cup, a harp.
void classy(Wave& w, Sound s, int count, float gap) {
    switch (s) {
        case Sound::Checker:
            for (int i = 0; i < count; ++i) {
                knock(w, gap * i, 0.62f, 215.f + 12.f * (i % 2), 31u + i, 0.10f);  // the felt
                add(w, gap * i, 0.05f, [&](float t) { return 0.20f * std::sin(kTau * (1720.f + 90 * (i % 2)) * t) * std::exp(-t / 0.007f); });
            }
            break;
        case Sound::Dice: {
            const float cup[] = {0, 0.07f, 0.115f, 0.18f, 0.225f, 0.29f};
            for (int i = 0; i < 6; ++i) knock(w, cup[i], 0.34f, 300.f + 45.f * ((i * 5) % 4), 500u + i, 0.09f);
            for (int i = 0; i < 2; ++i) knock(w, 0.44f + 0.075f * i, 0.55f - 0.1f * i, 620.f + 80 * i, 520u + i, 0.16f);
            break;
        }
        case Sound::Turn: harp(w, 0, 0.34f, 587.3f); harp(w, 0.16f, 0.36f, 880.f, 0.7f); break;
        case Sound::Invitation:
            for (int i = 0; i < 4; ++i) harp(w, 0.11f * i, 0.30f, pick({523.3f, 659.3f, 784.f, 1046.5f}, i), 0.6f);
            break;
        case Sound::Win: {
            const float run[] = {293.7f, 370.f, 440.f, 587.3f, 740.f, 880.f, 1174.7f};
            for (int i = 0; i < 7; ++i) harp(w, 0.075f * i, 0.20f, run[i], 0.7f);
            for (float p : {293.7f, 440.f, 587.3f, 740.f}) harp(w, 0.66f, 0.17f, p, 0.95f);
            break;
        }
        default: harp(w, 0, 0.32f, 440.f, 0.8f); harp(w, 0.30f, 0.32f, 349.2f, 0.8f); harp(w, 0.60f, 0.34f, 293.7f, 1.0f);
    }
}

// The toy box.
void corny(Wave& w, Sound s, int count, float gap) {
    switch (s) {
        case Sound::Checker:
            for (int i = 0; i < count; ++i) bloop(w, gap * i, 0.55f, 260.f + 60 * (i % 2), 900.f + 150 * (i % 3));
            break;
        case Sound::Dice:
            for (int i = 0; i < 7; ++i) knock(w, 0.05f * i, 0.5f, pick({700.f, 940.f, 620.f, 1050.f, 780.f, 1180.f, 880.f}, i), 60u + i, 0.6f);
            boing(w, 0.36f, 0.42f, 190.f);
            break;
        case Sound::Turn: horn(w, 0, 0.15f, 0.55f, 330, 300); horn(w, 0.20f, 0.24f, 0.55f, 330, 285); break;
        case Sound::Invitation:  // cuckoo
            for (int i = 0; i < 2; ++i)
                for (int k = 0; k < 2; ++k)
                    add(w, 0.62f * i + 0.22f * k, k ? 0.26f : 0.17f, [&](float t) { return 0.42f * std::min(1.f, t / 0.02f) * std::exp(-t / 0.22f) * (std::sin(kTau * (k ? 659.3f : 830.6f) * t) + 0.12f * std::sin(kTau * (k ? 1318.5f : 1661.f) * t)); });
            break;
        case Sound::Win:  // ta-daa!
            for (float p : {392.f, 493.9f, 587.3f}) { horn(w, 0, 0.13f, 0.24f, p, p); horn(w, 0.19f, 0.85f, 0.24f, p * 1.3348f, p * 1.3348f, 0.012f); }
            for (int i = 0; i < 9; ++i) bell(w, 0.35f + 0.055f * i, 0.07f, 1568.f + 190.f * ((i * 4) % 9), 0.08f);
            break;
        default:  // the sad trombone
            for (int i = 0; i < 3; ++i) horn(w, 0.27f * i, 0.24f, 0.52f, pick({293.7f, 277.2f, 261.6f}, i), pick({288.f, 272.f, 256.f}, i), 0, 4.2f);
            horn(w, 0.81f, 0.85f, 0.55f, 246.9f, 233.f, 0.022f, 3.5f);
    }
}
}  // namespace

std::vector<float> soundWave(Sound s, int set, int count, float gap) {
    Wave w;
    if (s == Sound::Sample) {
        for (Sound part : {Sound::Dice, Sound::Checker, Sound::Turn}) {
            const Wave p = soundWave(part, set, 2, 0.22f);
            w.insert(w.end(), p.begin(), p.end());
            w.resize(w.size() + kSoundRate / 6);
        }
        return w;
    }
    (set == 1 ? classy : set == 2 ? corny : wood)(w, s, count, gap);
    for (float& x : w) x = std::tanh(x * 1.15f);  // (never harsher than full scale)
    return w;
}
