// The room she can switch by voice, touch, chat or cloud. A simulation: nothing real is wired up. Plain C++, tested on a PC.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

enum class Thing : uint8_t { LIGHT, BRIGHT, COLOUR, FAN, SPEED, PLUG };
struct Paint { const char *name; uint32_t rgb; };
constexpr Paint PAINTS[] = {{"warm", 0xFFB45A}, {"white", 0xFFFFFF}, {"blue", 0x5A96FF}, {"green", 0x64DC8C}};
constexpr const char *SCENES[] = {"Focus", "Relax", "Sleep", "All off"};

struct Room {                                      // saved on the box as it is
    uint8_t version = 1, light = 1, bright = 70, colour = 0, fan = 0, speed = 1, plug = 0;
    uint8_t linked = 0;                            // a focus session sets the Focus scene

    void clean() {
        if (version != 1) *this = {};
        light = light != 0; fan = fan != 0; plug = plug != 0; linked = linked != 0;
        bright = std::clamp<uint8_t>(bright, 5, 100); colour = std::min<uint8_t>(colour, 3); speed = std::clamp<uint8_t>(speed, 1, 3);
    }
    int level() const { return light ? bright : 0; }
    int wind() const { return fan ? speed : 0; }

    // The only way in, for everybody. False: that is not a value this thing has, and nothing changed.
    bool apply(Thing t, int v) {
        const auto in = [&](int hi) { return v >= 0 && v <= hi; };
        switch (t) {
            case Thing::LIGHT: if (!in(1)) return false; light = v; return true;
            case Thing::BRIGHT: if (!in(100)) return false; light = v > 0; if (v) bright = std::max(5, v); return true;
            case Thing::COLOUR: if (!in(3)) return false; colour = v; light = 1; return true;
            case Thing::FAN: if (!in(1)) return false; fan = v; return true;
            case Thing::SPEED: if (!in(3)) return false; fan = v > 0; if (v) speed = v; return true;
            case Thing::PLUG: if (!in(1)) return false; plug = v; return true;
        }
        return false;
    }
    bool scene(int n) {
        const struct { uint8_t level, colour, wind, plug; } all[] = {{85, 1, 1, 1}, {35, 0, 1, 0}, {0, 0, 1, 0}, {0, 0, 0, 0}};
        if (n < 0 || n > 3) return false;
        if (all[n].level) apply(Thing::COLOUR, all[n].colour);
        apply(Thing::BRIGHT, all[n].level); apply(Thing::SPEED, all[n].wind); apply(Thing::PLUG, all[n].plug);
        return true;
    }
    // A section of lines.txt, "room.something". Returns the section that says what happened, or null: not one of these.
    const char *say(const char *what) {
        if (strncmp(what, "room.", 5)) return nullptr;
        const char *const w = what + 5;
        const auto is = [&](const char *s) { return !strcmp(w, s); };
        if (is("light")) { light = !light; return light ? "room.on" : "room.off"; }
        if (is("fan")) { fan = !fan; return fan ? "room.fanon" : "room.fanoff"; }
        if (is("on") || is("off")) apply(Thing::LIGHT, is("on"));
        else if (is("dim")) apply(Thing::BRIGHT, light ? std::max(10, bright - 30) : 20);
        else if (is("bright")) apply(Thing::BRIGHT, light ? std::min(100, bright + 30) : 100);
        else if (is("fanon") || is("fanoff")) apply(Thing::FAN, is("fanon"));
        else if (is("fan1") || is("fan2") || is("fan3")) apply(Thing::SPEED, w[3] - '0');
        else if (is("faster")) { apply(Thing::SPEED, std::min(3, wind() + 1)); return speed == 3 ? "room.fan3" : speed == 2 ? "room.fan2" : "room.fan1"; }
        else if (is("slower")) { apply(Thing::SPEED, std::max(0, wind() - 1)); return !fan ? "room.fanoff" : speed == 2 ? "room.fan2" : "room.fan1"; }
        else if (is("plugon") || is("plugoff")) apply(Thing::PLUG, is("plugon"));
        else if (is("focus") || is("relax") || is("sleep") || is("alloff")) scene(is("focus") ? 0 : is("relax") ? 1 : is("sleep") ? 2 : 3);
        else {
            for (int i = 0; i < 4; i++) if (is(PAINTS[i].name)) { apply(Thing::COLOUR, i); return what; }
            return nullptr;
        }
        return what;
    }
    // The colour picker of the dashboard knows 16 million colours, the lamp four.
    static int nearest(uint32_t rgb) {
        int best = 0; long least = 1L << 30;
        for (int i = 0; i < 4; i++) {
            long d = 0;
            for (int s : {0, 8, 16}) { const long k = long(rgb >> s & 255) - long(PAINTS[i].rgb >> s & 255); d += k * k; }
            if (d < least) { least = d; best = i; }
        }
        return best;
    }
};

// From CircuitDigest Cloud: one of its catalog keys and a number. False: not for the room, or not a value it takes.
inline bool roomKey(const char *key, double value, Thing &t, int &v) {
    if (!key || !std::isfinite(value) || std::trunc(value) != value || value < 0 || value > 0xFFFFFF) return false;
    const struct { const char *key; Thing t; int hi; } all[] = {{"light-1", Thing::LIGHT, 1}, {"percentage-2", Thing::BRIGHT, 100}, {"color-1", Thing::COLOUR, 0xFFFFFF},
                                                               {"fan-1", Thing::FAN, 1}, {"setpoint-3", Thing::SPEED, 3}, {"relay-1", Thing::PLUG, 1}};
    for (auto &k : all) if (!strcmp(key, k.key) && value <= k.hi) { t = k.t; v = t == Thing::COLOUR ? Room::nearest(uint32_t(value)) : int(value); return true; }
    return false;
}
inline bool roomTelemetry(char *out, size_t size, const Room &r, unsigned id) {
    const int n = snprintf(out, size,
        R"({"reqID":"r%u","data":[{"variable":"light-1","value":%d,"timestamp":0},{"variable":"percentage-2","value":%d,"timestamp":0},)"
        R"({"variable":"color-1","value":%u,"timestamp":0},{"variable":"fan-1","value":%d,"timestamp":0},)"
        R"({"variable":"setpoint-3","value":%d,"timestamp":0},{"variable":"relay-1","value":%d,"timestamp":0}]})",
        id, r.light, r.level(), unsigned(PAINTS[r.colour].rgb), r.fan, r.wind(), r.plug);
    return n > 0 && size_t(n) < size;
}
