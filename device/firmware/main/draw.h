// Smooth shapes and text, drawn into one strip of the screen at a time. Plain C++, no ESP headers.
#pragma once
#include <algorithm>
#include <cmath>
#include <iterator>
#include <cstring>
#include "face.h"
#include "font.h"

using Color = uint16_t;
constexpr Color rgb(int r, int g, int b) { return Color((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); }
constexpr float PI = 3.14159265f;

// The strip being drawn, plus the offset and scale that place the whole character.
inline uint16_t *buf;
inline int top, rows;
inline float ox, oy, sc = 1;

inline Color mix(Color d, Color s, int a) {   // a: 0 .. 32
    uint32_t dd = (d | uint32_t(d) << 16) & 0x07E0F81F, ss = (s | uint32_t(s) << 16) & 0x07E0F81F;
    dd = (dd + ((ss - dd) * a >> 5)) & 0x07E0F81F;
    return Color(dd | dd >> 16);
}
inline float cover(float l, float r, int x) { return std::max(0.f, std::min(r, x + 1.f) - std::max(l, float(x))); }

struct Span { float l = 1, r = 0; };
struct Cut { int keep = 0; float a = 0, b = 0; };   // keep +1: only below the line y = a + b*x, -1: only above

inline void trim(Span &s, const Cut &c, float y) {
    if (!c.keep) return;
    float d = (y - c.a) * c.keep, k = c.b * c.keep;  // keep x where d - k*x >= 0
    if (std::fabs(k) < 1e-4f) { if (d < 0) s = {}; return; }
    if (k > 0) s.r = std::min(s.r, d / k); else s.l = std::max(s.l, d / k);
}

// Any shape that is one span per row: ext(y) gives its left and right edge. Edges are smoothed.
template <class F> void shape(float y0, float y1, Color col, F ext, float alpha = 1, Cut cut = {}) {
    int from = std::max(top, int(std::floor(y0 * sc + oy))), to = std::min(top + rows - 1, int(std::ceil(y1 * sc + oy)));
    for (int y = from; y <= to; y++) {
        Span s[2];
        for (int i = 0; i < 2; i++) {
            float fy = (y + .25f + .5f * i - oy) / sc;
            s[i] = ext(fy);
            trim(s[i], cut, fy);
            if (s[i].l < s[i].r) { s[i].l = std::max(0.f, s[i].l * sc + ox); s[i].r = std::min(float(SCREEN_W), s[i].r * sc + ox); }
        }
        bool a = s[0].l < s[0].r, b = s[1].l < s[1].r;
        if (!a && !b) continue;
        if (!a) s[0] = {s[1].l, s[1].l};
        if (!b) s[1] = {s[0].l, s[0].l};
        int x0 = int(std::min(s[0].l, s[1].l)), x1 = int(std::ceil(std::max(s[0].r, s[1].r)));
        int in0 = int(std::ceil(std::max(s[0].l, s[1].l))), in1 = int(std::min(s[0].r, s[1].r));
        if (in1 < in0) in0 = in1 = x1;
        uint16_t *row = buf + (y - top) * SCREEN_W;
        auto edge = [&](int p, int q) {
            for (int x = p; x < q; x++) row[x] = mix(row[x], col, int(alpha * 16 * (cover(s[0].l, s[0].r, x) + cover(s[1].l, s[1].r, x)) + .5f));
        };
        edge(x0, std::min(in0, x1));
        if (alpha >= 1) std::fill(row + in0, row + std::max(in0, in1), col);
        else for (int x = in0; x < in1; x++) row[x] = mix(row[x], col, int(alpha * 32));
        edge(std::max(in1, in0), x1);
    }
}

inline void oval(float cx, float cy, float rx, float ry, Color c, float alpha = 1, Cut cut = {}) {
    if (rx < .5f || ry < .5f) return;
    shape(cy - ry, cy + ry, c, [=](float y) {
        float k = 1 - (y - cy) * (y - cy) / (ry * ry);
        if (k <= 0) return Span{};
        float w = rx * std::sqrt(k);
        return Span{cx - w, cx + w};
    }, alpha, cut);
}

// Part of a ring, clockwise from the top. r: outer radius, part: 0 .. 1. Belongs to the screen, like text.
inline void ring(float cx, float cy, float r, float thick, float part, Color c, float alpha = 1) {
    if (part <= 0) return;
    const float in = r - thick, a = std::min(part, 1.f) * 2 * PI, ex = std::sin(a), ey = -std::cos(a);
    const int x0 = std::max(0, int(cx - r - 1)), x1 = std::min(SCREEN_W - 1, int(cx + r + 1));
    for (int y = std::max(top, int(cy - r - 1)); y <= std::min(top + rows - 1, int(cy + r + 1)); y++)
        for (int x = x0; x <= x1; x++) {
            const float dx = x + .5f - cx, dy = y + .5f - cy, d2 = dx * dx + dy * dy;
            if (d2 > (r + 1) * (r + 1) || d2 < (in - 1) * (in - 1)) continue;
            const bool right = dx >= 0, before = dx * ey - dy * ex >= 0;
            if (part < 1 && !(part <= .5f ? right && before : right || before)) continue;
            const float d = std::sqrt(d2), k = std::clamp(std::min(r + .5f - d, d - in + .5f), 0.f, 1.f);
            uint16_t &q = buf[(y - top) * SCREEN_W + x];
            q = mix(q, c, int(k * alpha * 32));
        }
}

struct P { float x, y; };
template <int N> Span polySpan(const P (&p)[N], float y) {
    Span s{1e9f, -1e9f};
    for (int i = 0; i < N; i++) {
        P a = p[i], b = p[(i + 1) % N];
        if ((a.y <= y) == (b.y <= y)) continue;
        float x = a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y);
        s.l = std::min(s.l, x); s.r = std::max(s.r, x);
    }
    return s;
}
inline void tri(P a, P b, P c, Color col, float alpha = 1, Cut cut = {}) {
    P p[3] = {a, b, c};
    shape(std::min({a.y, b.y, c.y}), std::max({a.y, b.y, c.y}), col, [&](float y) { return polySpan(p, y); }, alpha, cut);
}
inline void line(P a, P b, float r, Color col) {     // round ends
    float dx = b.x - a.x, dy = b.y - a.y, n = std::sqrt(dx * dx + dy * dy) + 1e-4f;
    float nx = -dy / n * r, ny = dx / n * r;
    P q[4] = {{a.x + nx, a.y + ny}, {b.x + nx, b.y + ny}, {b.x - nx, b.y - ny}, {a.x - nx, a.y - ny}};
    shape(std::min(a.y, b.y) - r, std::max(a.y, b.y) + r, col, [&](float y) {
        Span s = polySpan(q, y);
        for (P c : {a, b}) {
            float k = r * r - (y - c.y) * (y - c.y);
            if (k > 0) { k = std::sqrt(k); s.l = std::min(s.l, c.x - k); s.r = std::max(s.r, c.x + k); }
        }
        return s;
    });
}
inline void curve(P a, P m, P b, float r, Color col) {   // bends towards m
    P last = a;
    for (int i = 1; i <= 8; i++) {
        float u = i / 8.f, v = 1 - u;
        P p{v * v * a.x + 2 * u * v * m.x + u * u * b.x, v * v * a.y + 2 * u * v * m.y + u * u * b.y};
        line(last, p, r, col);
        last = p;
    }
}
inline void heart(float x, float y, float s, Color c, float alpha = 1) {
    // One span per row would leave the notch out, so: two round tops cut at the middle, and a point.
    shape(y - s, y + s, c, [=](float yy) {
        float v = (yy - y) / s, w = v < -.45f ? std::sqrt(std::max(0.f, .3025f - (v + .45f) * (v + .45f))) : .55f;
        if (v < -.45f) return w > 0 ? Span{x - s * (.5f + w), x - s * std::max(0.f, .5f - w)} : Span{};
        float half = v < 0 ? 1.05f : 1.05f * (1 - v * v * .45f - v * .55f);
        return Span{x - s * half, x + s * half};
    }, alpha);
    shape(y - s, y - .45f * s, c, [=](float yy) {
        float v = (yy - y) / s, k = .3025f - (v + .45f) * (v + .45f);
        if (k <= 0) return Span{};
        float w = std::sqrt(k);
        return Span{x + s * std::max(0.f, .5f - w), x + s * (.5f + w)};
    }, alpha);
}

