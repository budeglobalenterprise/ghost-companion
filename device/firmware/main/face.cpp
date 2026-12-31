#include "draw.h"
#include <cstdio>

namespace {
constexpr Color TONGUE = rgb(255, 130, 155), PINK = rgb(255, 150, 185), RED = rgb(255, 104, 132), INK = rgb(24, 26, 62), BODY = rgb(236, 246, 255);

void eye(const FaceState &s, float cx, float cy, int side) {   // side: -1 left, +1 right
    float rx = 17, ry = 25;
    if (s.blink > .85f) { curve({cx - rx, cy + 2}, {cx, cy + 12}, {cx + rx, cy + 2}, 3, INK); return; }
    if (s.mood == LOVE) { heart(cx, cy, rx * (1.05f + .05f * std::sin(s.t * 3)), RED); return; }
    if (s.mood == LAUGH) { curve({cx - rx, cy + 6}, {cx, cy - ry * 1.1f}, {cx + rx, cy + 6}, 3.6f, INK); return; }
    if (s.mood == SURPRISED) { rx *= 1.08f; ry *= 1.1f; }

    // The eyelid is a slanted line. Everything above it stays skin.
    float lid = s.mood == CARE ? -.6f : -1.1f;               // -1 fully open .. 1 shut
    const float slant = (s.mood == CARE ? .3f * side : 0) * (1 - s.blink);
    lid += (1 - lid) * s.blink;
    const float ly = cy + lid * ry;
    const Cut cut{1, ly - slant * cx, slant};
    oval(cx, cy, rx + 2.5f, ry + 2.5f, INK, 1, cut);
    const float px = cx + s.lookX * rx * .32f, py = cy + s.lookY * ry * .28f , i = s.mood == SURPRISED ? .45f : s.mood == CALM ? .64f : .58f;
    const Color glow = rgb(90, 214, 240);
    oval(px, py, rx * i, ry * i, glow, .55f, cut);
    oval(px, py + 2, rx * i * .7f, ry * i * .7f, glow, .8f, cut);
    oval(px - rx * .28f, py - ry * .3f, rx * .26f, ry * .21f, WHITE, 1, cut);
    oval(px + rx * .25f, py + ry * .25f, rx * .13f, ry * .1f, WHITE, 1, cut);
    if (lid > -1) {                              // the edge of the lid
        const float u = std::clamp(lid, -.95f, .95f), w = rx * std::sqrt(1 - u * u) + 2;
        line({cx - w, ly - slant * w}, {cx + w, ly + slant * w}, 2.2f, INK);
    }
    if (s.mood == CARE) curve({cx - side * 13.f, cy - ry - 13}, {cx, cy - ry - 11}, {cx + side * 14.f, cy - ry - 3}, 2.2f, INK);
    if (s.mood == SURPRISED) curve({cx - 12, cy - ry - 13}, {cx, cy - ry - 19}, {cx + 12, cy - ry - 13}, 2.2f, INK);
}

void mouth(const FaceState &s, float cx, float cy) {
    constexpr float W = 20;
    const float o = s.mood == LAUGH ? std::max(s.mouth, .4f) : s.mouth;
    if (o < .1f) {
        if (s.mood == SURPRISED) oval(cx, cy + 1, 5, 6, INK);
        else { const float w = W * (s.mood == CARE ? .55f : s.mood == CALM ? .75f : .9f); curve({cx - w, cy - 2}, {cx, cy + (s.mood == CARE ? 7 : 12)}, {cx + w, cy - 2}, 2.6f, INK); }
        return;
    }
    const float rx = W * (.55f + .2f * o) * (s.mood == CARE ? .8f : 1), ry = 5 + (s.mood == CARE ? 9 : 13) * o;
    const Cut cut = s.mood == SURPRISED ? Cut{} : Cut{1, cy - ry * .4f, 0};
    oval(cx, cy, rx + 2.2f, ry + 2.2f, INK, 1, cut);
    oval(cx, cy, rx, ry, rgb(104, 32, 66), 1, cut);
    if (o > .2f) oval(cx, cy + ry * .55f, rx * .55f, ry * .4f, TONGUE);
}

void ghost(const FaceState &s) {
    const Color shade = rgb(168, 196, 236);
    const float f = std::sin(s.t * 1.1f) * 5;
    oy += f * sc;
    for (int i = 3; i > 0; i--) oval(160, 122, 94 + i * 12, 104 + i * 11, rgb(110, 170, 255), .07f + .03f * std::sin(s.t * .8f));   // glow

    const float up = s.mood == LAUGH ? -30 : s.mood == SURPRISED ? -14 : 0;                          // arms
    for (int side : {-1, 1}) {
        const float w = std::sin(s.t * 1.8f + side) * (4 + 4 * s.mouth), x = 160 + side * 88;
        line({x, 150}, {x + side * 26.f, 150 + up + w}, 15, shade); line({x, 147}, {x + side * 25.f, 147 + up + w}, 13.5f, BODY);
    }
    const auto torso = [&](float g, Color c) {
        shape(20 - g, 200, c, [=](float y) {
            float w = 84 + g;
            if (y < 108) { const float k = 1 - (y - 108) * (y - 108) / ((88 + g) * (88 + g)); if (k <= 0) return Span{}; w *= std::sqrt(k); }
            else w += (y - 108) * .06f;
            return Span{160 - w, 160 + w};
        });
        for (int i = 0; i < 5; i++) oval(160 + (i - 2) * 35.8f, 199, 18.2f + g * .5f, 17 + g + std::sin(s.t * 1.6f + i * 1.6f) * 6, c);
    };
    torso(3, shade); torso(0, BODY);
    oval(126, 58, 20, 11, WHITE, .8f);                                                               // shine
    eye(s, 124, 104, -1); eye(s, 196, 104, 1);
    const float blush = s.mood == LOVE ? .8f : .5f;
    oval(98, 138, 13, 7, PINK, blush); oval(222, 138, 13, 7, PINK, blush);
    mouth(s, 160, 149);
    oy -= f * sc;
}

// ------------------------------------------------------------------ the film
constexpr int BAR_TOP = 14, BAR_BOTTOM = 198;      // the picture is in between, the words below it

struct Sky { Tone top, bottom, hill; };
const Sky SKIES[MOOD_COUNT] = {
    {{16, 22, 62}, {92, 124, 176}, {18, 30, 62}},       // happy
    {{8, 14, 44}, {58, 98, 150}, {10, 20, 46}},         // calm
    {{22, 24, 58}, {104, 104, 158}, {26, 28, 58}},      // care
    {{20, 34, 78}, {120, 164, 204}, {22, 38, 72}},      // surprised
    {{46, 24, 72}, {216, 132, 164}, {58, 30, 74}},      // love
    {{34, 30, 84}, {222, 160, 142}, {44, 34, 80}},      // laugh
};
struct Shot { float zoom, x, y; };
const Shot SHOTS[] = {{.80f, 0, 0}, {.86f, -18, 0}, {.90f, 0, 2}, {.78f, 22, 2}, {.84f, 16, 0}};

void hills(Color c, float base, float height, float slide, float far) {
    for (int x = 0; x < SCREEN_W; x++) {
        const float u = x + slide, y = base - height * (std::sin(u * .021f + far) + .5f * std::sin(u * .047f + far * 2) + .6f * std::sin(u * .013f));
        for (int row = std::max(top, int(y)); row < top + rows; row++) buf[(row - top) * SCREEN_W + x] = c;
    }
}

void scenery(const FaceState &s) {
    Tone a{}, b{}, h{};
    const auto more = [](Tone &t, const Tone &by, float g) { t = {t.r + by.r * g, t.g + by.g * g, t.b + by.b * g}; };
    for (int i = 0; i < MOOD_COUNT; i++) { more(a, SKIES[i].top, s.grade[i]); more(b, SKIES[i].bottom, s.grade[i]); more(h, SKIES[i].hill, s.grade[i]); }
    if (s.sleep > 0) { const float z = .6f * s.sleep; a = blend(a, {2, 2, 12}, z); b = blend(b, {10, 10, 34}, z); h = blend(h, {4, 4, 14}, z); }
    gradient(a, b);
    ox = oy = 0; sc = 1;
    const float px = s.tiltX * 10 + s.camX * .4f, py = s.tiltY * 5;
    for (int i = 0; i < 26; i++) {                                  // stars, the far ones move less
        const float tw = .5f + .5f * std::sin(s.t * (.5f + i % 4 * .3f) + i * 2.1f), r = .7f + tw * (i % 5 ? .8f : 1.5f);
        oval((i * 83 + 17) % SCREEN_W + px * .3f, 16 + (i * 47) % 110 + py * .3f, r, r, i % 3 ? WHITE : rgb(255, 226, 170), .3f + .45f * tw);
    }
    const float mx = 258 + px * .5f, my = 54 + py * .5f;            // moon
    const Color moon = rgb(255, 244, 214), dent = solid(blend(a, b, .3f));
    for (int i = 3; i > 0; i--) oval(mx, my, 25 + i * 11, 25 + i * 11, moon, .08f);
    oval(mx, my, 25, 25, moon);
    oval(mx - 8, my - 5, 5, 4, dent, .16f); oval(mx + 7, my + 7, 7, 5, dent, .16f);
    for (int i = 0; i < 4; i++) {                                   // clouds
        const float x = std::fmod(i * 131 + s.t * (2 + i) + px, 440.f) - 60, y = 74 + (i * 37) % 60 + py;
        const Color c = solid(blend(b, {235, 240, 255}, .35f));
        oval(x, y, 44, 8, c, .2f); oval(x + 16, y - 7, 24, 9, c, .2f);
    }
    hills(solid(blend(h, b, .45f)), 158 + py, 9, px * 1.2f + 40, 1);
    hills(solid(h), 180 + py * 1.6f, 6, px * 2.4f, 3);
}

void air(const FaceState &s) {                                      // in front of the ghost: fireflies or hearts, and mist
    ox = oy = 0; sc = 1;
    for (int i = 0; i < 8; i++) {
        const float u = std::fmod(s.t * .06f + i * .373f, 1.f), a = std::min(1.f, 4 * std::min(u, 1 - u));
        const float x = std::fmod(i * 71 + 24 * std::sin(s.t * .4f + i) + s.tiltX * 26 + 640, 320.f), y = 196 - 165 * u;
        if (s.mood == LOVE) heart(x, y, 4 + i % 3 * 2, rgb(255, 180, 205), a * .7f);
        else { const float g = a * (.5f + .4f * std::sin(s.t * 1.5f + i * 2)); oval(x, y, 5, 5, rgb(255, 232, 150), g * .25f); oval(x, y, 1.8f, 1.8f, rgb(255, 240, 180), g); }
    }
    for (int i = 0; i < 4; i++) oval(std::fmod(i * 140 + s.t * (5 + i * 2) + s.tiltX * 30 + 640, 520.f) - 100, 190 + i % 2 * 8, 90, 13, rgb(190, 210, 245), .15f);
}

// The words on screen now: a long line is shown two rows at a time, in step with the voice.
void subtitles(const FaceState &s) {
    struct Line { int from, n; } lines[16];
    int count = 0;
    for (int at = 0; s.sub[at] && count < 16;) {
        const int fits = wrap(SMALL, s.sub + at, 300);
        lines[count++] = {at, fits};
        at += fits;
        while (s.sub[at] == ' ') at++;
    }
    const float said = s.subAt * strlen(s.sub);
    int page = 0;
    while (page + 2 < count && said >= lines[page + 2].from) page += 2;
    const int shown = std::min(2, count - page);
    for (int i = 0; i < shown; i++) textMid(SMALL, 160, (shown == 1 ? 209 : 201) + i * 18, s.sub + lines[page + i].from, s.hers ? rgb(150, 245, 205) : rgb(214, 230, 255), 1, lines[page + i].n);
}

void below(const FaceState &s) {
    if (top + rows <= BAR_BOTTOM) return;
    if (s.sub && *s.sub) { subtitles(s); return; }
    if (s.talk) {
        textMid(SMALL, 160, 210, s.talk == 1 ? "I am listening" : "Let me think", rgb(150, 245, 205));
        for (int i = 0; i < 5; i++) for (int side : {-1, 1}) {      // bars that follow her voice, or a slow wave
            const float b = s.talk == 1 ? 2 + std::max(s.mic, 0.f) * 11 * (.6f + .4f * std::sin(s.t * 9 + i * 1.9f)) : 3 + 2 * std::sin(s.t * 4 - i * .9f), x = 160 + side * (86.f + i * 9);
            line({x, 219 - b}, {x, 219 + b}, 2.4f, rgb(130, 235, 195));
        }
        return;
    }
    if (s.left && s.right) {
        for (int side : {0, 1}) {
            const float x0 = side ? 166 : 8;
            line({x0 + 17, 219}, {x0 + 129, 219}, 17, side ? rgb(44, 62, 104) : rgb(150, 205, 255));
            textMid(SMALL, int(x0) + 73, 210, side ? s.right : s.left, side ? WHITE : rgb(16, 28, 56));
        }
        return;
    }
    if (s.focus >= 0) {
        char t[32];
        snprintf(t, sizeof t, "%d:%02d left", s.focusLeft / 60, s.focusLeft % 60);
        text(SMALL, 56, 210, t, rgb(130, 215, 185));
        snprintf(t, sizeof t, s.drifts ? "Drifted %d" : "Drifted", s.drifts);
        line({DRIFT_X + 21, 219}, {297, 219}, 15, rgb(34, 48, 80));
        textMid(SMALL, (DRIFT_X + 6 + 312) / 2, 210, t, rgb(190, 206, 232));
    } else if (s.minute >= 0) {
        char t[8];
        snprintf(t, sizeof t, "%d:%02d", s.minute / 60 % 24, s.minute % 60);
        const bool next = s.upcoming[0] && textWidth(SMALL, s.upcoming) <= 148;
        textMid(SMALL, next ? 76 : 160, 210, t, rgb(155, 174, 205));
        if (next) textMid(SMALL, 184, 210, s.upcoming, rgb(130, 215, 185));
    }
    if (s.mic >= 0 && s.focus < 0) for (int i = 0; i < 5; i++) {                   // "I am listening" bars
        const float b = 2 + s.mic * 12 * (.6f + .4f * std::sin(s.t * 9 + i * 1.9f));
        line({292.f + (i - 2) * 9, 219 - b}, {292.f + (i - 2) * 9, 219 + b}, 2.6f, rgb(130, 235, 195));
    }
    const Color g = rgb(120, 134, 170);                             // way to the pages
    for (int i = 0; i < 3; i++) line({14, 212.f + i * 7}, {32, 212.f + i * 7}, 1.4f, g);
}

void frame(const FaceState &s) {                                    // black bars, dark corners, iris
    for (int i = 0; i < rows; i++) {
        const int y = top + i;
        uint16_t *row = buf + i * SCREEN_W;
        if (y < BAR_TOP || y >= BAR_BOTTOM) { std::fill(row, row + SCREEN_W, Color(0)); continue; }
        const float v = std::fabs(y - 106.f) / 92;
        const int wide = 14 + int(24 * v * v);
        for (int x = 0; x < wide; x++) {
            const int a = 13 * (wide - x) / wide;
            row[x] = mix(row[x], 0, a); row[SCREEN_W - 1 - x] = mix(row[SCREEN_W - 1 - x], 0, a);
        }
        if (s.iris < 1) {
            const float r = s.iris * s.iris * 200, k = r * r - (y - 106.f) * (y - 106.f);
            const int w = k > 0 ? int(std::sqrt(k)) : 0;
            if (w < 160) { std::fill(row, row + 160 - w, Color(0)); std::fill(row + 160 + w, row + SCREEN_W, Color(0)); }
        }
    }
}

// Who to call. Large, plain, and nothing else on the screen.
void helpCard() {
    gradient({22, 34, 70}, {8, 14, 36});
    textMid(SMALL, 160, 14, "You matter. Please call someone now.", rgb(214, 230, 255));
    textMid(SMALL, 160, 50, "Tele MANAS, free, day and night", rgb(176, 196, 226));
    textMid(BIG, 160, 70, "14416", WHITE, 1, 999, 3);
    textMid(SMALL, 160, 116, "In danger now: emergency", rgb(176, 196, 226));
    textMid(BIG, 160, 136, "112", WHITE, 1, 999, 3);
    textMid(SMALL, 160, 176, "Or call someone you trust.", rgb(176, 196, 226));
    line({110, 219}, {210, 219}, 15, rgb(44, 62, 104));
    textMid(SMALL, 160, 210, "Close", WHITE);
}
}  // namespace

