// Checks the voice pack, what she says and when, tasks, reminders, motion and the pages on a PC (any C++17 compiler):
//   g++ -O2 -std=c++17 -I../firmware/main brain_test.cpp ../firmware/main/menu.cpp -o brain && ./brain ../voices/pack.bin
#include "brain.h"
#include "draw.h"
#include "link.h"
#include "cloud.h"
#include "moments.h"
#include "motion.h"
#include "sound.h"
#include "talk.h"
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <set>

using T = Trigger;

static void motionTest() {
    // The box stands still, then something happens for a while. Returns everything that was noticed.
    struct Rig {
        Motion m; uint32_t now = 0; std::vector<T> got; float base[3] = {.1f, -.98f, .15f};
        void run(int msec, float ax, float ay, float az, float turn = 0, float wobble = 0) {
            for (int i = 0; i < msec / 20; i++, now += 20) {
                const float k = wobble * (i % 2 ? 1 : -1), a[3] = {ax + k, ay, az}, w[3] = {0, turn, 0};
                if (T t = m.feed(a, w, now); t != T::QUIET) got.push_back(t);
            }
        }
        void still(int msec) { run(msec, base[0], base[1], base[2], 1, .01f); }
    };
    { Rig r; r.still(600000); assert(r.got.empty() && std::fabs(r.m.tiltX) < .1f); }
    {   // empty readings from the chip, as seen on the box: nothing happened
        Rig r;
        for (int i = 0; i < 200; i++) { r.still(500); r.run(20, 0, 0, 0); const float a[3] = {.1f, -.98f, .15f}, w[3] = {-500, -500, -500}; r.m.feed(a, w, r.now); }
        assert(r.got.empty());
    }
    { Rig r; r.still(20000); r.run(600, .1f, -.98f, .15f, 0, 1.2f); r.still(3000); assert(r.got[0] == T::SHAKE); }
    { Rig r; r.still(20000); r.run(700, .15f, -.95f, .2f, 40, .03f); r.still(5000); assert(r.got == std::vector{T::LIFT}); }
    { Rig r; r.still(20000); r.run(700, .15f, -.95f, .2f, 40); r.still(6000); r.run(2000, .1f, -.98f, .15f, 400); assert(std::count(r.got.begin(), r.got.end(), T::DIZZY) == 1); }
    { Rig r; r.still(20000); r.run(40, .3f, -.98f, .15f); r.still(3000); assert(r.got == std::vector{T::KNOCK}); }
    { Rig r; r.still(20000); for (int k = 0; k < 20; k++) { r.run(20, .3f, -.98f, .15f); r.still(500); } assert(r.got == std::vector{T::KNOCK}); }      // typing
    { Rig r; r.still(20000); r.run(15000, .12f, -.96f, .2f, 30, .05f); r.run(40, .1f, -1.7f, .15f); r.still(4000); assert((r.got == std::vector{T::LIFT, T::CARRY, T::PUTDOWN})); }
    { Rig r; r.still(5000);
      for (int k = 0; k < 2; k++) {
          for (int d = 0; d <= 180; d += 3) r.run(60, 0, -std::cos(d / 57.3f), std::sin(d / 57.3f), 50);
          r.run(6000, 0, 1, 0);
          for (int d = 180; d >= 0; d -= 3) r.run(60, 0, -std::cos(d / 57.3f), std::sin(d / 57.3f), 50);
          r.run(6000, 0, -1, 0);
      }
      assert(std::count(r.got.begin(), r.got.end(), T::UPSIDE) == 2); }
}

static void momentsTest() {
    std::mt19937 rng(5);
    for (int rate = 0; rate < 4; rate++) {           // a day on its own: only check-ins, at the chosen distances
        Moments m(rng, 1000);
        m.plan(rate, 1000);
        uint32_t before = 1000; int n = 0; bool slept = false;
        for (uint32_t now = 1000; now < 86400000u; now += 50) {
            slept |= m.asleep(now);
            if (!m.checkin(now, false)) continue;
            const float minutes = (now - before) / 60000.f;
            assert(minutes >= CHECKIN_MIN[rate][0] && minutes <= CHECKIN_MIN[rate][1] + .01f && !m.asleep(now));
            before = now; n++;
        }
        assert(slept && (rate ? n >= 24 * 60 / int(CHECKIN_MIN[rate][1]) - 1 : n == 0));
        for (uint32_t now = 86400000u; now < 2 * 86400000u; now += 1000) assert(!m.checkin(now, true));      // resting: never
        assert(!m.checkin(2 * 86400000u, false) || rate);                      // and nothing saved up beyond one
    }
    const auto hear = [](VoiceGate &g, std::vector<std::pair<int, int>> parts) {      // level, ms
        std::vector<T> got;
        for (auto [l, msec] : parts) for (int t = 0; t < msec; t += 32) if (T x = g.feed(l, 32); x != T::QUIET) got.push_back(x);
        return got;
    };
    { VoiceGate g; assert(hear(g, {{200, 600000}}).empty()); }
    { VoiceGate g; assert((hear(g, {{200, 3000}, {1800, 1200}, {250, 200}, {1800, 800}, {200, 2000}}) == std::vector{T::SPOKE})); }
    { VoiceGate g; assert((hear(g, {{200, 3000}, {12000, 900}, {200, 2000}}) == std::vector{T::LOUD})); }
    { VoiceGate g; assert((hear(g, {{200, 3000}, {9000, 60}, {200, 2000}}) == std::vector{T::CLAP})); }
    { VoiceGate g; assert(hear(g, {{200, 3000}, {1500, 600000}}).empty()); }                // a fan is not a conversation
    struct Word { int at; const char *text; int cat; float sure; };
    const auto judge = [](std::vector<std::pair<int, int>> parts, std::vector<Word> words) {
        Judge j; std::vector<Heard> got; int now = 0;
        for (auto [l, msec] : parts) for (int t = 0; t < msec; t += 32, now += 32) {
            for (auto &w : words) if (w.at >= now && w.at < now + 32) j.offer(w.text, w.cat, w.sure);
            if (Heard h = j.feed(l, 32, .1f); h.t != T::QUIET) got.push_back(h);
        }
        return got;
    };
    for (int late : {2400, 2700, 3000, 3300}) {     // "stop" is one word, never "she said something" as well
        auto got = judge({{200, 2000}, {1800, 300}, {200, 4000}}, {{late, "stop", 5, .6f}});
        assert(got.size() == 1 && got[0].t == T::PHRASE && got[0].cat == 5);
    }
    { auto got = judge({{200, 2000}, {1800, 1300}, {200, 4000}}, {{2400, "okay", 1, .7f}, {3500, "i am okay now", 2, .3f}}); assert(got.size() == 1 && got[0].cat == 2); }
    { auto got = judge({{200, 2000}, {1800, 4000}, {200, 4000}}, {{3000, "okay", 1, .7f}}); assert(got.size() == 1 && got[0].t == T::SPOKE); }      // one word in a story
    { auto got = judge({{200, 2000}, {1800, 300}, {200, 4000}}, {{2600, "stop", 5, .2f}}); assert(got.size() == 1 && got[0].t == T::SPOKE); }       // not sure enough
    for (int cat : {3, 7}) {                         // in a conversation a phrase inside a longer sentence is not the whole story, unless it is a cry for help
        Judge j; j.strict = true; j.always = 7; Heard got;
        for (int t = 0; t < 8000; t += 32) { if (t >= 3008 && t < 3040) j.offer("i am sad", cat, .5f); if (Heard h = j.feed(t > 2000 && t < 6000 ? 1800 : 200, 32, .1f); h.t != T::QUIET) got = h; }
        assert(cat == 7 ? got.t == T::PHRASE && got.cat == 7 : got.t == T::SPOKE);
    }
    assert(judge({{200, 9000}}, {{4000, "stop", 5, .9f}}).empty());                                                                          // nobody spoke
}

