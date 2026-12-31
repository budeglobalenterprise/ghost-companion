// The pages: Home, and what it leads to. Runs on a PC too, see test/.
#include "settings.h"
#include "draw.h"
#include <atomic>
#include <cstdio>
#include <cstring>

namespace {
struct Theme { Tone top, bottom; Color card, label, accent; };
const Theme THEMES[] = {
    {{28, 28, 54}, {12, 14, 29}, rgb(46, 46, 77), rgb(191, 192, 219), rgb(192, 174, 255)},    // night
    {{18, 44, 44}, {7, 18, 22}, rgb(32, 66, 64), rgb(160, 196, 186), rgb(150, 224, 190)},      // sage
    {{46, 32, 60}, {18, 12, 30}, rgb(68, 50, 88), rgb(200, 180, 212), rgb(228, 186, 240)},     // dusk
};
constexpr Color DARK = rgb(16, 28, 56), GREEN = rgb(120, 220, 170), ROSE = rgb(176, 78, 96);
Color PILL = THEMES[0].card, LABEL = THEMES[0].label, SOFT = THEMES[0].accent;      // of the theme; only the screen task uses them

struct Button { const char *label, *say; };
const Button TALKS[] = {                            // three in a row
    {"Lonely", "say.lonely"}, {"Sad", "say.sad"}, {"Anxious", "say.anxious"},
    {"Stressed", "say.stressed"}, {"Angry", "say.angry"}, {"Tired", "say.tired"},
    {"Can't sleep", "say.nosleep"}, {"Can't focus", "say.nofocus"}, {"Too much", "say.much"},
    {"Decide", "say.decide"}, {"Mistake", "say.mistake"}, {"A problem", "say.problem"},
    {"Breathe", "say.breathe"}, {"Focus", "say.focus"}, {"Need help", "say.crisis"},
};
const Button HELPS[] = {{"I'm stuck", "say.nofocus"}, {"Decide", "say.decide"}, {"Too much", "say.much"}};     // on the Mentor page

struct Row { const char *label; uint8_t &(*value)(Pages &); std::initializer_list<const char *> options; int low; };   // no options: a slider
const Row ROWS[] = {                                // four on a page
    {"Check-ins", [](Pages &p) -> uint8_t & { return p.s.checkins; }, {"Off", "Rare", "Some", "Often"}, 0},
    {"Water and stretch", [](Pages &p) -> uint8_t & { return p.s.nudges; }, {"Off", "2 hours", "1 hour"}, 0},
    {"Answers to", [](Pages &p) -> uint8_t & { return p.s.voice; }, {"Free talk", "Phrases only"}, 0},
    {"Focus goal, minutes a day", [](Pages &p) -> uint8_t & { return p.habits.goal; }, {"25", "50", "100", "150"}, 0},
    {"Sound", [](Pages &p) -> uint8_t & { return p.s.film; }, {"All", "No tune", "Plain"}, 0},
    {"Volume", [](Pages &p) -> uint8_t & { return p.s.volume; }, {}, 0},
    {"Screen", [](Pages &p) -> uint8_t & { return p.s.light; }, {}, 10},
    {"Colours", [](Pages &p) -> uint8_t & { return p.habits.theme; }, {"Night", "Sage", "Dusk"}, 0},
};
constexpr int TOP = 40, STEP = 40, ROW = 49, LEFT = 10, RIGHT = 310, SHOWN = 4;      // SHOWN: tasks, or settings, on a page
constexpr int MINUS = 156, TIME = 196, PLUS = 278;                                  // where these start in My day
struct Tile { const char *label; Tab tab; };
const Tile TILES[] = {{"Chat", CHAT}, {"Room", ROOM}, {"Focus", FOCUS}, {"Check in", ENERGY}, {"Mentor", MENTOR}, {"Progress", PROGRESS}, {"My day", MY_DAY}, {"Support", TALK}};
std::atomic<int> tab{HOME}, page{0}, lesson{0};     // the finger turns them, the screen task draws them
int dragging = -1, held = 0, step = 0;
const char *says = "";

void pill(float x0, float x1, float cy, float r, Color c) { line({x0 + r, cy}, {x1 - r, cy}, r, c); }
void card(float x0, float y0, float x1, float y1, Color c, float r = 12) {
    shape(y0, y1, c, [=](float y) {
        const float d = std::max({y0 + r - y, y - (y1 - r), 0.f}), in = r - std::sqrt(std::max(0.f, r * r - d * d));
        return Span{x0 + in, x1 - in};
    });
}
void button(float x0, float x1, int y, const char *label, bool on, Color c) {
    pill(x0, x1, y + 16, 14, on ? SOFT : c);
    textMid(SMALL, int(x0 + x1) / 2, y + 7, label, on ? DARK : WHITE);
}
void button(float x0, float x1, int y, const char *label, bool on = false) { button(x0, x1, y, label, on, PILL); }
struct Prompt { const char *ask, *hint; };
constexpr Prompt prompts[] = {
    {"What did you expect?", "Pick one tiny test case."},
    {"What did you get?", "Name the first difference."},
    {"What changed?", "Check one line at a time."},
    {"Try one small change.", "Run the same test again."},
    {"That was progress.", "Leave a note for tomorrow."}
};
constexpr int lastPrompt = int(std::size(prompts)) - 1;

// A strip-friendly skyline and tiny companion. No bitmap or second framebuffer.
void nightBanner(bool done) {
    if (top >= 100 || top + rows <= 40) return;
    const Color sky = mix(PILL, SOFT, 5), mint = rgb(134, 242, 204);
    card(8, 40, 312, 100, sky);
    oval(208, 58, 9, 9, rgb(255, 235, 186));
    oval(212, 55, 8, 8, sky);
    for (const P star : {P{181, 64}, P{197, 77}, P{231, 51}, P{286, 60}, P{299, 52}}) {
        line({star.x - 2, star.y}, {star.x + 2, star.y}, .65f, WHITE);
        line({star.x, star.y - 2}, {star.x, star.y + 2}, .65f, WHITE);
    }
    constexpr int heights[] = {7, 14, 10, 22, 18, 10, 6, 9, 8, 16, 21, 13};
    for (int j = 0; j < 12; ++j) {
        const float x = 168.f + 11 * j, y = 100.f - heights[j];
        card(x, y, x + 11, 100, j % 2 ? DARK : PILL, 0);
        for (int k = 0; y + k * 5 + 5 < 100; ++k)
            oval(x + (k % 2 ? 7 : 3), y + k * 5 + 4, 1.2f, 1.2f, k % 2 ? SOFT : GOLD);
    }
    oval(256, 71, 25, 25, SOFT, .19f);
    card(239, 54, 273, 89, WHITE, 16);
    for (int x : {245, 256, 267}) oval(x, 84, 6, 6, WHITE);
    for (int sign : {-1, 1}) {
        const float x = 256.f + sign * 7;
        if (done) heart(x, 71, 4, ROSE);
        else oval(x, 71, 2.4f, 4.2f, DARK);
        oval(x + sign * 3, 77, 3, 1.6f, rgb(255, 158, 190));
        const float ear = 256.f + sign * 17;
        card(ear - 3, 67, ear + 3, 79, mint, 3);
    }
    curve({253, 76}, {256, 80}, {259, 76}, 1, DARK);
}

void drawDebug(int i) {
    i = std::clamp(i, 0, lastPrompt);
    nightBanner(i == lastPrompt);
    constexpr const char *steps[] = {"1 / 5   Expect", "2 / 5   Observe", "3 / 5   Trace", "4 / 5   Try", "5 / 5   Reflect"};
    static_assert(std::size(steps) == std::size(prompts));
    text(SMALL, 22, 51, steps[i], WHITE);
    for (int j = 0; j <= lastPrompt; ++j) {
        const float x = 24.f + 28 * j;
        line({x, 82}, {x + 19, 82}, 2.5f, j <= i ? GREEN : DARK);
    }
    textMid(SMALL, 160, 120, prompts[i].ask, WHITE);
    textMid(SMALL, 160, 148, prompts[i].hint, LABEL);
    button(6, 96, 191, i ? "Back" : "Mentor", false);
    button(100, 214, 191, "Breathe", false, rgb(40,112,116));
    button(218, 314, 191, i==lastPrompt ? "Done" : "Next", true);
}

void drawReadings(const RoomReadings &r) {
    const char *labels[]={"Temperature", "Humidity", "Light", "Presence"};
    char values[4][20] = {"--", "--", "--", "--"};
    if (r.humidity >= 0) {
        snprintf(values[0],20,"%.1f C",r.tenthC/10.);
        snprintf(values[1],20,"%d %%",r.humidity);
    }
    if (r.lux >= 0) snprintf(values[2],20,"%d lx",r.lux);
    if (r.present >= 0) snprintf(values[3],20,"%s",r.present ? "Here" : "Away");
    for (int i=0; i<4; ++i) {
        int y=63+39*i;
        pill(8,312,y,17,DARK);
        text(SMALL,22,y-9,labels[i],LABEL);
        textMid(SMALL,247,y-9,values[i],values[i][1]=='-' ? LABEL : GREEN);
    }
    textMid(SMALL,160,208,"--  No reading",LABEL);
}

void plusMinus(int y) {
    for (int x : {MINUS + 18, PLUS + 18}) { oval(x, y + 18, 15, 15, PILL); line({x - 6.f, y + 18.f}, {x + 6.f, y + 18.f}, 1.5f, WHITE); }
    line({PLUS + 18.f, y + 12.f}, {PLUS + 18.f, y + 24.f}, 1.5f, WHITE);
}
void hhmm(char (&to)[8], int minute) { snprintf(to, sizeof to, "%02d:%02d", minute / 60 % 24, minute % 60); }

void drawHome(const Pages &p) {
    char t[40];
    const Habits &h = p.habits;
    hhmm(reinterpret_cast<char (&)[8]>(t), p.clock.minute);
    text(BIG, 14, 44, p.clock.set ? t : "--:--", WHITE);
    snprintf(t, sizeof t, p.focusLeft ? "Focus is running" : h.week[6] >= h.goalMinutes() ? "Goal reached. Well done." : "Focus %d of %d min", h.week[6], h.goalMinutes());
    text(SMALL, 14, 78, t, LABEL);
    int at;
    const int next = p.day.next(p.clock, at);
    if (next >= 0) snprintf(t, sizeof t, "Next: %.11s %02d:%02d", p.day.task[next].name, at / 60 % 24, at % 60);
    text(SMALL, 14, 97, next >= 0 ? t : "Nothing else planned", LABEL);
    ring(270, 80, 32, 7, 1, PILL);
    ring(270, 80, 32, 7, std::min(1.f, float(h.week[6]) / h.goalMinutes()), SOFT);
    snprintf(t, sizeof t, "%d", h.week[6]);
    textMid(SMALL, 270, 71, t, WHITE);
    textMid(SMALL, 160, 121, p.clock.minute % 2 ? "Build with Codex: GFG with OpenAI" : MOTTOS[p.clock.day % std::size(MOTTOS)], SOFT);
    for (int i = 0; i < int(std::size(TILES)); i++) {
        const int x = 5 + i % 4 * 78, y = 146 + i / 4 * 46;
        const bool mentor = TILES[i].tab == MENTOR;
        card(x, y, x + 74, y + 41, mentor ? SOFT : PILL);
        textMid(SMALL, x + 37, y + 12, TILES[i].label, mentor ? DARK : WHITE);
    }
}

void drawFocus(const Pages &p) {
    char t[40];
    const Habits &h = p.habits;
    const bool on = p.focusLeft > 0;
    ring(84, 118, 66, 9, 1, PILL);
    if (on) ring(84, 118, 66, 9, float(p.focusLeft) / std::max(1, p.focusLength * 60), SOFT);
    snprintf(t, sizeof t, on ? "%d:%02d" : "%d", on ? p.focusLeft / 60 : h.length, p.focusLeft % 60);
    textMid(BIG, 84, 97, t, WHITE);
    textMid(SMALL, 84, 129, on ? "left" : "minutes", LABEL);
    if (on) {
        text(SMALL, 172, 56, "One thing only.", WHITE);
        text(SMALL, 172, 76, "I am here.", LABEL);
        button(168, 312, 104, "I drifted");
        button(168, 312, 146, "End session");
    } else {
        for (int i = 0; i < 4; i++) {
            snprintf(t, sizeof t, "%d", LENGTHS[i]);
            button(168 + i % 2 * 74, 238 + i % 2 * 74, 52 + i / 2 * 40, t, h.length == LENGTHS[i]);
        }
        button(168, 312, 146, "Start", true);
    }
    snprintf(t, sizeof t, "%d min today, %d drift%s", h.week[6], h.drifts, h.drifts == 1 ? "" : "s");
    textMid(SMALL, 160, 208, t, LABEL);
}

void drawEnergy(const Pages &p) {
    const Habits &h = p.habits;
    const bool told = h.energyDay == p.clock.day;
    text(SMALL, 14, 50, "How is your energy right now?", WHITE);
    const char *const names[] = {"Low", "Okay", "Good"};
    for (int i = 0; i < 3; i++) button(8 + i * 103, 106 + i * 103, 76, names[i], told && h.energy == i);
    if (!told) { textMid(SMALL, 160, 140, "There is no wrong answer.", LABEL); return; }
    const char *const advice[3][2] = {{"Be gentle today. Pick one easy thing,", "or take a few slow breaths first."},
                                      {"A steady day. Choose one task", "and give it a normal session."},
                                      {"Use it well. Take the hard task now,", "while your head is clear."}};
    for (int i = 0; i < 2; i++) text(SMALL, 14, 126 + i * 20, advice[h.energy][i], LABEL);
    char t[24];
    snprintf(t, sizeof t, "Focus %d min", h.length);
    button(8, 157, 186, t, true);
    button(163, 312, 186, "Breathe");
}

const Lesson &today(const Pages &p) { return LESSONS[(p.clock.day + lesson) % std::size(LESSONS)]; }

void drawMentor(const Pages &p) {
    const Lesson &l = today(p);
    card(8, 44, 312, 158, PILL);
    text(SMALL, 22, 54, l.title, SOFT);
    int y = 76;
    for (int at = 0, n; (n = wrap(SMALL, l.body + at, 276)) > 0; y += 19) {
        text(SMALL, 22, y, l.body + at, WHITE, 1, n);
        for (at += n; l.body[at] == ' ';) at++;
    }
    button(8, 157, 164, "Another", true);
    button(163, 312, 164, "Cheer me up");
    for (int i = 0; i < 3; i++) button(8 + i * 103, 106 + i * 103, 202, HELPS[i].label);
}

void drawProgress(const Pages &p) {
    const Habits &h = p.habits;
    char t[24];
    int most = h.goalMinutes();
    for (int m : h.week) most = std::max(most, m);
    const float base = 150, tall = 84, goal = base - tall * h.goalMinutes() / most;
    for (int x = 14; x < 306; x += 10) line({float(x), goal}, {x + 4.f, goal}, .8f, LABEL);
    for (int i = 0; i < 7; i++) {
        const float x = 34 + i * 42;
        pill(x - 11, x + 11, base + 3, 2, PILL);
        if (h.week[i]) card(x - 11, std::min(base - 6, base - tall * h.week[i] / most), x + 11, base, i == 6 ? SOFT : LABEL, 5);
    }
    text(SMALL, 14, 160, "6 days ago", LABEL);
    text(SMALL, 306 - textWidth(SMALL, "Today"), 160, "Today", WHITE);
    const char *const names[] = {"Streak", "7 days", "In all"};
    for (int i = 0; i < 3; i++) {
        const int x = 8 + i * 103;
        card(x, 184, x + 98, 234, PILL);
        textMid(SMALL, x + 49, 190, names[i], LABEL);
        if (!i) snprintf(t, sizeof t, h.days() == 1 ? "%d day" : "%d days", h.days());
        else if (i == 1) snprintf(t, sizeof t, "%d min", h.weekMinutes());
        else snprintf(t, sizeof t, "%u h", unsigned(h.total / 60));
        textMid(SMALL, x + 49, 211, t, WHITE);
    }
}

void drawDay(const Pages &p) {
    char t[8];
    button(3, 58, TOP + 1, "Auto", p.day.automatic != 0);
    if (p.day.count > SHOWN) button(62, 146, TOP + 1, "More >");
    plusMinus(TOP);
    hhmm(t, p.clock.minute);
    textMid(SMALL, (TIME + PLUS) / 2, TOP + 9, p.clock.set || p.moved ? t : "set me", p.clock.set || p.moved ? WHITE : GOLD);
    for (int k = 0; k < SHOWN; k++) {
        const int i = page * SHOWN + k, y = TOP + (k + 1) * STEP;
        if (i >= p.day.count) break;
        const Task &a = p.day.task[i];
        const bool done = !a.repeats() && a.done == p.clock.day;
        oval(22, y + 18, 12, 12, done ? GREEN : LABEL);
        if (!done) oval(22, y + 18, 10, 10, DARK);
        else { line({16, y + 18.f}, {20, y + 23.f}, 1.8f, DARK); line({20, y + 23.f}, {28, y + 13.f}, 1.8f, DARK); }
        char name[24];
        if (const unsigned n = a.glasses(p.clock.day)) snprintf(name, sizeof name, "%.11s %u", a.name, n);      // water, and how many today
        else snprintf(name, sizeof name, "%.11s", a.name);
        if (name[0] >= 'a' && name[0] <= 'z') name[0] -= 32;
        text(SMALL, 44, y + 9, name, a.on() || done ? WHITE : LABEL);
        plusMinus(y);
        char every[12];
        if (!a.repeats()) hhmm(t, a.time());
        else if (a.time() % 60) snprintf(every, sizeof every, a.time() < 60 ? "30 min" : "%d h 30", a.time() / 60);
        else snprintf(every, sizeof every, "every %d h", a.time() / 60);
        textMid(SMALL, (TIME + PLUS) / 2, y + 9, !a.on() ? "off" : a.repeats() ? every : t, p.day.isAuto(i) ? GREEN : a.on() ? SOFT : LABEL);
    }
}

void drawSettings(Pages p) {                        // a copy: value() wants something it could change
    for (int k = 0; k < SHOWN; k++) {
        const Row &r = ROWS[page * SHOWN + k];
        const int y = TOP + k * ROW, v = r.value(p);
        text(SMALL, LEFT + 4, y, r.label, LABEL);
        if (r.options.size()) {
            const float w = float(RIGHT - LEFT) / r.options.size();
            pill(LEFT, RIGHT, y + 32, 13, PILL);
            for (int i = 0; i < int(r.options.size()); i++) {
                if (i == v) pill(LEFT + i * w, LEFT + (i + 1) * w, y + 32, 13, SOFT);
                textMid(SMALL, int(LEFT + (i + .5f) * w), y + 23, r.options.begin()[i], i == v ? DARK : WHITE);
            }
        } else {
            char t[8];
            snprintf(t, sizeof t, "%d", v);
            text(SMALL, RIGHT - 4 - textWidth(SMALL, t), y, t, WHITE);
            const float x0 = LEFT + 11, x1 = RIGHT - 11, x = x0 + (x1 - x0) * (v - r.low) / (100 - r.low), cy = y + 32;
            line({x0, cy}, {x1, cy}, 4, PILL);
            line({x0, cy}, {x, cy}, 4, SOFT);
            oval(x, cy, 11, 11, WHITE);
        }
    }
}

// Lines of text, broken between words. Returns the y below them.
int paragraph(int x, int y, int width, const char *s, Color c, int most) {
    for (int at = 0, n; most-- > 0 && (n = wrap(SMALL, s + at, width)) > 0; y += 19) {
        text(SMALL, x, y, s + at, c, 1, n);
        for (at += n; s[at] == ' ';) at++;
    }
    return y;
}

Color colour(uint32_t c, float k = 1) { return rgb(int((c >> 16) * k), int((c >> 8 & 255) * k), int((c & 255) * k)); }

// The room, in a window of its own: lamp, fan, desk and monitor.
void scene(const Pages &p) {
    const Room &r = p.room;
    const uint32_t lamp = PAINTS[r.colour].rgb;
    const float k = r.level() / 100.f;
    const auto lit = [&](uint32_t c) {              // how a surface looks in this light
        const auto part = [&](int s) { return (c >> s & 255) * (.22f + .78f * k * (lamp >> s & 255) / 255.f); };
        return rgb(int(part(16)), int(part(8)), int(part(0)));
    };
    card(8, 42, 178, 166, lit(0x8C96B4));
    card(8, 144, 178, 166, lit(0x5A5064));                                          // floor
    card(22, 54, 62, 96, rgb(14, 20, 48), 5);                                       // window
    oval(50, 66, 6, 6, rgb(255, 244, 214)); oval(32, 78, 1.2f, 1.2f, WHITE); oval(40, 60, 1.2f, 1.2f, WHITE);
    line({42, 55}, {42, 95}, 1, lit(0xC8D2E6));
    card(66, 122, 170, 128, lit(0xB48C64), 3);                                      // desk
    line({74, 128}, {74, 152}, 2, lit(0x8C6446)); line({162, 128}, {162, 152}, 2, lit(0x8C6446));
    card(82, 88, 126, 114, rgb(20, 24, 38), 4);                                     // monitor, on the plug
    if (r.plug) {
        card(85, 91, 123, 111, rgb(70, 130, 200), 2);
        for (int i = 0; i < 3; i++) line({90, 96.f + i * 5}, {104.f + (i * 7 + int(p.t)) % 12, 96.f + i * 5}, 1, WHITE);
    }
    line({104, 114}, {104, 121}, 2, rgb(30, 34, 50));
    const Color bulb = r.light ? colour(lamp) : lit(0x788296);
    if (r.light) for (int i = 3; i > 0; i--) oval(150, 88, 12 + i * 11 * (.5f + k), 12 + i * 11 * (.5f + k), bulb, .09f + .06f * k);
    line({150, 121}, {150, 92}, 1.6f, lit(0xDCE1F0)); line({142, 121}, {158, 121}, 1.6f, lit(0xDCE1F0));
    tri({150, 74}, {136, 95}, {164, 95}, bulb);
    line({40, 126}, {40, 158}, 2, lit(0xDCE1F0)); line({28, 159}, {52, 159}, 2, lit(0xDCE1F0));      // fan
    ring(40, 118, 21, 2, 1, lit(0xDCE1F0));
    const float turn = r.wind() ? p.t * (3 + 3 * r.speed) : .4f;
    for (int i = 0; i < 3; i++) { const float a = turn + i * 2.094f; line({40, 118}, {40 + 13 * std::cos(a), 118 + 13 * std::sin(a)}, 4, lit(0xA0C8E6)); }
    oval(40, 118, 3.5f, 3.5f, lit(0xFFFFFF));
    for (int i = 0; i < r.wind(); i++) { const float x = 66 + i * 7 + 3 * std::sin(p.t * 6 + i); curve({x, 108}, {x + 5, 114}, {x, 120}, 1, lit(0xDCEBFF)); }
}

constexpr int WINDS = 188, BRIGHT0 = 104, BRIGHT1 = 300;        // left edge of the controls; ends of the slider
void drawRoom(const Pages &p) {
    const Room &r = p.room;
    scene(p);
    button(WINDS, 248, 40, "Light", r.light); button(252, 312, 40, "Plug", r.plug);
    for (int i = 0; i < 4; i++) {
        const float x = 203 + i * 31.f;
        if (r.colour == i) oval(x, 90, 13, 13, WHITE);
        oval(x, 90, 10, 10, colour(PAINTS[i].rgb, r.light ? 1 : .5f));
    }
    pill(WINDS, 312, 121, 13, PILL);
    const char *const winds[] = {"Fan", "1", "2", "3"};
    for (int i = 0; i < 4; i++) {
        const float x = WINDS + i * 31.f;
        const bool on = i ? r.wind() == i : false;
        if (on) pill(x, x + 31, 121, 13, SOFT);
        textMid(SMALL, int(x) + 16, 112, winds[i], on ? DARK : i || r.fan ? WHITE : LABEL);
    }
    button(WINDS, 312, 136, "With focus", r.linked);
    char t[24];
    snprintf(t, sizeof t, "Light %d", r.level());
    text(SMALL, 14, 175, t, LABEL);
    const float x = BRIGHT0 + (BRIGHT1 - BRIGHT0) * r.level() / 100.f;
    line({BRIGHT0, 184}, {BRIGHT1, 184}, 4, PILL); line({BRIGHT0, 184}, {x, 184}, 4, SOFT); oval(x, 184, 10, 10, WHITE);
    for (int i = 0; i < 4; i++) button(5 + i * 78, 79 + i * 78, 202, SCENES[i]);
}

MenuHit touchRoom(Pages &p, int x, int y, bool first) {
    Room &r = p.room;
    if (first && y >= 170 && y < 199) dragging = 0;
    if (dragging == 0) return r.apply(Thing::BRIGHT, std::clamp((x - BRIGHT0) * 100 / (BRIGHT1 - BRIGHT0), 0, 100)) ? MenuHit::CHANGED : MenuHit::NOTHING;
    if (!first) return MenuHit::NOTHING;
    if (y >= 199) r.scene(std::min(x / 80, 3));
    else if (x < WINDS - 4) { if (x < 66 && y >= 96) r.apply(Thing::FAN, !r.fan); else if (x < 130) r.apply(Thing::PLUG, !r.plug); else r.apply(Thing::LIGHT, !r.light); }
    else if (y < 74) { if (x < 250) r.apply(Thing::LIGHT, !r.light); else r.apply(Thing::PLUG, !r.plug); }
    else if (y < 106) r.apply(Thing::COLOUR, std::clamp((x - WINDS) / 31, 0, 3));
    else if (y < 135) { const int n = std::clamp((x - WINDS) / 31, 0, 3); if (n) r.apply(Thing::SPEED, n); else r.apply(Thing::FAN, !r.fan); }
    else r.linked = !r.linked;
    return MenuHit::CHANGED;
}

void drawChat(const Pages &p) {
    const char *const states[] = {"Only known phrases for now", "Looking for the network", "Ready", "The last try did not work"};
    const int link = std::min<int>(p.link, 3);
    const bool off = p.s.voice == PHRASES;
    oval(18, 52, 4, 4, !off && link == 2 ? GREEN : link == 3 ? ROSE : LABEL);
    text(SMALL, 30, 43, off ? "Free talk is off in Settings" : states[link], LABEL);
    if (*p.last.heard) {
        paragraph(14, 66, 292, p.last.heard, SOFT, 1);
        card(8, 90, 312, 194, PILL);
        paragraph(18, 95, 284, p.last.reply, WHITE, 5);
    } else {
        card(8, 72, 312, 194, PILL);
        paragraph(18, 80, 284, "Tap my face or say \"hey ghost\", then just talk. One word is enough. Always works: \"lights on\", \"fan speed two\", \"I am stuck\", \"focus with me\", \"tell me a joke\".", WHITE, 6);
    }
    button(8, 157, 202, "Copy me");
    button(163, 312, 202, "Talk to me", true);
}

void drawContest() {
    nightBanner(false);
    text(SMALL, 19, 50, "Ghost Companion", WHITE);
    text(SMALL, 19, 73, "Build with Codex", GREEN);
    textMid(SMALL, 160, 108, "GeeksforGeeks x OpenAI", LABEL);
    textMid(SMALL, 160, 132, "One bug at a time.", WHITE);
    button(8, 312, 159, "Open offline debug guide", true);
    button(8, 157, 202, "See the room");
    button(163, 312, 202, "Talk to me");
}

// One step of the time under the finger; faster the longer it is held.
MenuHit moveTime(Pages &p) {
    const int by = step;
    if (dragging == 0) {
        if (held > 1 && held < 25) return MenuHit::NOTHING;
        if (!p.clock.set && !p.moved) { p.clock.minute = 12 * 60; p.clock.day++; }     // after a power cut: a new day, so every reminder is on again
        else p.clock.minute = (p.clock.minute + by * (held > 100 ? 10 : 1) + 1440) % 1440;
        p.moved = true;
        return MenuHit::CHANGED;
    }
    if (held > 1 && (held < 25 || held % 4)) return MenuHit::NOTHING;
    const int i = page * SHOWN + dragging - 1, old = p.day.task[i].time();
    // The first press only switches it on.
    if (const Task &a = p.day.task[i]; a.repeats()) { p.day.setTime(i, a.on() ? std::clamp(old + by * WATER_STEP, WATER_STEP, WATER_MAX) : old, p.clock); return MenuHit::CHANGED; }
    p.day.setTime(i, p.day.task[i].on() ? (old / 15 * 15 + by * 15 + (by < 0 && old % 15 ? 15 : 0) + 1440) % 1440 : old, p.clock);
    return MenuHit::CHANGED;
}

MenuHit touchDay(Pages &p, int x, int y, bool first) {
    if (!first) { if (dragging < 0) return MenuHit::NOTHING; held++; return moveTime(p); }
    const int row = (y - TOP) / STEP, i = page * SHOWN + row - 1;
    if (!row && x <= 58) {
        p.day.routine(!p.day.automatic, p.clock);
        return MenuHit::CHANGED;
    }
    if (!row && x > 58 && x < 150) { page = (page + 1) * SHOWN < p.day.count ? page + 1 : 0; return MenuHit::NOTHING; }
    if (row && i >= p.day.count) return MenuHit::NOTHING;
    if (x >= PLUS || (x >= MINUS && x < TIME)) { dragging = row; held = 1; step = x >= PLUS ? 1 : -1; return moveTime(p); }
    if (!row) return MenuHit::NOTHING;
    if (x < MINUS) p.day.tick(i, p.day.task[i].done != p.clock.day, p.clock);
    else p.day.setTime(i, ~p.day.task[i].at, p.clock);
    return MenuHit::CHANGED;
}

MenuHit touchSettings(Pages &p, int x, int y, bool first) {
    if (first) dragging = page * SHOWN + std::min((y - TOP) / ROW, SHOWN - 1);
    if (dragging < 0) return MenuHit::NOTHING;
    const Row &r = ROWS[dragging];
    uint8_t &v = r.value(p), old = v;
    if (r.options.size()) {
        if (first) v = std::clamp((x - LEFT) * int(r.options.size()) / (RIGHT - LEFT), 0, int(r.options.size()) - 1);
    } else v = std::clamp(r.low + (x - (LEFT + 11)) * (100 - r.low) / (RIGHT - LEFT - 22), r.low, 100);
    return v == old ? MenuHit::NOTHING : MenuHit::CHANGED;
}

MenuHit say(const char *what) { says = what; return MenuHit::SAY; }

MenuHit touchFocus(Pages &p, int x, int y) {
    if (x < 160 || y >= 184) return MenuHit::NOTHING;
    if (p.focusLeft) {
        if (y >= 142) return MenuHit::END_FOCUS;
        if (y < 100) return MenuHit::NOTHING;
        p.habits.drift();
        return MenuHit::CHANGED;
    }
    if (y >= 138) return say("say.focus");
    p.habits.length = LENGTHS[(y >= 90) * 2 + (x >= 239)];
    return MenuHit::CHANGED;
}

MenuHit touchEnergy(Pages &p, int x, int y) {
    Habits &h = p.habits;
    if (y >= 70 && y < 114) {
        h.energy = std::min(x / 107, 2); h.energyDay = p.clock.day;
        h.length = LENGTHS[h.energy];
        return MenuHit::CHANGED;
    }
    if (y < 180 || h.energyDay != p.clock.day) return MenuHit::NOTHING;
    return say(x < 160 ? "say.focus" : "say.breathe");
}
}  // namespace

