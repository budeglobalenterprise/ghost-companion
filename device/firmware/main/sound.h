// Soft chimes, made up on the spot. Plain C++.
#pragma once
#include <cmath>
#include <cstdint>

enum class Chime { HELLO, LOVE, REMIND, REST, LISTEN };    // REST: the end of the breathing or of a focus session

class ChimePlayer {
public:
    explicit ChimePlayer(Chime c) : kind(c) {}
    int samples() const { static const int ms[] = {1800, 1200, 2200, 2400, 380}; return ms[int(kind)] * 16; }
    void fill(int16_t *out, int n) {
        struct Note { float hz, at, fall; };       // when it starts (s), how fast it fades
        static const Note notes[5][4] = {
            {{392, 0, 2.2f}, {494, .22f, 2.2f}, {587, .44f, 2}, {784, .66f, 1.8f}},
            {{587, 0, 3}, {740, .16f, 2.6f}, {880, .32f, 2.4f}, {0, 0, 1}},
            {{659, 0, 2.6f}, {880, .3f, 2.4f}, {659, .9f, 2.6f}, {880, 1.2f, 2.2f}},
            {{587, 0, 1.6f}, {440, .4f, 1.6f}, {392, .8f, 1.5f}, {294, 1.2f, 1.4f}},
            {{659, 0, 14}, {880, .1f, 12}, {0, 0, 1}, {0, 0, 1}},
        };
        const int total = samples();
        for (int i = 0; i < n; i++, at++) {
            const float t = at / 16000.f;
            float v = 0;
            for (const Note &k : notes[int(kind)]) {
                const float u = t - k.at;
                if (k.hz <= 0 || u < 0) continue;
                const float a = std::fmod(k.hz * u, 1.f) * 6.2831853f;
                v += (std::sin(a) + .12f * std::sin(2 * a)) * std::exp(-u * k.fall) * std::fmin(1.f, u * 40);      // 25 ms to swell, no hard edge
            }
            const float end = std::fmin(1.f, float(total - at) / 2400);    // no click at the end
            out[i] = at < total ? int16_t(3000 * v * end) : 0;
        }
    }
private:
    Chime kind;
    int at = 0;
};