static void dayTest() {
    static_assert(sizeof(SavedDayV1) == 400, "preserve existing NVS settings");
    UsbTime parser;
    const auto parse = [&](std::string line) {
        for (char ch : line) assert(parser.feed(ch) == 0);
        return parser.feed('\n');
    };
    assert(parse("G21TIME 1798398000") == 1798398000);
    assert(!parse("G21TIME 1798398000x") && !parse("G21TIME 9999999999"));
    assert(!parse("G21TIME 0000000000") && !parse("G21TIME 179839800a"));
    {
        Day autoDay;
        autoDay.align({"medicine", "meal", "walk", "tidy"});
        autoDay.startRoutineIfNew();
        int at = 0;
        Clock now{true, FIRST_DAY, 750};
        assert(!autoDay.task[0].on() && autoDay.automatic == 14);
        assert(autoDay.next(now, at) == 1 && at == 750);
        assert(autoDay.due({}) == -1 && autoDay.due(now, false) == -1);
        assert(autoDay.due(now) == 1);
        autoDay.ring(1, now);
        now.minute += AGAIN_MIN;
        assert(autoDay.due(now) == -1);
        autoDay.later(1, now);
        assert(autoDay.next(now, at) == 1 && at == 770);
        now.minute = 770;
        assert(autoDay.due(now) == 1);
        autoDay.tick(1, true, now);
        assert(autoDay.next(now, at) == 2 && at == 1050);
        now.minute = 1065;
        assert(autoDay.due(now) == -1);
        now.day++;
        now.minute = 750;
        assert(autoDay.due(now) == 1);
        autoDay.setTime(2, 900, now);
        autoDay.align({"tidy", "meal", "walk", "medicine"});
        assert(autoDay.automatic == 3);
        autoDay.routine(false, now);
        assert(!autoDay.automatic && autoDay.task[2].at == 900 && !autoDay.task[1].on());
        autoDay.startRoutineIfNew();
        assert(!autoDay.automatic);
        Day existing;
        existing.align({"meal", "walk", "tidy"});
        existing.setTime(1, 870, now);
        existing.setTime(2, ~1230, now);
        existing.startRoutineIfNew();
        assert(existing.automatic == 1 && existing.task[1].at == 870 && !existing.task[2].on());
        existing.routine(false, now);
        existing.align({"meal", "walk", "tidy"});
        existing.startRoutineIfNew();
        assert(existing.version == 2 && !existing.automatic && existing.task[1].at == 870);
    }
    {   // water: every hour by day, again and again
        Day w; w.align({"water", "meal"});
        assert(!w.task[0].on() && w.task[0].time() == WATER_MIN);
        Clock now{true, FIRST_DAY + 3, 9 * 60};
        w.setTime(0, 60, now);
        int at, n = 0; std::vector<int> rang;
        assert(w.next(now, at) == 0 && at == 600);
        for (; now.minute < 1440; now.minute++) if (w.due(now) == 0) { w.ring(0, now); w.tick(0, true, now); rang.push_back(now.minute); }
        assert(w.glasses(now.day) == 12 && !w.glasses(now.day + 1));
        assert(rang.size() == 12 && rang.front() == 600 && rang[1] == 660 && rang.back() == 21 * 60 && !w.allDone(now.day));     // 10:00 to 21:00
        now.day++; now.minute = 6 * 60; assert(w.due(now) == -1 && w.next(now, at) == 0 && at == 7 * 60); now.minute = 7 * 60; assert(w.due(now) == 0);
        assert(w.due(now, false) == -1); now.minute += 50; assert(w.due(now) == 0);                    // busy: it waits
        for (const int from = now.minute; now.minute < from + 80; now.minute++) if (w.due(now) == 0) { w.ring(0, now); n++; }
        assert(n == 3);                                                                              // no answer: three times, then an hour's rest
        w.later(0, now); now.minute += 9; assert(w.due(now) == -1); now.minute++; assert(w.due(now) == 0);
        w.tick(0, true, now); now.day -= 2; assert(w.due(now) == 0);                                   // the clock was set back
        w.setTime(0, ~60, now); assert(w.due(now) == -1 && w.next(now, at) == -1);
        w.setTime(1, 1000, now); w.setTime(0, 60, now); w.tick(1, true, now); assert(w.allDone(now.day));
        Day old; old.align({"water"}); old.task[0].at = 9 * 60; old.task[0].quiet = 7; old.align({"water"}); assert(old.task[0].at == 60 && !old.task[0].quiet);
        now = {true, FIRST_DAY + 9, 12 * 60}; w.setTime(0, 60, now);                                  // the count starts again each day, and survives Later and a new interval
        w.tick(0, true, now); w.tick(0, true, now); w.later(0, now); w.setTime(0, 90, now); assert(w.glasses(now.day) == 2 && w.next(now, at) == 0 && at == 13 * 60 + 30);
        w.align({"meal", "water"}); assert(w.glasses(now.day) == 2); now.day++; assert(!w.glasses(now.day)); w.tick(1, true, now); assert(w.glasses(now.day) == 1);
    }
    Day d; d.align({"water", "medicine", "meal"});
    Clock c{true, FIRST_DAY + 5, 8 * 60};
    assert(d.count == 3 && d.due(c) == -1 && !d.any() && !d.allDone(c.day));       // nothing is on until she sets it
    d.setTime(1, 9 * 60, c);
    assert(d.due(c) == -1);
    c.minute = 9 * 60; assert(d.due(c) == 1);
    { Clock off = c; off.set = false; assert(d.due(off) == -1); }                  // no clock, no reminders
    int rings = 0;                                                                 // no answer: three times, ten minutes apart, then it lets go
    for (; c.minute < 1440; c.minute++) if (d.due(c) == 1) { d.ring(1, c); assert(c.minute == 9 * 60 + rings * AGAIN_MIN); rings++; }
    assert(rings == ASK_TIMES);
    c.day++; c.minute = 9 * 60 + 1; assert(d.due(c) == 1);                         // the next day it starts again
    d.ring(1, c); d.tick(1, true, c);
    for (; c.minute < 1440; c.minute++) assert(d.due(c) == -1);
    assert(d.allDone(c.day) && !d.allDone(c.day + 1));                             // ticks end at midnight
    c.day++; c.minute = 9 * 60;
    for (int k = 0; k < 30; k++) { assert(d.due(c) == 1); d.ring(1, c); d.later(1, c); for (int m = 0; m < AGAIN_MIN; m++, c.minute++) assert(d.due(c) == -1); }   // "later" as often as she likes
    c.day++; c.minute = 9 * 60 + LATE_MIN - 1; assert(d.due(c) == 1); c.minute++; assert(d.due(c) == -1);      // switched on far too late
    c.minute = 600; d.setTime(1, 590, c); assert(d.due(c) == -1); c.day++; assert(d.due(c) == 1);              // a time that has passed counts from tomorrow
    c.minute = 599; d.tick(1, true, c); d.tick(1, false, c); assert(d.due(c) == -1);                           // tick taken back
    Day e = d; e.align({"medicine", "walk", "water"});                             // lines.txt was edited: the times move along
    assert(e.count == 3 && e.task[0].at == 590 && !e.task[1].on() && e.day == d.day);
    memset(&e, 0xEE, sizeof e); e.align({"water"}); assert(e.count == 1 && !e.task[0].on() && e.day == FIRST_DAY);      // rubbish from the flash
    { Day many; std::vector<std::string> n; for (int i = 0; i < 20; i++) n.push_back("t" + std::to_string(i)); many.align(n); assert(many.count == MAX_TASKS); }
    assert((Clock{true, 1, 23 * 60}).night() && (Clock{true, 1, 3 * 60}).night() && !(Clock{true, 1, 12 * 60}).night() && !(Clock{false, 1, 0}).night());
}

static void habitsTest() {
    Habits h; h.roll(100);
    h.add(25, 100); h.add(25, 100); h.drift();
    assert(h.week[6] == 50 && h.sessions == 2 && h.total == 50 && h.days() == 1 && h.drifts == 1);
    h.add(0, 100); assert(h.sessions == 2);
    h.roll(101); assert(h.week[5] == 50 && !h.week[6] && !h.sessions && !h.drifts && h.days() == 1);     // today may still come
    h.add(15, 101); assert(h.days() == 2 && h.weekMinutes() == 65);
    h.add(5, 99); assert(h.day == 101 && h.week[6] == 20 && h.days() == 2);                          // the clock went back
    h.roll(103); assert(!h.days()); h.add(10, 103); assert(h.days() == 1);
    h.roll(5000); assert(!h.weekMinutes() && h.total == 80);
    memset(&h, 0xEE, sizeof h); h.clean(); assert(h.version == 1 && h.length == 25 && !h.total);
    for (const char *m : MOTTOS) assert(textWidth(SMALL, m) <= 304);
    assert(textWidth(SMALL, "Build with Codex: GFG with OpenAI") <= 304 && textWidth(SMALL, "Good afternoon") <= 132 && textWidth(SMALL, "every 4 h") <= 80);
    for (const Lesson &l : LESSONS) {
        int lines = 0;
        for (int at = 0, n; (n = wrap(SMALL, l.body + at, 276)) > 0; lines++) { assert(textWidth(SMALL, l.body + at, n) <= 276); for (at += n; l.body[at] == ' ';) at++; }
        assert(lines >= 1 && lines <= 4 && textWidth(SMALL, l.title) <= 276);
    }
}

