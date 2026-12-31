// Draws the ghost and the pages with the same code the box runs, as one picture (any C++17 compiler):
//   g++ -O2 -std=c++17 -I../firmware/main preview.cpp ../firmware/main/face.cpp ../firmware/main/menu.cpp -o preview && ./preview faces.ppm
#include "face.h"
#include "settings.h"
#include <cstdio>
#include <vector>
int main(int argc, char **argv) {
    const int cols = 4, H = 40;
    std::vector<FaceState> all;
    const char *subs[] = {"Hello, you. I am glad you are here.", "You do not have to fix the whole day. Just the next ten minutes.", "I am here. Take all the time you need."};
    for (int m = 0; m < MOOD_COUNT; m++) {
        FaceState s; s.mood = Mood(m); s.t = 1.3f + m; s.lookX = m % 3 - 1; s.mouth = m % 2 ? 0 : .6f; s.sub = subs[m % 3]; s.iris = 1;
        direct(s, 10, m);
        all.push_back(s);
    }
    const auto more = [&](auto change) { FaceState s; s.t = 5; s.iris = 1; change(s); direct(s, 10, 0); all.push_back(s); };
    more([](FaceState &s) { s.left = "Done"; s.right = "Later"; });
    more([](FaceState &s) {
        s.mic = .8f; s.minute = 16 * 60 + 5;
        snprintf(s.upcoming, sizeof s.upcoming, "walk 17:30");
    });
    more([](FaceState &s) { s.breath = 0; s.sub = "Breathe out."; s.blink = 1; });
    more([](FaceState &s) { s.breath = 1; s.sub = "Breathe in."; s.blink = 1; });
    more([](FaceState &s) { s.sleep = 1; s.blink = 1; s.minute = 23 * 60; });
    more([](FaceState &s) { s.card = true; });
    more([](FaceState &s) { s.focus = .72f; s.focusLeft = 18 * 60 + 4; s.drifts = 2; s.minute = 600; });
    more([](FaceState &s) { s.talk = 1; s.mic = .7f; s.mood = HAPPY; });
    more([](FaceState &s) { s.talk = 2; });
    const struct { Tab tab; int state; } views[] = {{ROOM, 0}, {ROOM, 7}, {ROOM, 8}, {CHAT, 0}, {CHAT, 9}, {HOME, 0}, {FOCUS, 0}, {FOCUS, 1}, {ENERGY, 0}, {ENERGY, 2}, {MENTOR, 0}, {PROGRESS, 0}, {MY_DAY, 0}, {TALK, 0},
                                                    {SETTINGS, 0}, {SETTINGS, 3}, {HOME, 4}, {MENTOR, 5}, {MY_DAY, 6}, {HOME, 6}, {CONTEST, 0}, {DEBUG_STEPS, 0}, {ROOM_INFO, 0},
                                                    {DEBUG_STEPS, 1}, {DEBUG_STEPS, 2}, {DEBUG_STEPS, 3}, {DEBUG_STEPS, 4}};
    const int pages = std::size(views), n = all.size() + pages, rowsN = (n + cols - 1) / cols;
    std::vector<uint8_t> out(cols * SCREEN_W * rowsN * SCREEN_H * 3);
    std::vector<uint16_t> strip(SCREEN_W * H);
    Pages p;
    p.day.align({"water", "medicine", "meal", "walk", "call", "work", "tidy", "sleep"});
    p.clock = {true, FIRST_DAY, 10 * 60 + 24};
    p.day.startRoutineIfNew();
    p.day.setTime(0, 60, p.clock); p.day.setTime(1, 9 * 60, p.clock); p.day.setTime(2, 13 * 60, p.clock); p.day.tick(1, true, p.clock); for (int i = 0; i < 3; i++) p.day.tick(0, true, p.clock);
    p.habits.roll(p.clock.day - 6);
    const int past[] = {25, 50, 0, 75, 40, 60, 25};
    for (int i = 0; i < 7; i++) p.habits.add(past[i], p.clock.day - 6 + i);
    p.habits.drift();
    for (int k = 0; k < n; k++) {
        const int page = k - int(all.size());
        if (page >= 0) {
            const int state = views[page].state;
            menuOpen(views[page].tab);
            if (views[page].tab == DEBUG_STEPS) {
                for (int press = 0; press < state; ++press) menuTouch(p, 264, 207, true);
            }
            p.focusLeft = state == 1 ? 18 * 60 + 4 : 0; p.focusLength = 25;
            if (state == 2) { p.habits.energy = 1; p.habits.energyDay = p.clock.day; }
            if (state == 3) menuTouch(p, 200, 15, true);
            p.habits.theme = views[page].tab == DEBUG_STEPS ? 0 : state == 4 ? 1 : state == 5 ? 2 : 0;
            p.clock.set = state != 6;
            p.room = {}; p.room.plug = 1; p.room.fan = 1; p.room.speed = 2; p.t = 2.2f;
            if (state == 7) { p.room.apply(Thing::COLOUR, 2); p.room.linked = 1; }
            if (state == 8) p.room.scene(3);
            p.link = 2; p.last = {};
            if (state == 9) {
                snprintf(p.last.heard, sizeof p.last.heard, "%s", "How do I start when the task feels too big?");
                snprintf(p.last.reply, sizeof p.last.reply, "%s", "Cut it until the first piece takes ten minutes. What is the smallest thing you could finish before lunch? Write that down and start there.");
            }
        }
        for (int y0 = 0; y0 < SCREEN_H; y0 += H) {
            if (page < 0) drawFace(all[k], strip.data(), y0, H); else drawMenu(p, strip.data(), y0, H);
            for (int i = 0; i < SCREEN_W * H; i++) {
                const uint16_t c = __builtin_bswap16(strip[i]);
                const int x = k % cols * SCREEN_W + i % SCREEN_W, y = k / cols * SCREEN_H + y0 + i / SCREEN_W;
                uint8_t *q = &out[(y * cols * SCREEN_W + x) * 3];
                q[0] = (c >> 11) * 255 / 31; q[1] = (c >> 5 & 63) * 255 / 63; q[2] = (c & 31) * 255 / 31;
            }
        }
    }
    FILE *f = fopen(argc > 1 ? argv[1] : "faces.ppm", "wb");
    if (!f) return 1;
    fprintf(f, "P6 %d %d 255\n", cols * SCREEN_W, rowsN * SCREEN_H);
    fwrite(out.data(), 1, out.size(), f);
    fclose(f);
}