constexpr Color WHITE = 0xFFFF, GOLD = rgb(255, 214, 92);

// Sky colours, top to bottom, mixed so finely that no bands show.
struct Tone { float r, g, b; };
inline Tone blend(Tone a, Tone b, float u) { return {a.r + (b.r - a.r) * u, a.g + (b.g - a.g) * u, a.b + (b.b - a.b) * u}; }
inline Color solid(Tone t) { return rgb(int(t.r), int(t.g), int(t.b)); }
inline void gradient(Tone a, Tone b) {
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (int i = 0; i < rows; i++) {
        Tone t = blend(a, b, float(top + i) / SCREEN_H);
        Color four[4];
        for (int k = 0; k < 4; k++) {
            float d = bayer[(top + i) & 3][k] / 16.f;
            four[k] = rgb(std::min(255, int(t.r + d * 8)), std::min(255, int(t.g + d * 4)), std::min(255, int(t.b + d * 8)));
        }
        uint16_t *row = buf + i * SCREEN_W;
        for (int x = 0; x < SCREEN_W; x++) row[x] = four[x & 3];
    }
}

// Text ignores ox, oy and sc: it belongs to the screen, not to the scene.
inline int textWidth(const Font &f, const char *s, int n = 999, int gap = 0) {
    int w = 0;
    for (; *s && n--; s++) if (*s >= ' ' && *s <= '~') w += f.glyphs[*s - ' '].advance + gap;
    return w;
}
inline void text(const Font &f, int x, int y, const char *s, Color c, float alpha = 1, int n = 999, int gap = 0) {
    for (; *s && n--; s++) {
        if (*s < ' ' || *s > '~') continue;
        const Glyph &g = f.glyphs[*s - ' '];
        for (int j = std::max(0, top - y - g.up); j < g.h && y + g.up + j < top + rows; j++)
            for (int i = 0; i < g.w; i++) {
                int at = j * g.w + i, v = f.bits[g.at + at / 2] >> (at & 1) * 4 & 15, px = x + i;
                if (v && px >= 0 && px < SCREEN_W) {
                    uint16_t &d = buf[(y + g.up + j - top) * SCREEN_W + px];
                    d = mix(d, c, int(v * 32 / 15 * alpha));
                }
            }
        x += g.advance + gap;
    }
}
inline void textMid(const Font &f, int cx, int y, const char *s, Color c, float alpha = 1, int n = 999, int gap = 0) {
    text(f, cx - textWidth(f, s, n, gap) / 2, y, s, c, alpha, n, gap);
}
// How many characters fit on one row, broken between words. 0 at the end.
inline int wrap(const Font &f, const char *s, int width) {
    int fits = 0;
    for (int e = 0; s[e]; e++) {
        while (s[e] && s[e] != ' ') e++;
        if (fits && textWidth(f, s, e) > width) break;
        fits = e;
        if (!s[e]) break;
    }
    return fits;
}
inline void toLcd() { for (int i = 0; i < SCREEN_W * rows; i++) buf[i] = __builtin_bswap16(buf[i]); }