static void roomTest(const Pack &pack) {
    Room r;
    for (Thing t : {Thing::LIGHT, Thing::BRIGHT, Thing::COLOUR, Thing::FAN, Thing::SPEED, Thing::PLUG}) for (int v : {-1, 101, 1 << 30}) { const Room old = r; assert(!r.apply(t, v) && !memcmp(&r, &old, sizeof r)); }
    r.apply(Thing::BRIGHT, 0); assert(!r.light && r.bright == 70 && !r.level()); r.apply(Thing::LIGHT, 1); assert(r.level() == 70);      // it remembers
    r.apply(Thing::SPEED, 0); assert(!r.fan && r.speed == 1); r.apply(Thing::SPEED, 3); assert(r.wind() == 3);
    r.apply(Thing::LIGHT, 0); r.apply(Thing::COLOUR, 2); assert(r.light && r.colour == 2);
    assert(!r.scene(4) && !r.scene(-1) && r.scene(3) && !r.light && !r.fan && !r.plug);
    memset(&r, 0xEE, sizeof r); r.clean(); assert(r.version == 1 && r.bright == 70);
    const auto say = [&](const char *phrase) { const int c = pack.find(phrase); assert(c >= 0); const char *to = r.say(pack.cats[c].c_str()); assert(to && pack.cat(to) >= 0); return std::string(to); };
    r = {};
    assert(say("lights off") == "room.off" && !r.light); assert(say("lights") == "room.on" && r.light);
    say("dim the lights"); assert(r.level() == 40); for (int i = 0; i < 9; i++) say("make it darker"); assert(r.level() == 10);
    for (int i = 0; i < 9; i++) say("make it brighter"); assert(r.level() == 100);
    assert(say("faster") == "room.fan1" && say("faster") == "room.fan2" && say("faster") == "room.fan3" && say("faster") == "room.fan3" && r.wind() == 3);
    assert(say("slower") == "room.fan2" && say("slower") == "room.fan1" && say("slower") == "room.fanoff" && say("slower") == "room.fanoff" && !r.fan);
    say("fan speed two"); assert(r.wind() == 2); say("blue light"); assert(r.colour == 2); say("everything off"); assert(!r.light && !r.fan && !r.plug);
    for (auto &c : pack.cats) if (!c.compare(0, 5, "room.")) { const char *to = r.say(c.c_str()); assert(to && pack.cat(to) >= 0); Room k = r; k.clean(); assert(!memcmp(&k, &r, sizeof r)); }
    assert(!r.say("say.joke") && !r.say("room.nothing"));
    Thing t; int v;
    assert(roomKey("light-1", 1, t, v) && t == Thing::LIGHT && roomKey("percentage-2", 55, t, v) && v == 55 && roomKey("setpoint-3", 3, t, v) && t == Thing::SPEED);
    assert(roomKey("color-1", 0x3070FF, t, v) && t == Thing::COLOUR && v == 2 && roomKey("color-1", 0xFFFFFF, t, v) && v == 1);
    for (double bad : {-1., 2., .5, double(NAN), double(INFINITY), 1e12}) assert(!roomKey("light-1", bad, t, v));
    assert(!roomKey("percentage-1", 5, t, v) && !roomKey("setpoint-1", 1, t, v) && !roomKey(nullptr, 1, t, v) && !roomKey("setpoint-3", 4, t, v));
    char out[640]; assert(roomTelemetry(out, sizeof out, r, 4000000000u) && !roomTelemetry(out, 80, r, 1));
    assert(roomTelemetry(out, sizeof out, r, 7)); const Talk::Json j = Talk::parse(out); assert(j && cJSON_GetArraySize(cJSON_GetObjectItem(j.get(), "data")) == 6);
    for (const char *w : {"sad", "lonely", "anxious", "stressed", "angry", "tired", "stuck", "focus", "breathe", "motivate", "time", "help", "joke", "story", "light", "lights", "fan", "faster", "slower"}) assert(needsTap(w) && pack.find(w) >= 0);
    assert(!needsTap("lights on") && !needsTap("stop"));
}

