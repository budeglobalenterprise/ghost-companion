// When to speak. It is quiet until something happens; these two decide what counts. Plain C++, tested on a PC.
#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include "brain.h"
#include "config.h"

// The check-ins, and falling asleep when nothing goes on.
class Moments {
public:
    Moments(std::function<uint32_t()> rnd, uint32_t now) : random(std::move(rnd)), last(now) {}
    void plan(uint8_t howOften, uint32_t now) {
        rate = howOften;
        const uint32_t lo = CHECKIN_MIN[rate][0] * 60000, hi = CHECKIN_MIN[rate][1] * 60000;
        next = now + lo + (hi > lo ? random() % (hi - lo) : 0);
    }
    void happened(uint32_t now) { last = now; plan(rate, now); }       // so a check-in never treads on a real moment
    bool asleep(uint32_t now) const { return now - last > SLEEP_AFTER_S * 1000; }
    // resting: night, or she wants quiet. Then the next check-in is put off, not saved up.
    bool checkin(uint32_t now, bool resting) {
        if (!rate || int32_t(now - next) < 0) return false;
        plan(rate, now);
        if (resting) return false;
        if (asleep(now)) last = now - SLEEP_AFTER_S * 1000 + 60000;    // up for a minute, then back to sleep
        return true;
    }
private:
    std::function<uint32_t()> random;
    uint32_t last, next = 0;
    uint8_t rate = 0;
};

// Loudness in, "she said something" out.
class VoiceGate {
public:
    float floor = 150;                             // how loud the room is
    int spoken = 0, silence = 0, peak = 0;
    bool voice = false;
    void restart() { spoken = silence = peak = 0; breath = 0; voice = false; shape.clear(); }
    // l: level of the last `step` ms. breathy: how much of it is hiss, 0 .. 1. QUIET means: nothing to answer (yet).
    Trigger feed(int l, int step, float breathy = 0) {
        voice = l > std::max<float>(VOICE_MIN, floor * 3);
        if (voice) { spoken += step; silence = 0; peak = std::max(peak, l); breath += breathy * step; }
        else {
            floor = l < floor ? floor * .8f + l * .2f : std::min(floor * 1.02f + 1, std::max(floor, 1500.f));
            silence += step;
        }
        if (spoken && shape.size() < 150) shape.push_back(l);
        Trigger t = Trigger::QUIET;
        if (spoken > 10000) { floor = l; restart(); }                      // nobody talks that long without a breath: a fan, music
        else if (spoken && silence >= (spoken < 160 ? 300 : 650)) {
            if (spoken >= 160) t = laughing() ? Trigger::LAUGHED : peak > LOUD_LEVEL ? Trigger::LOUD : peak < WHISPER_LEVEL && breath > .3f * spoken ? Trigger::WHISPER : Trigger::SPOKE;
            else if (spoken <= 100 && peak > CLAP_LEVEL) t = Trigger::CLAP;
            restart();
        }
        return t;
    }
private:
    float breath = 0;
    std::vector<int> shape;                        // the loudness of all she just said
    // Ha ha ha ha: at least four bursts, evenly spaced, with near silence between them. Talk is rarely that regular.
    bool laughing() const {
        std::vector<int> at;
        int top = 0, topAt = 0, low = 1 << 30;
        bool rising = true;
        for (int i = 0; i < int(shape.size()); i++) {
            const int l = shape[i];
            if (rising) {
                if (l > top) { top = l; topAt = i; }
                else if (l < top * .35f) { if (top > peak / 4) at.push_back(topAt); rising = false; low = l; }
            } else {
                low = std::min(low, l);
                if (l > low * 3 && l > VOICE_MIN) { rising = true; top = l; topAt = i; }
            }
        }
        if (at.size() < 4) return false;
        int lo = 1 << 30, hi = 0;
        for (size_t i = 1; i < at.size(); i++) { lo = std::min(lo, at[i] - at[i - 1]); hi = std::max(hi, at[i] - at[i - 1]); }
        return lo >= 4 && hi <= 10 && hi - lo <= 2;                        // 130 to 320 ms apart
    }
};

// The recogniser is slower than the gate: this waits for a word before "she said something" counts, and lets the
// longest phrase win ("okay you are right" over "okay").
class Judge {
public:
    VoiceGate gate;
    bool strict = false;                           // somebody can answer whole sentences: a phrase inside a longer one does not count
    int always = -1;                               // except this section
    void restart() { gate.restart(); best = {}; words = 0; pending = Trigger::QUIET; recent = 0; }
    // What the recogniser came up with.
    void offer(const char *text, int cat, float sure) {
        const int n = 1 + std::count(text, text + strlen(text), ' ');
        if (!recent || sure < (n > 1 ? PHRASE_SURE : WORD_SURE) || n < words) return;
        best = {Trigger::PHRASE, int16_t(cat)};
        words = n;
    }
    Heard feed(int l, int step, float breathy) {
        const int spoken = gate.spoken;
        const Trigger t = gate.feed(l, step, breathy);
        recent = gate.voice ? 2500 : std::max(0, recent - step);
        if (t == Trigger::CLAP) { restart(); return {t}; }
        if (t != Trigger::QUIET) { pending = t; waited = 0; length = spoken; }
        else if (pending != Trigger::QUIET) waited += step;
        const int said = pending != Trigger::QUIET ? length : gate.spoken;
        if (best.t != Trigger::QUIET && words == 1 && said > 1500) { best = {}; words = 0; }      // one word out of a whole story
        if (strict && best.t != Trigger::QUIET && best.cat != always && said > 600 + words * 450) { best = {}; words = 0; }
        if (best.t != Trigger::QUIET && !gate.voice && (pending != Trigger::QUIET || gate.silence >= 350)) {
            const Heard h = best;
            restart();
            return h;
        }
        if (pending != Trigger::QUIET && waited >= HOLD_MS && !gate.voice) { const Trigger p = pending; restart(); return {p}; }
        return {};
    }
private:
    Heard best;
    int words = 0, recent = 0, waited = 0, length = 0;
    Trigger pending = Trigger::QUIET;
};
