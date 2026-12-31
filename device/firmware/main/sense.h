// What the sensors say, for CircuitDigest Cloud. Numbers only, never sound. Plain C++, tested on a PC.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>

struct Sense {
    bool dock = false, here = false;               // the SENSOR dock is there; its radar has seen somebody in the last minutes
    float c = 0, rh = 0;                           // of the dock
    int noise = 0, volume = 0;                     // how loud the room is: dB, but not calibrated
    unsigned touches = 0, moves = 0;               // since the box was switched on
    bool dated = false;                            // it knows what day it is; only then the next three count
    int glasses = 0, focus = 0, streak = 0;        // today: water and whole focus minutes; and days in a row with a session

    // Worth sending before its time. The noise never is: it changes all the time.
    bool differs(const Sense &o) const {
        return dock != o.dock || here != o.here || volume != o.volume || touches != o.touches || moves != o.moves || dated != o.dated || glasses != o.glasses || focus != o.focus || streak != o.streak || std::fabs(c - o.c) >= .3f || std::fabs(rh - o.rh) >= 2;
    }
};
inline int decibels(float level) { return level <= 1 ? 0 : int(20 * std::log10(level) + .5f); }
inline bool senseTelemetry(char *out, size_t size, const Sense &s, unsigned id) {
    char air[200] = "", today[180] = "";
    if (s.dock && !std::isfinite(s.c + s.rh)) return false;
    if (s.dock) snprintf(air, sizeof air, R"({"variable":"temperature-1","value":%.1f,"timestamp":0},{"variable":"humidity-1","value":%.0f,"timestamp":0},{"variable":"motion-1","value":%d,"timestamp":0},)", s.c, s.rh, s.here);
    if (s.dated) snprintf(today, sizeof today, R"({"variable":"count-4","value":%d,"timestamp":0},{"variable":"count-5","value":%d,"timestamp":0},{"variable":"level-2","value":%d,"timestamp":0},)", s.glasses, s.focus, s.streak);
    const int n = snprintf(out, size,
        R"({"reqID":"s%u","data":[%s%s{"variable":"analog-input-2","value":%d,"timestamp":0},{"variable":"count-2","value":%u,"timestamp":0},)"
        R"({"variable":"count-3","value":%u,"timestamp":0},{"variable":"setpoint-4","value":%d,"timestamp":0}]})",
        id, air, today, s.noise, s.touches, s.moves, s.volume);
    return n > 0 && size_t(n) < size;
}