static void talkTest(const Pack &pack) {
    using namespace Talk;
    for (const char *u : {"https://api.openai.com/v1", "http://192.168.0.28:8100/v1", "http://10.0.0.5", "http://172.31.1.1:80/v1"}) assert(allowed(u));
    for (const char *u : {"http://api.openai.com/v1", "http://192.168.0.28.evil.com/v1", "http://192.168.0.28@evil.com", "http://172.32.0.1", "http://8.8.8.8/v1", "http://192.168.0.28:x", "https://", "ftp://10.0.0.1", "", "https://a@b", "http://192.168.0.999"}) assert(!allowed(u));
    // sound there and back
    for (int rate : {16000, 22050, 24000, 44100}) for (int ch : {1, 2}) {
        const int n = rate / 2;
        std::string w = wavHeader(n * ch);
        const auto put = [&](int at, uint32_t v, int k) { for (int i = 0; i < k; i++) w[at + i] = char(v >> 8 * i); };
        put(22, ch, 2); put(24, rate, 4); put(40, 0xFFFFFFFF, 4);                  // as a server that streams would say
        for (int i = 0; i < n; i++) for (int c = 0; c < ch; c++) { const int16_t v = int16_t(8000 * std::sin(6.2831853 * 440 * i / rate)); w += char(v); w += char(v >> 8); }
        Wav wav; assert(wav.read(reinterpret_cast<const uint8_t *>(w.data()), w.size()) && wav.rate == rate && wav.frames == size_t(n));
        Player p(wav); assert(std::abs(int(p.samples()) - 8000) <= 1);
        int16_t f[320]; int at = 0; double worst = 0;
        while (p.next(f, 320)) for (int16_t v : f) { if (at > 100 && at < 7800) worst = std::max(worst, std::fabs(v - 8000 * std::sin(6.2831853 * 440 * at / 16000))); at++; }
        assert(at >= 8000 && at < 8640 && worst < 250);
        for (size_t cut = 0; cut < 60; cut++) { Wav x; x.read(reinterpret_cast<const uint8_t *>(w.data()), cut); }      // cut short: no reading past the end
    }
    { Wav w; const std::string junk(200, 'x'); assert(!w.read(reinterpret_cast<const uint8_t *>(junk.data()), junk.size())); }
    {   // the recorder keeps half a second from before, then everything, and gives up at the limit
        Recorder r; int16_t x[512]; int n = 0; bool full = false;
        assert(!r.feed(x, 512, true));                                             // off: nothing is kept
        r.start();
        const auto feed = [&](int chunks, bool on) { for (int k = 0; k < chunks; k++) { for (auto &v : x) v = int16_t(n++ % 30000); full = r.feed(x, 512, on); } };
        feed(600, false); feed(20, true); feed(10, false);                         // a pause inside the sentence stays in
        auto c = r.take(); assert(c.size() == LEAD + 30 * 512 && c.back() == int16_t((n - 1) % 30000) && c[0] == int16_t((n - c.size()) % 30000));
        feed(5, false); assert(r.take().size() == 5 * 512);
        feed(3, true); r.forget(); feed(100, false); assert(r.take().size() == LEAD);
        for (int i = 0; i < 400 && !full; i++) feed(1, true);
        assert(full && r.take().size() == CLIP_MAX);
        r.stop(); assert(!r.on());
    }
    // words
    assert(plain("Lights on.") == "lights on" && plain("  I'm  STUCK!! ") == "i am stuck" && plain("I can\xE2\x80\x99t focus") == "i can not focus" && plain("Don't.") == "do not" && plain("...").empty() && plain("").empty());
    assert(pack.find(plain("Lights on.")) == pack.cat("room.on") && pack.find(plain("I'm sad.")) == pack.cat("say.sad") && pack.find("what is a capacitor") == -1);
    for (const char *s : {"I want to kill myself.", "Honestly I don't want to live anymore", "I've been thinking about suicide", "I might hurt myself, I'm scared"}) assert(danger(s));
    for (const char *s : {"kill the process", "this bug is killing me", "I want to live in Chennai", "lights on"}) assert(!danger(s));
    assert(pack.find("suicide") == pack.cat("say.crisis"));                         // talk.cpp relies on it
    assert(shown("**Hi** \xE2\x80\x9Cyou\xE2\x80\x9D \xF0\x9F\x98\x80 ok\n", 99) == "Hi \"you\" ok");
    assert(shown("0.1 \xC2\xB5" "F and \xCE\xBC" "A, 10 k\xCE\xA9 at 20\xC2\xB0", 99) == "0.1 uF and uA, 10 k ohm at 20 degrees" && shown("x\xC2", 9) == "x");
    assert(shown(std::string(150, 'a') + ". " + std::string(300, 'b'), 200) == std::string(150, 'a') + "." && shown(std::string(500, 'x'), 200).size() == 200);
    // requests
    Config c; strcpy(c.chat, "http://192.168.0.28:8080/v1"); strcpy(c.model, "qwen"); strcpy(c.stt, "whisper-1"); strcpy(c.tts, "tts-1"); strcpy(c.voice, "nova");
    History h; for (int i = 0; i < 20; i++) h.add("q\"" + std::to_string(i), "a"); assert(h.turns.size() == TURNS);
    { const Json j = parse(chatBody(c, h, "say \"hi\"\n", "Time 10:00")); assert(j && cJSON_GetArraySize(cJSON_GetObjectItem(j.get(), "messages")) == 2 + 2 * int(TURNS));
      assert(cJSON_GetObjectItem(cJSON_GetObjectItem(cJSON_GetObjectItem(j.get(), "response_format"), "json_schema"), "schema") && cJSON_GetObjectItem(j.get(), "max_tokens")); }
    strcpy(c.chat, "https://api.openai.com/v1");
    { const Json j = parse(chatBody(c, {}, "hi", "")); assert(j && !cJSON_GetObjectItem(j.get(), "max_tokens") && cJSON_GetObjectItem(j.get(), "max_completion_tokens")); }
    { const Json j = parse(speechBody(c, "Hello \"you\"")); assert(!strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(j.get(), "input")), "Hello \"you\"")); }
    assert(strstr(formHead(c).c_str(), "name=\"model\"\r\n\r\nwhisper-1\r\n"));
    // answers
    std::string heard; assert(readHeard(R"({"text":" Lights on. "})", heard) && heard == "Lights on." && !readHeard("{}", heard) && !readHeard("oops", heard) && !readHeard(R"({"text":3})", heard));
    const auto answer = [](const std::string &content) { Json j(cJSON_CreateString(content.c_str()), cJSON_Delete); return R"({"choices":[{"message":{"role":"assistant","content":)" + print(j.get()) + "}}]}"; };
    Reply r;
    assert(readReply(answer(R"({"reply":"Blue it is.","mood":"happy","crisis":false,"actions":[{"do":"colour","value":2},{"do":"focus","value":25}]})"), r));
    assert(r.text == "Blue it is." && r.mood == HAPPY && r.actions.size() == 2 && !r.crisis);
    { Reply v; assert(readReply(answer(R"({"reply":"Louder.","actions":[{"do":"volume","value":0},{"do":"screen","value":10},{"do":"scene","value":1}]})"), v) && v.actions.size() == 3);
      Room room; assert(v.actions[0].what == Do::VOLUME && v.actions[1].what == Do::SCREEN && !change(room, v.actions[0]) && !change(room, v.actions[1])); }
    for (const char *a : {R"({"do":"volume","value":101})", R"({"do":"screen","value":9})"}) { Reply v; assert(readReply(answer(std::string(R"({"reply":"Done!","actions":[)") + a + "]}"), v) && v.actions.empty() && v.text != "Done!"); }
    { Room room; assert(change(room, r.actions[0]) && room.colour == 2 && !change(room, r.actions[1])); }
    for (const char *a : {R"({"do":"fan_speed","value":9})", R"({"do":"explode","value":1})", R"({"do":"timer","value":7})", R"({"do":"light","value":"on"})", R"({"do":"brightness","value":1e300})", "7", "{}"})      // a bad action: none is done, and it does not say so
        { assert(readReply(answer(std::string(R"({"reply":"Done!","mood":"happy","actions":[{"do":"light","value":1},)") + a + "]}"), r)); assert(r.actions.empty() && r.text != "Done!"); }
    assert(readReply(answer(R"({"reply":"Off.","actions":[{"do":"scene","value":3},{"do":"brightness","value":0},{"do":"colour","value":0},{"do":"timer","value":5}]})"), r) && r.actions.size() == 2);
    { Room room; for (auto &x : r.actions) change(room, x); assert(!room.light && !room.plug); }
    assert(readReply(answer(R"({"reply":"Off.","actions":[{"do":"light","value":0},{"do":"colour","value":0}]})"), r) && r.actions.size() == 1);
    assert(readReply(answer(R"({"reply":"x","crisis":true})"), r) && r.crisis && r.mood == CALM);
    // The provider can ignore the schema. A malformed batch must never trigger a partial action.
    for (const char *bad : {
            R"({"volume":{"do":"volume","value":90}})", "false", "null", "1",
            R"([{"do":"light","value":1},{"do":"breathe","value":0}])",
            R"([{"do":"breathe","value":2}])",
            R"([{"do":"volume","value":50,"value":10}])",
            R"([{"do":"light","value":1,"extra":true}])",
            R"([{"do":"focus","value":25},{"do":"timer","value":10}])",
            R"([{"do":"volume","value":0},{"do":"volume","value":100}])"}) {
        assert(readReply(answer(std::string(R"({"reply":"Done!","actions":)") + bad + "}"), r));
        assert(r.actions.empty() && r.text != "Done!");
    }
    assert(readReply(answer(R"({"reply":"Let us breathe.","actions":[{"do":"breathe","value":1}]})"), r));
    assert(r.actions.size() == 1 && r.actions.front().what == Do::BREATHE);
    assert(readReply(answer(R"({"reply":"x","crisis":true,"actions":[{"do":"volume","value":90}]})"), r));
    assert(r.crisis && r.actions.empty());
    assert(readReply(answer(R"({"reply":"Hello","actions":[]})"), r) && r.text == "Hello" && r.actions.empty());
    for (const char *bad : {"", "{", "[]", R"({"choices":[]})", R"({"choices":[{"message":{"content":null}}]})", R"({"error":"x"})"}) assert(!readReply(bad, r));
    for (const char *bad : {"not json", "{}", R"({"reply":""})", R"({"reply":5})"}) assert(!readReply(answer(bad), r));
}

