// Turns the motion sensor's numbers into things that happened. Plain C++, tested on a PC.
// Which way the chip sits in the box does not matter: "upright" is however the box stood when it was last still.
#pragma once
#include <cmath>
#include "brain.h"
#include "config.h"

class Motion {
public:
    float jolt = 0, turn = 0;                      // g and degrees a second, for the log
    float tiltX = 0, tiltY = 0;                    // -1 .. 1, moves the scenery
    // a: g, w: degrees a second, called every 20 ms. Returns QUIET when nothing happened.
    Trigger feed(const float (&a)[3], const float (&w)[3], uint32_t now) {
        constexpr float DT = .02f;
        // The chip sometimes answers with an empty reading: no gravity at all, or every turn rate at its limit.
        if ((!a[0] && !a[1] && !a[2]) || (w[0] <= -499 && w[1] <= -499 && w[2] <= -499)) return Trigger::QUIET;
        float dot = 0, gg = 0, rr = 0;
        jolt = turn = 0;
        for (int i = 0; i < 3; i++) {
            jolt += (a[i] - g[i]) * (a[i] - g[i]);
            turn += w[i] * w[i];
            g[i] += (a[i] - g[i]) * .1f;
        }
        jolt = std::sqrt(jolt); turn = std::sqrt(turn);
        if (warm < 100) { if (++warm == 100) settle(now); return Trigger::QUIET; }
        for (int i = 0; i < 3; i++) { dot += g[i] * rest[i]; gg += g[i] * g[i]; rr += rest[i] * rest[i]; }
        dot /= std::sqrt(gg * rr) + 1e-6f;

        int down = 0;                              // the axis that points down; the other two are the tilt
        for (int i = 1; i < 3; i++) if (std::fabs(rest[i]) > std::fabs(rest[down])) down = i;
        const int i = down == 0, j = down == 2 ? 1 : 2;
        tiltX = std::clamp((g[i] - rest[i]) * 2, -1.f, 1.f);
        tiltY = std::clamp((g[j] - rest[j]) * 2, -1.f, 1.f);

        const bool still = turn < STILL_DPS && jolt < STILL_G;
        const bool rested = now - movedAt > REST_MS;
        if (still) { if (moving) moving--; } else if (++moving > 12) { movedAt = now; moving = 12; }
        spun = turn > 120 ? spun + turn * DT : std::max(0.f, spun - 300 * DT);
        rough = jolt > SHAKE_G ? rough + 1 : std::max(0.f, rough - .25f);
        flipped = dot < -.6f ? flipped + 1 : 0;
        flat = std::fabs(dot) < .4f ? flat + 1 : 0;
        if (dot > .8f) posed = false;
        lean = still && dot > .5f && dot < .94f ? lean + 1 : 0;                 // 20 to 60 degrees
        if (dot > .97f) leaned = false;
        if ((posed || leaned) && now - movedAt > 8000) { settle(now); posed = leaned = false; }      // it lives this way round now

        Trigger t = Trigger::QUIET;
        // In her hands: from the first real movement until it stands still again.
        const bool started = movedAt == now && !handled;
        if (started) { handled = true; carried = false; handledAt = now; }
        if (jolt > DROP_G) { spikeAt = now; spiked = true; }
        if (handled && now - movedAt > 600) {
            handled = false;
            if (now - handledAt > 1200 && spiked && now - spikeAt < 1500) t = Trigger::PUTDOWN;
        } else if (handled && !carried && now - handledAt > 12000) { carried = true; t = Trigger::CARRY; }
        // A bump: a short jolt out of nowhere, and then nothing.
        if (!knocking && !handled && moving <= 1 && jolt > KNOCK_G) { knocking = true; knockAt = now; loud = 0; }
        if (knocking) {
            loud += !still;
            if (now - knockAt >= 240) { knocking = false; if (!handled && loud <= 7 && t == Trigger::QUIET) t = Trigger::KNOCK; }
        }

        if (spun > 500) { t = Trigger::DIZZY; spun = 0; }
        else if (rough >= 4) t = Trigger::SHAKE;
        else if (!posed && flipped > 25) { t = Trigger::UPSIDE; }
        else if (!posed && flat > 60) { t = Trigger::LYING; }
        else if (!leaned && lean > 150) { t = Trigger::CROOKED; }
        else if (rested && movedAt == now) t = Trigger::LIFT;
        if (t == Trigger::QUIET) return t;
        const uint32_t gap = t != toldWhat ? 1000 : t == Trigger::KNOCK ? 12000 : 3000;
        if (told && now - toldAt < gap) return Trigger::QUIET;
        if (t == Trigger::UPSIDE || t == Trigger::LYING) posed = true;
        if (t == Trigger::CROOKED) leaned = true;
        told = true; toldAt = now; toldWhat = t;
        return t;
    }

private:
    float g[3] = {}, rest[3] = {}, spun = 0, rough = 0;
    int warm = 0, moving = 0, lean = 0, loud = 0, flipped = 0, flat = 0;
    bool posed = false, leaned = false, told = false, handled = false, carried = false, spiked = false, knocking = false;
    Trigger toldWhat = Trigger::QUIET;
    uint32_t handledAt = 0, spikeAt = 0, knockAt = 0;
    uint32_t movedAt = 0, toldAt = 0;
    void settle(uint32_t now) { for (int i = 0; i < 3; i++) rest[i] = g[i]; movedAt = now; flat = flipped = lean = 0; }
};
