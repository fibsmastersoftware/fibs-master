// Plays the sounds of the game (sound_waves.cpp makes them).
#include "ui/sound.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <map>
#include <tuple>
#include <vector>

#include "ui/app.h"

// A .wav file in memory, 16 bit mono.
static std::vector<uint8_t> wav(const std::vector<float>& w, float volume) {
    std::vector<uint8_t> f;
    auto word = [&](uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) f.push_back(uint8_t(v >> (8 * i))); };
    auto tag = [&](const char* t) { f.insert(f.end(), t, t + 4); };
    const uint32_t bytes = uint32_t(w.size() * 2);
    tag("RIFF"); word(36 + bytes, 4); tag("WAVE"); tag("fmt "); word(16, 4); word(1, 2); word(1, 2);
    word(kSoundRate, 4); word(kSoundRate * 2, 4); word(2, 2); word(16, 2); tag("data"); word(bytes, 4);
    for (float x : w) word(uint32_t(int32_t(std::clamp(x * volume, -1.f, 1.f) * 32000)), 2);
    return f;
}

void App::play(Sound s, int count) {
    if (!sounds_) return;
    if (backgroundLaunch()) {  // tests are silent: they read here what would have been heard
        static const char* const names[] = {"dice", "checker", "turn", "invitation", "win", "loss", "sample"};
        std::ofstream(dataDir_ / L"sounds.txt", std::ios::app) << names[int(s)] << (s == Sound::Checker ? " " + std::to_string(count) : "") << "\n";
        return;
    }
    // Windows plays one of these at a time: a checker must not cut off a bell, nor anything but an invitation the end of a game
    static ULONGLONG bellUntil = 0, endUntil = 0;
    const ULONGLONG now = GetTickCount64();
    const bool isEnd = s == Sound::Win || s == Sound::Loss, asked = s == Sound::Sample, isBell = isEnd || asked || s == Sound::Turn || s == Sound::Invitation;
    if (!isBell && now < bellUntil) return;
    if (!isEnd && !asked && s != Sound::Invitation && now < endUntil) return;
    count = s == Sound::Checker ? std::clamp(count, 1, 4) : 1;
    const int gapMs = speed_ == 2 ? 80 : int(220 * animScale());
    static std::map<std::tuple<int, int, int, int, int>, std::vector<uint8_t>> made;  // (stays in memory while it plays)
    std::vector<uint8_t>& f = made[{int(s), count, gapMs, sounds_, soundSet_}];
    if (f.empty()) f = wav(soundWave(s, soundSet_, count, gapMs / 1000.f), sounds_ == 1 ? 0.3f : 0.9f);
    if (isBell) bellUntil = now + 450;
    if (isEnd) endUntil = now + (f.size() / 2 * 1000) / kSoundRate;
    PlaySoundW(reinterpret_cast<const wchar_t*>(f.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

// From the timer: rings once when FIBS waits for a decision of ours after the opponent's turn. Rolls and moves the
// program makes for the player ring nothing.
void App::turnSound() {
    const auto& o = online_;
    const bool ours = o.inMatch && conn_.active() && !o.bearing && (o.rollOrDouble || o.moving || o.oppDoubled || o.oppResigned || o.betweenGames);
    if (ours && !turnRang_) play(Sound::Turn);
    if (ours) turnRang_ = true;
    else if (!o.inMatch || (o.bs.turn != 0 && !o.bs.myTurn())) turnRang_ = false;
}