static void menuTest(const Pack &pack) {
    Pages p; p.day.align(pack.tasks()); p.clock = {true, FIRST_DAY, 10 * 60};
    menuOpen(TALK);
    assert(menuTouch(p, 300, 15, true) == MenuHit::CLOSE);
    std::set<std::string> all;
    for (int y = 45; y < 240; y += 40) for (int x : {50, 160, 270}) { assert(menuTouch(p, x, y, true) == MenuHit::SAY); assert(pack.cat(menuSays()) >= 0); all.insert(menuSays()); assert(menuTouch(p, x, y, false) == MenuHit::NOTHING); }
    assert(all.size() == 15 && all.count("say.crisis"));
    // Home leads everywhere, and the arrow leads back.
    menuOpen(HOME); menuTouch(p, 190, 15, true);                                    // Contest
    menuTouch(p, 160, 176, false); assert(menuIdleMs() == 40000U);
    menuTouch(p, 160, 176, true); assert(menuIdleMs() == 300000U);
    menuOpen(CONTEST);
    assert(menuTouch(p, 160, 120, true) == MenuHit::NOTHING && menuTouch(p, 240, 220, true) == MenuHit::LISTEN);
    p.room = {}; menuTouch(p, 80, 220, true); menuTouch(p, 285, 55, true); assert(p.room.plug);      // on to the Room
    menuOpen(HOME); menuTouch(p, 40, 160, true);                                    // Chat
    assert(menuTouch(p, 160, 120, true) == MenuHit::NOTHING && menuTouch(p, 160, 220, true) == MenuHit::LISTEN && menuTouch(p, 80, 220, true) == MenuHit::COPY);
    menuTouch(p, 20, 15, true); menuTouch(p, 120, 160, true);                       // Room
    p.room = {};
    assert(menuTouch(p, 215, 55, true) == MenuHit::CHANGED && !p.room.light); menuTouch(p, 215, 55, true); assert(p.room.light);
    menuTouch(p, 285, 55, true); assert(p.room.plug); menuTouch(p, 270, 90, true); assert(p.room.colour == 2);
    menuTouch(p, 300, 120, true); assert(p.room.wind() == 3); menuTouch(p, 200, 120, true); assert(!p.room.fan); menuTouch(p, 250, 150, true); assert(p.room.linked);
    menuTouch(p, 300, 184, true); assert(p.room.level() == 100); menuTouch(p, 202, 60, false); assert(p.room.level() == 50); menuTouch(p, 0, 184, false); assert(!p.room.light);
    menuTouch(p, 40, 220, true); assert(p.room.level() == 85 && p.room.linked); menuTouch(p, 300, 220, true); assert(!p.room.light && !p.room.fan);
    menuTouch(p, 20, 15, true);
    assert(menuTouch(p, 200, 160, true) == MenuHit::NOTHING);                       // Focus
    assert(menuTouch(p, 200, 110, true) == MenuHit::CHANGED && p.habits.length == 45);
    assert(menuTouch(p, 200, 110, false) == MenuHit::NOTHING);
    assert(menuTouch(p, 240, 160, true) == MenuHit::SAY && !strcmp(menuSays(), "say.focus"));
    p.focusLeft = 60;
    assert(menuTouch(p, 240, 120, true) == MenuHit::CHANGED && p.habits.drifts == 1);
    assert(menuTouch(p, 240, 160, true) == MenuHit::END_FOCUS);
    p.focusLeft = 0;
    menuTouch(p, 20, 15, true); menuTouch(p, 280, 160, true);                       // Check in
    assert(menuTouch(p, 50, 200, true) == MenuHit::NOTHING);                        // nothing to start before an answer
    assert(menuTouch(p, 50, 90, true) == MenuHit::CHANGED && p.habits.length == 15);
    assert(menuTouch(p, 250, 200, true) == MenuHit::SAY && !strcmp(menuSays(), "say.breathe"));
    menuTouch(p, 20, 15, true); menuTouch(p, 40, 210, true);                        // Mentor
    for (int x : {50, 160, 270}) { assert(menuTouch(p, x, 220, true) == MenuHit::SAY); assert(pack.cat(menuSays()) >= 0); }
    assert(menuTouch(p, 250, 180, true) == MenuHit::SAY && pack.cat(menuSays()) >= 0);
    menuTouch(p, 20, 15, true); menuTouch(p, 200, 210, true);                       // My day
    assert(menuTouch(p, 25, 58, true) == MenuHit::CHANGED && p.day.automatic);
    assert(menuTouch(p, 25, 58, false) == MenuHit::NOTHING);
    assert(menuTouch(p, 25, 58, true) == MenuHit::CHANGED && !p.day.any());
    assert(menuTouch(p, 230, 140, true) == MenuHit::CHANGED && p.day.task[1].at == 9 * 60);
    assert(menuTouch(p, 295, 140, true) == MenuHit::CHANGED && p.day.task[1].at == 9 * 60 + 15);
    for (int i = 0; i < 100; i++) menuTouch(p, 295, 140, false);                    // held: it runs
    assert(p.day.task[1].at > 12 * 60 && p.day.task[1].at % 15 == 0);
    assert(menuTouch(p, 230, 140, true) == MenuHit::CHANGED && !p.day.task[1].on());
    assert(menuTouch(p, 40, 140, true) == MenuHit::CHANGED && p.day.task[1].done == p.clock.day);
    menuTouch(p, 100, 60, true);                                                   // the next tasks
    menuTouch(p, 170, 100, true); assert(p.day.task[4].at == 9 * 60);
    menuTouch(p, 170, 100, true); assert(p.day.task[4].at == 9 * 60 - 15);
    assert(!p.moved); menuTouch(p, 170, 60, true); assert(p.moved && p.clock.minute == 10 * 60 - 1);
    p.clock.set = p.moved = false; menuTouch(p, 295, 60, true); assert(p.clock.minute == 12 * 60 && p.clock.day == FIRST_DAY + 1);     // after a power cut
    for (int i = 0; i < 2000; i++) { menuTouch(p, 170, 60, false); assert(p.clock.minute >= 0 && p.clock.minute < 1440); }
    menuTouch(p, 20, 15, true); menuTouch(p, 255, 15, true);                        // Settings
    menuTouch(p, 300, 70, true); assert(p.s.checkins == 3); menuTouch(p, 300, 120, true); assert(p.s.nudges == 2);
    menuTouch(p, 300, 220, true); assert(p.habits.goalMinutes() == 150);
    menuTouch(p, 200, 15, true);                                                   // the other half
    menuTouch(p, 110, 120, true); menuTouch(p, 0, 170, false); assert(p.s.volume == 0 && p.s.light == 80);     // a slide stays on its slider
    menuTouch(p, 300, 220, true); assert(p.habits.theme == 2);
    menuTouch(p, 10, 170, true); assert(p.s.light == 10);                         // the screen never goes fully dark
    assert(p.readings.lux == -1 && p.readings.humidity == -1 && p.readings.present == -1);
    assert(RoomReadings::toLux(0,0) == 0 && RoomReadings::toLux(0,120) == 100);
    assert(RoomReadings::toLux(0x83,0x90) == 28067);
    assert(p.readings.readAir(true, 24.6f + DOCK_WARMER_C, 51.2f));
    assert(p.readings.tenthC == 246 && p.readings.humidity == 51);
    assert(!p.readings.readAir(false, 20, 50) && p.readings.humidity == -1);
    assert(!p.readings.readAir(true, 23, 104) && !p.readings.readAir(true, NAN, 32));
    menuOpen(ROOM);
    menuTouch(p, 200, 15, true);
    assert(menuIdleMs() == 40000);
    assert(menuTouch(p, 215, 55, true) == MenuHit::NOTHING);
    menuTouch(p, 20, 15, true);
    assert(menuTouch(p, 215, 55, true) == MenuHit::CHANGED);
    menuOpen(MENTOR);
    menuTouch(p, 200, 15, true);
    assert(menuIdleMs() == 300000);
    assert(menuTouch(p,160,205,true)==MenuHit::SAY && !strcmp(menuSays(),"say.breathe"));
    menuOpen(DEBUG_STEPS);
    menuTouch(p,270,205,true); menuTouch(p,45,205,true);
    for (int i=0;i<4;++i) {
        assert(menuTouch(p,270,205,true)==MenuHit::NOTHING);
        assert(menuTouch(p,270,205,false)==MenuHit::NOTHING);
    }
    assert(menuTouch(p,270,205,true)==MenuHit::CLOSE);
    for (int t = HOME; t <= ROOM_INFO; t++) for (int x = 0; x < 320; x += 3) for (int y = 0; y < 240; y += 3) {      // any touch leaves something usable
        menuOpen(Tab(t)); menuTouch(p, x, y, true); menuTouch(p, 319 - x, y, false);
        Settings s = p.s; s.clean(); assert(!memcmp(&s, &p.s, sizeof s));
        Room r = p.room; r.clean(); assert(!memcmp(&r, &p.room, sizeof r));
        Habits h = p.habits; h.clean(); assert(!memcmp(&h, &p.habits, sizeof h));
        for (int i = 0; i < p.day.count; i++) assert(p.day.task[i].time() >= 0 && p.day.task[i].time() < 1440);
    }
    Settings s; memset(&s, 0xEE, sizeof s); s.clean(); assert(s.version == 1 && s.volume == VOLUME);
}