void menuOpen(Tab t) { tab = t; page = 0; dragging = -1; }
uint32_t menuIdleMs() { return tab == DEBUG_STEPS ? 300000U : 40000U; }
const char *menuSays() { return says; }

void drawMenu(const Pages &p, uint16_t *px, int y0, int h) {
    const Theme &look = THEMES[std::min<int>(p.habits.theme, std::size(THEMES) - 1)];
    PILL = look.card; LABEL = look.label; SOFT = look.accent;
    buf = px; top = y0; rows = h; ox = oy = 0; sc = 1;
    gradient(look.top, look.bottom);
    const int t = tab;
    if (t == HOME) {
        const int m = p.clock.minute;
        text(SMALL, 14, 12, !p.clock.set ? "Hello" : p.clock.night() ? "Time to rest" : m < 12 * 60 ? "Good morning" : m < 17 * 60 ? "Good afternoon" : "Good evening", LABEL);
        button(150, 228, 2, "Contest");
        for (int i = 0; i < 3; i++) {                               // way to the settings
            const float y = 12 + i * 7.f;
            line({246, y}, {266, y}, 1.2f, LABEL); oval(251 + i * 5 % 11, y, 3, 3, WHITE);
        }
    } else {
        const char *const names[] = {"", "Focus", "Check in", "Mentor", "Progress", "My day", "Support", "Room", "Chat", "Settings", "Contest", "Debug", "Sensors"};
        static_assert(std::size(names) == ROOM_INFO + 1);
        line({20, 11}, {13, 19}, 1.8f, WHITE); line({13, 19}, {20, 27}, 1.8f, WHITE);
        text(SMALL, 36, 11, names[t], WHITE);
        if (t == MENTOR) button(150, 268, 2, "Debug >", true);
        if (t == ROOM) button(150, 268, 2, "Sensors >");
        if (t == SETTINGS) button(150, 268, 2, page ? "< Companion" : "Device >");
    }
    line({291, 13}, {303, 25}, 1.6f, WHITE); line({303, 13}, {291, 25}, 1.6f, WHITE);
    switch (t) {
        case HOME: drawHome(p); break;
        case FOCUS: drawFocus(p); break;
        case ENERGY: drawEnergy(p); break;
        case MENTOR: drawMentor(p); break;
        case DEBUG_STEPS: drawDebug(page); break;
        case ROOM_INFO: drawReadings(p.readings); break;
        case PROGRESS: drawProgress(p); break;
        case MY_DAY: drawDay(p); break;
        case SETTINGS: drawSettings(p); break;
        case ROOM: drawRoom(p); break;
        case CHAT: drawChat(p); break;
        case CONTEST: drawContest(); break;
        default:
            for (int i = 0; i < int(std::size(TALKS)); i++)
                button(4 + i % 3 * 105, 106 + i % 3 * 105, TOP + 2 + i / 3 * STEP, TALKS[i].label, false, i == 14 ? ROSE : i >= 12 ? rgb(40, 112, 116) : PILL);
    }
    toLcd();
}