void direct(FaceState &s, float dt, int shot) {
    for (int i = 0; i < MOOD_COUNT; i++) s.grade[i] += ((i == s.mood) - s.grade[i]) * std::min(1.f, dt * 1.5f);
    float sum = 0;
    for (float g : s.grade) sum += g;
    if (sum < .5f) for (int i = 0; i < MOOD_COUNT; i++) s.grade[i] = i == s.mood;     // first picture
    Shot to = SHOTS[unsigned(shot) % std::size(SHOTS)];
    if (s.mood == LOVE || s.mood == CARE) to = {.92f, to.x * .3f, 2};                 // a little closer
    if (s.focus >= 0) to = {.60f, 0, 0};
    if (s.breath >= 0) to = {.68f, 0, 0};
    s.shot = shot;
    const float k = std::min(1.f, dt * 1.2f);                                         // the camera only ever glides
    s.zoom += (to.zoom - s.zoom) * k;
    s.camX += (to.x - s.camX) * k;
    s.camY += (to.y - s.camY) * k;
}

void drawFace(const FaceState &s, uint16_t *px, int y0, int h) {
    buf = px; top = y0; rows = h; ox = oy = 0; sc = 1;
    if (s.card) { helpCard(); toLcd(); return; }
    if (s.iris <= 0 || y0 + h <= BAR_TOP || y0 >= BAR_BOTTOM) std::fill(px, px + SCREEN_W * h, Color(0));
    else {
        scenery(s);
        const float in = s.breath < 0 ? 0 : s.breath * s.breath * (3 - 2 * s.breath);
        if (s.breath >= 0) for (int i = 3; i > 0; i--) oval(160, 106, 62 + 46 * in + i * 9, 62 + 46 * in + i * 9, rgb(150, 215, 255), .12f);
        if (s.focus >= 0 && s.breath < 0) {
            ring(160, 106, 88, 5, 1, WHITE, .16f);
            ring(160, 106, 88, 5, s.focus, rgb(130, 215, 185));
        }
        sc = s.zoom * (1 + .3f * in);
        ox = 160 + s.camX + s.hop * 4 * std::sin(s.t * 14) - s.tiltX * 5 - 160 * sc;
        oy = 108 + s.camY - 3 * s.hop - 118 * sc;
        ghost(s);
        air(s);
        frame(s);
    }
    ox = oy = 0; sc = 1;
    if (s.sleep > .5f && s.iris >= 1) for (int i = 0; i < 3; i++) {  // z z z
        const float u = std::fmod(s.t * .16f + i / 3.f, 1.f);
        text(u > .45f ? BIG : SMALL, 214 + int(34 * u + 7 * std::sin(u * 7)), 92 - int(72 * u), "z", WHITE, (s.sleep - .5f) * 2 * std::min(1.f, 4 * std::min(u, 1 - u)));
    }
    below(s);
    if (s.volume >= 0) {
        line({14, 40}, {14, 180}, 5, rgb(44, 62, 104));
        if (s.volume) line({14, 180 - 1.4f * s.volume}, {14, 180}, 5, rgb(150, 205, 255));
    }
    toLcd();
}