int main(int argc, char **argv) {
    using namespace Cloud;
    assert(validate("setpoint-1",0)==Control::Mode && validate("setpoint-1",1)==Control::Mode);
    assert(validate("setpoint-2",10)==Control::Brightness && validate("setpoint-2",100)==Control::Brightness);
    for (double v:{-1.,9.,11.5,101.,double(NAN),double(INFINITY)}) assert(validate("setpoint-2",v)==Control::Ignore);
    assert(validate("setpoint-4",0)==Control::Volume && validate("setpoint-4",100)==Control::Volume);
    for (double v:{-1.,.5,101.,double(NAN)}) assert(validate("setpoint-4",v)==Control::Ignore);
    assert(validate("setpoint-1",2)==Control::Ignore && validate("relay-1",1)==Control::Ignore);
    { // the sensors
        Sense s; s.noise = decibels(150); s.volume = 75; s.touches = 4000000000u; s.moves = 7; char m[640];
        assert(s.noise == 44 && !decibels(0) && senseTelemetry(m, sizeof m, s, 3) && strstr(m, "\"count-2\",\"value\":4000000000") && !strstr(m, "temperature-1"));
        s.dock = s.here = true; s.c = -12.34f; s.rh = 100;
        assert(senseTelemetry(m, sizeof m, s, 4000000000u) && strstr(m, "\"temperature-1\",\"value\":-12.3,") && strstr(m, "\"motion-1\",\"value\":1,"));
        cJSON *j = cJSON_Parse(m); assert(j && cJSON_GetArraySize(cJSON_GetObjectItem(j, "data")) == 7); cJSON_Delete(j);
        assert(!senseTelemetry(m, 100, s, 1) && !strstr(m, "count-5"));
        s.dated = true; s.glasses = 99; s.focus = 1440; s.streak = 65535; char big[800];                // the longest there is: it fits what cloud.cpp has
        assert(senseTelemetry(big, sizeof big, s, 4000000000u) && strstr(big, "\"count-4\",\"value\":99,") && strstr(big, "\"count-5\",\"value\":1440,") && strstr(big, "\"level-2\",\"value\":65535,"));
        j = cJSON_Parse(big); assert(j && cJSON_GetArraySize(cJSON_GetObjectItem(j, "data")) == 10); cJSON_Delete(j);
        Sense o = s; o.noise += 20; o.c += .1f; assert(!s.differs(o)); o.touches++; assert(s.differs(o));
        s.c = NAN; assert(!senseTelemetry(m, sizeof m, s, 1));
    }
    { // copy me: a 400 Hz tone between two silences comes back trimmed, louder, and higher
        std::vector<int16_t> x(32000); for (int i = 8000; i < 24000; i++) x[i] = int16_t(4000 * std::sin(i * 6.2831853 * 400 / 16000));
        const auto c = Talk::copycat(x); assert(c.size() > 16000 && c.size() < 20500 && *std::max_element(c.begin(), c.end()) > 20000);
        Talk::Player p(Talk::squeaky(c)); std::vector<int16_t> y(p.samples()); assert(p.next(y.data(), int(y.size())));
        int ups = 0; for (int i = 3000; i < 7000; i++) ups += y[i - 1] < 0 && y[i] >= 0;
        assert(std::abs(ups - 145) <= 3 && Talk::copycat({}).empty() && Talk::copycat(std::vector<int16_t>(9000, 20)).empty());
    }
    Schedule sample;
    assert(sample.due(0,SAMPLE_MS));
    sample.mark(0xfffffff0u);
    assert(!sample.due(SAMPLE_MS-17,SAMPLE_MS) && sample.due(SAMPLE_MS-16,SAMPLE_MS));
    char packet[384]{};
    assert(telemetry(packet,sizeof packet,-62,45,80,true));
    assert(strstr(packet,"\"reqID\":\"46\"") && strstr(packet,"\"value\":-62"));
    assert(strstr(packet,"analog-input-1") && strstr(packet,"percentage-1") && strstr(packet,"count-1") && strstr(packet,"level-1"));
    assert(!telemetry(packet,12,-65,45,80,false) && !telemetry(packet,sizeof packet,1,0,9,false));
    Profile profile{};
    const char *rev = "10101010-0000-0000-0000-000000000000";
    assert(decodeProfile(profile,rev,"play","Hi!") && profile.play);
    assert(!decodeProfile(profile,"bad","play","Hi!"));
    assert(!decodeProfile(profile,rev,"other","Hi!"));
    assert(!decodeProfile(profile,rev,"calm","hello\nworld"));
    assert(!decodeProfile(profile,rev,"calm",std::string(91,'a').c_str()));
    assert(decodeProfile(profile,rev,"calm",std::string(90,'a').c_str()) && !profile.play);
    motionTest();
    momentsTest();
    dayTest();
    habitsTest();
    for (int k = 0; k < 5; k++) {
        ChimePlayer p{Chime(k)};
        std::vector<int16_t> x(p.samples()); p.fill(x.data(), x.size());
        int peak = 0; for (int v : x) peak = std::max(peak, std::abs(v));
        assert(peak > 2000 && peak < 16000 && std::abs(x.back()) < 100);
    }

    if (argc == 1) {
        printf("ok: pack-independent checks passed; SKIPPED: voice-pack tests (no pack.bin path given)\n");
        return 0;
    }
    if (argc > 2) {
        fprintf(stderr, "usage: %s [voices/pack.bin]\n", argv[0]);
        return 1;
    }
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    const auto read = [&](uint32_t at, void *to, uint32_t n) { return !fseek(f, at, SEEK_SET) && fread(to, 1, n, f) == n; };
    Pack p;
    assert(p.load(read));
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    double seconds = 0;
    for (auto &c : p.clips) {                        // every clip is whole, packet by packet, and has its words
        uint32_t at = c.pos;
        assert(c.frames > 5);
        for (uint32_t k = 0; k < c.frames; k++) { uint8_t n = 0; assert(read(at, &n, 1) && n > 0); at += 1 + n; }
        assert(at + 256 <= (unsigned long)size);
        seconds += c.frames * .02;
        uint16_t n = 0; char w[256] = {};
        assert(read(c.text, &n, 2) && n > 1 && n < sizeof w && read(c.text + 2, w, n) && strlen(w) == n);
    }
    menuTest(p);
    roomTest(p);
    talkTest(p);

    std::mt19937 rng(7);
    uint32_t now = 1000;
    const Clock noon{true, FIRST_DAY + 9, 12 * 60}, unset;
    const auto cat = [&](const std::string &n) { const int c = p.cat(n); assert(c >= 0); return c; };
    const auto say = [&](const std::string &n) { return Heard{T::PHRASE, int16_t(cat(n))}; };
    const auto is = [&](const std::vector<int> &l, const std::string &n) { return !l.empty() && p.clips[l[0]].cat == cat(n); };
    const auto fresh = [&](const Clock &c = {}) { auto d = std::make_unique<Director>(p, rng); d->day.align(p.tasks()); d->day.greeted = c.day; return d; };
    std::set<std::string> heard;
    for (auto &x : p.phrases) heard.insert(p.cats[x.cat]);

    {   // anything at all, in any order, day and night: there is an answer to every word, stories stay whole, and it always lets go in the end
        auto d = fresh();
        for (int i = 0; i < 60000; i++) {
            now += rng() % 60000;
            const Clock c{rng() % 8 != 0, FIRST_DAY + now / 86400000, int(now / 60000 % 1440)};
            Heard h = {T(1 + rng() % (int(T::COUNT) - 1))};
            if (h.t == T::PHRASE || rng() % 3 == 0) h = {T::PHRASE, int16_t(p.phrases[rng() % p.phrases.size()].cat)};
            if (h.t == T::TASK) h.cat = cat("task.meal");
            if (h.t == T::TIMER) h.cat = cat("timerup");
            if (d->patience() && (h.t == T::CHECKIN || h.t == T::TIMER || h.t == T::TASK || h.t == T::NUDGE)) h = {T::SPOKE};      // these wait until she has answered, see main.cpp
            const auto l = d->react(h, now, c, rng() % 5 == 0);
            if (h.t == T::PHRASE || h.t == T::TASK || h.t == T::TIMER || h.t == T::CHECKIN) assert(!l.empty());
            int before = -1; bool more = false;
            for (int k : l) { assert(k >= 0 && more == bool(p.clips[k].flags & FOLLOWS) && (!more || k == before + 1)); more = p.clips[k].flags & GOES_ON; before = k; }
            assert(!more);
            if (h.t == T::PHRASE && p.cats[h.cat] == "say.crisis") assert(is(l, "say.crisis") && l.size() == 6 && d->card());      // from any state
            const Choices ch = d->choices();
            if (ch.left.label) { cat(ch.left.section); cat(ch.right.section); assert(d->patience()); }
            if (i % 50 == 0) { int n = 0; while (d->patience()) { d->react({T::TIMEOUT}, now += d->patience(), c); assert(++n < 10); } }
        }
    }
    {   // "I drank water" counts a glass, with or without a reminder on the screen; "copy me" needs a tap
        auto d = fresh(noon);
        assert(is(d->react(say("say.water"), now, noon), "say.water") && d->day.glasses(noon.day) == 1 && !d->day.task[d->day.find("water")].on());
        d->day.setTime(d->day.find("water"), 60, noon);
        assert(is(d->react({T::TASK, int16_t(cat("task.water"))}, now, noon), "task.water") && is(d->react(say("say.water"), now, noon), "say.water"));
        assert(d->day.glasses(noon.day) == 2 && !d->patience() && d->day.due(noon) == -1);
        d->react({T::TASK, int16_t(cat("task.water"))}, now, noon); d->react(say("say.done"), now, noon); assert(d->day.glasses(noon.day) == 3);
        d->day.setTime(d->day.find("meal"), 700, noon); d->day.setTime(d->day.find("water"), 60, noon);
        const auto l = d->react(say("say.tasks"), now, noon); assert(std::any_of(l.begin(), l.end(), [&](int k) { return p.clips[k].cat == cat("name.water"); }));
        assert(p.find("copy me") == cat("say.copy") && needsTap("copy me") && !needsTap("i drank water") && is(d->react(say("say.copy"), now, noon), "say.copy"));
    }
    {   // the numbers stay until she closes them, and it is not funny afterwards
        auto d = fresh(noon);
        d->react(say("say.crisis"), now, noon);
        for (T t : {T::SPOKE, T::POKE, T::STROKE, T::LAUGHED}) assert(is(d->react({t}, now, noon), "crisis.stay") && d->card());
        for (T t : {T::SHAKE, T::DIZZY, T::KNOCK, T::CLAP}) assert(d->react({t}, now, noon).empty() && d->card());
        d->react(say("say.okay"), now, noon); assert(!d->card());
        for (int i = 0; i < 100; i++) assert(is(d->react({i % 2 ? T::CHECKIN : T::POKE}, now += 60000, noon), "sweet"));
    }
    for (auto &c : p.cats) if (!c.compare(0, 4, "tip.")) {      // hard moments: a kind word, an idea, more ideas, and an end
        auto d = fresh(noon);
        const std::string topic = c.substr(3);
        auto l = d->react(say("say" + topic), now, noon);
        assert(l.size() == 2 && is(l, "say" + topic) && p.clips[l[1]].cat == cat(c));
        std::set<int> tips = {l[1]};
        for (int i = 0; i < 3; i++) { l = d->react(say("say.more"), now, noon); assert(is(l, c) && tips.insert(l[0]).second); }      // never the same one twice
        assert(is(d->react(say("say.more"), now, noon), "tipsend") && !d->patience());
        d->react(say("say" + topic), now, noon); assert(is(d->react(say("say.thanks"), now, noon), "glad") && !d->patience());
        d->react(say("say" + topic), now, noon); assert(d->react({T::KNOCK}, now, noon).empty() && d->patience());
    }
    for (auto &c : p.cats) if (!c.compare(0, 6, "steps.")) {    // problems: every question in order, then the offer to look in
        auto d = fresh(noon);
        std::vector<int> all;
        for (int i = 0; i < int(p.clips.size()); i++) if (p.clips[i].cat == cat(c)) all.push_back(i);
        auto l = d->react(say("say" + c.substr(5)), now, noon);
        assert(l.size() == 2 && l[1] == all[0]);
        for (size_t i = 1; i < all.size(); i++) {
            assert(d->patience() == 60000 && d->react({T::SPOKE}, now, noon).empty() && d->patience() == 6000);       // it lets her finish
            assert(d->react({i % 2 ? T::TIMEOUT : T::POKE}, now, noon) == std::vector{all[i]});
        }
        assert(is(d->react(say("say.next"), now, noon), "q.check") && is(d->react(say("say.yes"), now, noon), "y.check"));
        assert(d->due(now + 29 * 60000, noon, 0).t == T::QUIET);
        const Heard h = d->due(now + 30 * 60000, noon, 0); assert(h.t == T::TIMER && h.cat == cat("checkin"));
        d->react(say("say" + c.substr(5)), now, noon); assert(is(d->react({T::TIMEOUT}, now, noon), "glad") && !d->patience());        // she has left
    }
    {   // a reminder from the clock to the tick
        auto d = fresh(noon);
        Clock c = noon;
        assert(is(d->react(say("say.tasks"), now, c), "notasks"));
        d->day.setTime(d->day.find("medicine"), 12 * 60 + 30, c); d->day.setTime(d->day.find("meal"), 13 * 60, c);
        { const auto l = d->react(say("say.tasks"), now, c); assert(l.size() == 3 && p.clips[l[1]].cat == cat("name.medicine")); }
        assert(d->due(now, c, 0).t == T::QUIET);
        c.minute += 30;
        Heard h = d->due(now, c, 0); assert(h.t == T::TASK && h.cat == cat("task.medicine"));
        assert(is(d->react(h, now, c), "task.medicine") && d->patience() && !strcmp(d->choices().left.label, "Done"));
        assert(d->due(now, c, 0).t == T::QUIET);                                  // once
        assert(d->react({T::SPOKE}, now, c).empty() && d->react({T::LIFT}, now, c).empty() && d->patience());        // noise does not close it
        assert(is(d->react(say("say.later"), now, c), "later") && !d->patience());
        c.minute += AGAIN_MIN; h = d->due(now, c, 0); assert(h.t == T::TASK); d->react(h, now, c);
        { const auto l = d->react(say("say.done"), now, c); assert(is(l, "done") && l.size() == 2 && p.clips[l[1]].cat == cat("win.1")); }
        c.minute = 13 * 60; h = d->due(now, c, 0); assert(h.cat == cat("task.meal")); d->react(h, now, c);
        { const auto l = d->react(say("say.done"), now, c); assert(is(l, "done") && p.clips[l.back()].cat == cat("alldone")); }
        c.minute = 1439; assert(d->due(now, c, 0).t == T::QUIET);
        d->day.setTime(d->day.find("sleep"), 23 * 60, c); c.day++; c.minute = 23 * 60; assert(d->due(now, c, 0).t == T::TASK);       // her own reminders speak at night
    }
    {   // Automatic reminders wait for a suitable moment. Stop dismisses them for today.
        auto d = fresh(noon);
        d->day.startRoutineIfNew();
        Clock lunch = noon;
        lunch.minute = 750;
        assert(d->due(now, lunch, 0, false).t == T::QUIET);
        d->react(say("say.focus"), now, lunch);
        assert(d->due(now + 10, lunch, 0).t == T::QUIET);
        d->react(say("say.cancel"), now + 20, lunch);
        const Heard h = d->due(now + 30, lunch, 0);
        assert(h.t == T::TASK && h.cat == cat("task.meal"));
        d->react(h, now + 40, lunch);
        d->react(say("say.stop"), now + 50, lunch);
        lunch.minute += AGAIN_MIN;
        assert(d->due(now + 60, lunch, 0).t == T::QUIET);
    }
    {   // timers, quiet, focus, nudges
        auto d = fresh(noon);
        const uint32_t t0 = now;
        d->react(say("timer.10"), t0, noon); d->react(say("timer.5"), t0, noon);
        assert(d->due(t0 + 299999, noon, 0).t == T::QUIET && d->due(t0 + 300000, noon, 0).t == T::TIMER && d->due(t0 + 300001, noon, 0).t == T::QUIET && d->due(t0 + 600000, noon, 0).t == T::TIMER);
        assert(is(d->react(say("say.cancel"), t0, noon), "notimer"));
        d->react(say("timer.10"), t0, noon); assert(is(d->react(say("say.cancel"), t0, noon), "say.cancel") && d->due(t0 + 900000, noon, 0).t == T::QUIET);
        d->react(say("timer.5"), 0xFFFFFF00u, noon); assert(d->due(0xFFFFFFF0u, noon, 0).t == T::QUIET && d->due(299744, noon, 0).t == T::TIMER);     // after 49 days the counter starts over
        now = t0; d = fresh(noon);
        assert(!d->resting(now, noon) && d->resting(now, Clock{true, 1, 23 * 60}));
        d->react(say("say.focus"), now, noon); assert(d->resting(now + 60000, noon) && is(d->react({T::POKE}, now, noon), "focuson"));
        { const Heard h = d->due(now + FOCUS_MIN * 60000, noon, 0); assert(h.t == T::TIMER && h.cat == cat("focusdone") && !d->resting(now + FOCUS_MIN * 60000, noon)); }
        assert(d->earned == FOCUS_MIN);
        d = fresh(noon); d->focusMin = 45;                                         // no recording names 45 minutes
        assert(d->react(say("say.focus"), now, noon).empty() && d->focusing(now + 44 * 60000));
        d->react(say("timer.60"), now, noon);
        assert(is(d->react({T::FOCUSEND}, now + 10 * 60000 + 5, noon), "glad") && d->earned == 10 && !d->focusMs());
        assert(d->react({T::FOCUSEND}, now + 11 * 60000, noon).empty() && d->earned == 10);
        assert(d->due(now + 45 * 60000, noon, 0).t == T::QUIET && d->due(now + 60 * 60000, noon, 0).t == T::TIMER);     // her other timer stays
        d->earned = 0; d->react(say("say.focus"), now, noon); d->react(say("say.focus"), now + 5 * 60000, noon);        // started over
        assert(d->earned == 5 && d->due(now + 45 * 60000, noon, 0).t == T::QUIET);
        { const Heard h = d->due(now + 50 * 60000, noon, 0); assert(h.t == T::TIMER && h.cat == cat("timerup") && d->earned == 50); }
        d = fresh(noon);
        d->react(say("say.stop"), now, noon); assert(d->resting(now + QUIET_MIN * 60000 - 1, noon) && !d->resting(now + QUIET_MIN * 60000, noon));
        d = fresh(noon); d->due(now, noon, 60); int n = 0;
        for (int m = 1; m <= 600; m++) n += d->due(now + m * 60000, noon, 60).t == T::NUDGE;
        assert(n >= 9 && n <= 10);
        for (int m = 601; m <= 1200; m++) assert(d->due(now + m * 60000, Clock{true, 1, 60}, 60).t == T::QUIET);        // not at night
        now += 1200 * 60000;
    }
    {   // the first touch of the day gets a greeting, once
        for (auto [minute, name] : {std::pair{8 * 60, "morning"}, {14 * 60, "afternoon"}, {19 * 60, "evening"}, {60, "late"}}) {
            auto d = fresh(); Clock c{true, FIRST_DAY + 3, minute};
            assert(is(d->react({T::POKE}, now, c), name));
            if (minute > 60) { d->drop(); assert(!is(d->react({T::POKE}, now, c), name)); }
        }
        auto d = fresh(); assert(is(d->start(unset), "boot")); d->day.setTime(0, 600, unset); assert(d->start(unset).size() == 2);      // says that it needs the time
    }
    {   // questions end, and no line comes round again before its list is used up, not even over a restart
        auto d = fresh(noon); int asked = 0; std::set<int> seen; size_t cheers = 0;
        for (auto &c : p.clips) cheers += c.cat == cat("cheer");
        for (int i = 0; i < 1500; i++) {
            const auto l = d->react({T::CHECKIN}, now += 60000, noon);
            const std::string s = p.cats[p.clips[l[0]].cat];
            assert(s != "q.slept" && s != "q.break");                                                // that is a question for the morning
            if (s == "cheer" && seen.size() < cheers) assert(seen.insert(l[0]).second);
            if (s[1] != '.') { assert(!d->patience()); continue; }
            asked++;
            const auto a = d->react(i % 3 == 0 ? say("say.yes") : i % 3 == 1 ? say("say.no") : Heard{T::SPOKE}, now, noon);
            assert(is(a, i % 3 == 0 ? "y" + s.substr(1) : i % 3 == 1 ? "n" + s.substr(1) : "ask.else") && !d->patience());
            if (i % 7 == 0) { const Memory m = d->memory; const auto u = d->used; d = fresh(noon); d->recall(m, u); }
        }
        assert(asked > 150 && seen.size() == cheers);
        Memory other = d->memory; other.pack++; other.wins = 9; auto e = fresh(); e->recall(other, d->used);        // other voices: the count stays, the used lines don't
        assert(e->memory.wins == 9 && !*std::max_element(e->used.begin(), e->used.end()));
    }
    {   // talk that is not meant for it stays without an answer; a tap or its name opens a conversation, nothing else does
        for (T t : {T::SPOKE, T::LOUD, T::WHISPER, T::LAUGHED}) { auto d = fresh(noon); d->day.greeted = 0; assert(d->react({t}, now, noon).empty() && d->react({t}, now, noon, true).empty() && !d->listen); }
        for (T t : {T::POKE, T::TOP}) { auto d = fresh(noon); assert(d->react({t}, now, noon).empty() && d->listen); }
        { auto d = fresh(noon); assert(is(d->react({T::PHRASE, int16_t(p.find("hey ghost"))}, now, noon), "say.ghost") && d->listen); }
        for (auto &x : p.phrases) if (p.cats[x.cat] != "say.ghost") { auto d = fresh(noon); d->react({T::PHRASE, int16_t(x.cat)}, now, noon); assert(!d->listen); }
        for (T t : {T::KNOCK, T::STROKE, T::LIFT, T::CLAP, T::ARRIVE, T::CHECKIN, T::UNHEARD}) { auto d = fresh(noon); d->react({t}, now, noon); assert(!d->listen); }
        { auto d = fresh(noon); assert(is(d->react({T::UNHEARD}, now, noon), "unheard")); d->react(say("say.focus"), now, noon); d->react({T::POKE}, now, noon); assert(!d->listen); }
        { auto d = fresh(noon); d->setPlay(true); d->react({T::POKE}, now, noon); assert(!d->listen); }
    }
    {   // after a whole session: a break, if she likes. Not after one that she ended, and not after a kitchen timer
        auto d = fresh(noon);
        d->react(say("say.focus"), now, noon);
        const uint32_t end = now + FOCUS_MIN * 60000;
        auto l = d->react(d->due(end, noon, 0), end, noon);
        assert(l.size() == 2 && is(l, "focusdone") && p.clips[l[1]].cat == cat("q.break") && !strcmp(d->choices().left.label, "Yes"));
        assert(is(d->react(say("say.yes"), end, noon), "y.break"));
        const Heard h = d->due(end + BREAK_MIN * 60000, noon, 0); assert(h.t == T::TIMER && h.cat == cat("breakover"));
        l = d->react(h, end + BREAK_MIN * 60000, noon); assert(l.size() == 1 && !d->patience());
        d->react(say("timer.5"), now, noon); assert(d->react(d->due(now + 300000, noon, 0), now, noon).size() == 1);
    }
    for (const char *k : {"say.crisis", "say.lonely", "say.sad", "say.problem", "say.breathe", "say.tasks", "timer.10", "say.done", "say.later", "say.stop"}) assert(heard.count(k));
    {
        Director ghost(p, rng);
        Clock clock{};
        assert(is(ghost.react(say("play.boot"), 1, clock), "play.boot") && ghost.playful);
        for (int k=1; k<=5; ++k)
            assert(is(ghost.react({T::POKE}, k*1000, clock), k==3 ? "play.again" : k==5 ? "play.rage" : "play.poke"));
        assert(is(ghost.react({T::KNOCK}, 5100, clock), "play.knock"));
        assert(is(ghost.react(say("play.ball"), 5200, clock), "play.ball"));
        ghost.react(say("say.focus"), 5300, clock);
        assert(is(ghost.react({T::POKE}, 5400, clock), "focuson"));
        assert(!ghost.available(5500, clock));
        ghost.react(say("glad"), 5600, clock);
        assert(!ghost.playful);
        ghost.setPlay(true);
        ghost.react(say("say.crisis"), 6000, clock);
        assert(ghost.card() && !ghost.available(6100, clock));
        assert(is(ghost.react({T::POKE}, 6200, clock), "crisis.stay"));
    }
    printf("ok: %zu lines, %zu phrases, %.0f s of talk\n", p.clips.size(), p.phrases.size(), seconds);
}