MenuHit menuTouch(Pages &p, int x, int y, bool first) {
    if (first) {
        dragging = -1;
        if (y < TOP) {
            if (x >= 280) return MenuHit::CLOSE;
            if (tab == SETTINGS && x >= 145) page = !page;
            else if (tab == MENTOR && x >= 145) menuOpen(DEBUG_STEPS);
            else if (tab == ROOM && x >= 145) menuOpen(ROOM_INFO);
            else if (tab != HOME && x < 145) menuOpen(tab == ROOM_INFO ? ROOM : tab == DEBUG_STEPS ? MENTOR : HOME);
            else if (tab == HOME && x >= 232) menuOpen(SETTINGS);
            else if (tab == HOME && x >= 146) menuOpen(CONTEST);
            return MenuHit::NOTHING;
        }
    }
    if (tab == MY_DAY) return touchDay(p, x, y, first);
    if (tab == SETTINGS) return touchSettings(p, x, y, first);
    if (tab == ROOM) return touchRoom(p, x, y, first);
    if (!first) return MenuHit::NOTHING;
    switch (tab) {
        case HOME:
            if (y >= 142) menuOpen(TILES[(y >= 190) * 4 + std::min(x / 80, 3)].tab);
            else if (x >= 225 && y < 118) menuOpen(PROGRESS);
            return MenuHit::NOTHING;
        case FOCUS: return touchFocus(p, x, y);
        case ENERGY: return touchEnergy(p, x, y);
        case MENTOR:
            if (y >= 200) return say(HELPS[std::min(x / 107, 2)].say);
            if (y >= 160 && x >= 160) return say("say.cheer");
            if (y >= 160) lesson = (lesson + 1) % int(std::size(LESSONS));
            return MenuHit::NOTHING;
        case ROOM_INFO: return MenuHit::NOTHING;
        case DEBUG_STEPS:
            if (y < 191 || y >= 223) return MenuHit::NOTHING;
            if (x >= 218) {
                if (page >= lastPrompt) return MenuHit::CLOSE;
                ++page;
            } else if (x >= 100) return say("say.breathe");
            else if (page > 0) --page;
            else menuOpen(MENTOR);
            return MenuHit::NOTHING;
        case CHAT: return y < 200 ? MenuHit::NOTHING : x >= 160 ? MenuHit::LISTEN : MenuHit::COPY;
        case CONTEST:
            if (y >= 156 && y < 196) { menuOpen(DEBUG_STEPS); return MenuHit::NOTHING; }
            if (y < 200) return MenuHit::NOTHING;
            if (x >= 160) return MenuHit::LISTEN;
            menuOpen(ROOM);
            return MenuHit::NOTHING;
        case TALK: return say(TALKS[std::min((y - TOP) / STEP, 4) * 3 + std::min(x / 107, 2)].say);
        default: return MenuHit::NOTHING;
    }
}
