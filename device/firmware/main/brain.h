// What to say next, and the voice pack. Plain C++, no ESP headers, tested on a PC.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "day.h"
#include "face.h"
#include "settings.h"

enum : uint8_t { GOES_ON = 1, FOLLOWS = 2 };       // Clip::flags: the next clip belongs to this one / this one to the previous
struct Clip { uint8_t cat, mood, flags, spare; uint32_t pos, frames, text; };
static_assert(sizeof(Clip) == 16, "must match make_voices.py");
constexpr int FRAME = 320;                         // the sound is Opus: per 20 ms at 16 kHz one byte for the size, then the packet

struct Pack {
    std::vector<std::string> cats;
    struct Phrase { std::string text; int cat; };
    std::vector<Phrase> phrases;
    std::vector<Clip> clips;

    using Read = std::function<bool(uint32_t pos, void *to, uint32_t n)>;
    bool load(const Read &read) {
        struct { char magic[4]; uint16_t version, rate; uint32_t cats, phrases, clips; } h;
        if (!read(0, &h, sizeof h) || memcmp(h.magic, "CALM", 4) || h.version != 1 || h.rate != 16000) return false;
        if (h.cats > 250 || h.phrases > 400 || !h.clips || h.clips > 5000) return false;
        uint32_t at = sizeof h;
        for (uint32_t i = 0; i < h.cats; i++, at += 16) {
            char c[17] = {};
            if (!read(at, c, 16)) return false;
            cats.push_back(c);
        }
        for (uint32_t i = 0; i < h.phrases; i++, at += 64) {
            struct { char text[62]; uint16_t cat; } p;
            if (!read(at, &p, sizeof p) || p.cat >= h.cats) return false;
            p.text[61] = 0;
            phrases.push_back({p.text, p.cat});
        }
        clips.resize(h.clips);
        if (!read(at, clips.data(), h.clips * sizeof(Clip))) return false;
        if (clips.back().flags & GOES_ON) return false;
        return std::all_of(clips.begin(), clips.end(), [&](const Clip &c) { return c.cat < h.cats && c.mood < MOOD_COUNT; });
    }
    int cat(const std::string &name) const {
        for (size_t i = 0; i < cats.size(); i++) if (cats[i] == name) return i;
        return -1;
    }
    int find(const std::string &text) const {      // the section of a phrase, or -1
        for (auto &p : phrases) if (p.text == text) return p.cat;
        return -1;
    }
    std::vector<std::string> tasks() const {       // the [task.xyz] sections
        std::vector<std::string> all;
        for (auto &c : cats) if (!c.compare(0, 5, "task.")) all.push_back(c.substr(5));
        return all;
    }
};

enum class Trigger : uint8_t {
    QUIET, SPOKE, LOUD, PHRASE, POKE, TOP, STROKE, SHAKE, LIFT, DIZZY, UPSIDE, LYING, MUTED, UNMUTED, HOT, COLD, ARRIVE, LEAVE,
    KNOCK, PUTDOWN, CARRY, CROOKED, CLAP, WHISPER, LAUGHED,
    FOCUSEND,   // she ends the focus session early
    CHECKIN,    // nothing happened for a while
    TASK,       // a reminder from My Day; cat: its section
    TIMER,      // a timer has run out; cat: what to say
    NUDGE,      // water, stretching
    BREATHED,   // the breathing is over
    UNHEARD,    // she said something in a conversation, but it could not make it out
    TIMEOUT,    // it waited for her long enough, see Director::patience()
    COUNT
};
struct Heard { Trigger t = Trigger::QUIET; int16_t cat = -1; };       // cat: with PHRASE the section of the phrase

struct Memory { uint32_t pack = 0, wins = 0; };    // kept over a restart, besides which lines it has used
struct Choice { const char *label = nullptr, *section = nullptr; };   // a button, and the phrase it stands for
struct Choices { Choice left, right; };

// These single words only count in a conversation: they turn up in any talk between colleagues.
inline bool needsTap(const char *text) {
    for (const char *w : {"sad", "lonely", "anxious", "stressed", "angry", "tired", "stuck", "focus", "breathe", "motivate", "time", "help", "joke", "story",
                          "light", "lights", "fan", "faster", "slower", "copy me"}) if (!strcmp(text, w)) return true;
    return false;
}

// Picks lines. Lines not heard yet go first, then the ones heard longest ago.
class Director {
public:
    Day day;                                       // the caller keeps this up to date and saves it
    Memory memory;
    bool playful = false;
    int focusMin = FOCUS_MIN;                      // how long the next session is
    int earned = 0;                                // focus minutes to write down; the caller takes them and sets this to 0
    bool listen = false;                           // a conversation begins; the caller takes this and sets it to false
    void setPlay(bool on) { playful = on; pokes = 0; }
    bool available(uint32_t now, const Clock &c) const {
        return mode == NONE && !resting(now, c) && !left(tender, now);
    }
    std::vector<uint16_t> used;                    // per clip: when it was last said, 0 for never

    Director(const Pack &p, std::function<uint32_t()> rnd) : used(p.clips.size()), pack(p), random(std::move(rnd)) { memory.pack = print(); }

    // Picks up where it left off, unless the voices have changed since.
    void recall(const Memory &m, const std::vector<uint16_t> &u) {
        const uint32_t now = memory.pack;
        memory = m; memory.pack = now;
        if (m.pack == now && u.size() == used.size() && !u.empty()) { used = u; clock = *std::max_element(used.begin(), used.end()); }
    }
    std::vector<int> start(const Clock &c) {
        std::vector<int> all;
        add(all, c.set ? greet(c) : pick("boot"));
        if (!c.set && !day.automatic && day.any()) add(all, pick("noclock"));
        return all;
    }

    // It wants something from her: how long it waits before react(TIMEOUT) is due. 0: it wants nothing.
    uint32_t patience() const {
        switch (mode) {
            case ASK: return 12000;
            case OFFER: return 15000;
            case STEPS: return spoke ? 6000 : 60000;              // room to think, and to finish a sentence
            case REMIND: return 30000;
            case CARD: return 180000;
            default: return 0;
        }
    }
    Choices choices() const {
        switch (mode) {
            case ASK: return {{"Yes", "say.yes"}, {"No", "say.no"}};
            case OFFER: return {{"Another", "say.more"}, {"Thanks", "say.thanks"}};
            case STEPS: return {{"Next", "say.next"}, {"Stop", "say.stop"}};
            case REMIND: return {{"Done", "say.done"}, {"Later", "say.later"}};
            default: return {};
        }
    }
    bool card() const { return mode == CARD; }     // the helpline numbers stay on the screen
    bool listening() const { return mode == STEPS; }
    void drop() { mode = NONE; }                   // the menu was opened: whatever was open is over
    // No check-ins and no small talk: night, a focus session, or she asked for quiet.
    bool resting(uint32_t now, const Clock &c) const { return c.night() || left(focus, now) || left(hush, now); }
    bool focusing(uint32_t now) const { return left(focus, now); }
    uint32_t focusFrom() const { return focus.from; }
    uint32_t focusMs() const { return focus.ms; }  // 0: no session

    // Called all the time: is a reminder, a timer or a nudge due?
    Heard due(uint32_t now, const Clock &c, uint32_t nudgeMin, bool present = true) {
        if (focus.ms && !left(focus, now)) earned += focus.ms / 60000;
        for (Span *s : {&focus, &hush, &tender}) if (s->ms && !left(*s, now)) s->ms = 0;
        if (const int i = day.due(c, present && available(now, c)); i >= 0) {
            day.ring(i, c);
            if (const int k = pack.cat(std::string("task.") + day.task[i].name); k >= 0) return {Trigger::TASK, int16_t(k)};
        }
        for (size_t i = 0; i < timers.size(); i++) if (!left(timers[i].span, now)) {
            const Heard h = {Trigger::TIMER, int16_t(timers[i].cat)};
            offerBreak = timers[i].focus;
            timers.erase(timers.begin() + i);
            return h;
        }
        if (!nudgeMin || resting(now, c)) nudgedAt = now;
        else if (now - nudgedAt >= nudgeMin * 60000) { nudgedAt = now; return {Trigger::NUDGE}; }
        return {};
    }

    // The clips to play now, one straight after the other. Nothing at all: only a look, see look().
    std::vector<int> react(Heard h, uint32_t now, const Clock &c, bool asleep = false) {
        std::vector<int> all;
        for (int x : choose(h, now, c, asleep)) add(all, x);
        return all;
    }
    Mood look(Trigger why) const {
        if (mode == STEPS || mode == CARD) return CARE;           // listening
        return why == Trigger::STROKE ? LOVE : why == Trigger::CLAP || why == Trigger::LAUGHED ? LAUGH : why == Trigger::KNOCK || why == Trigger::LIFT ? SURPRISED : HAPPY;
    }

private:
    enum Mode : uint8_t { NONE, ASK, OFFER, STEPS, REMIND, CARD };
    unsigned pokes = 0;
    uint32_t lastPoke = 0;
    struct Span { uint32_t from = 0, ms = 0; };
    struct Timer { Span span; int cat; bool focus = false; };
    static bool left(const Span &s, uint32_t now) { return s.ms && now - s.from < s.ms; }
    static constexpr int ANY = 0xFF;

    void add(std::vector<int> &all, int c) const {
        if (c < 0) return;
        all.push_back(c);
        while (pack.clips[c].flags & GOES_ON) all.push_back(++c);
    }
    void timer(uint32_t now, int minutes, const char *say) {
        if (timers.size() >= 8) timers.erase(timers.begin());
        timers.push_back({{now, uint32_t(minutes) * 60000}, pack.cat(say)});
    }

    // Stops a session. The whole minutes so far still count.
    void endFocus(uint32_t now) {
        if (!focus.ms) return;
        earned += std::min(now - focus.from, focus.ms) / 60000;
        timers.erase(std::remove_if(timers.begin(), timers.end(), [&](const Timer &t) { return t.focus; }), timers.end());
        focus = {};
    }

    std::vector<int> choose(Heard h, uint32_t now, const Clock &c, bool asleep) {
        const Trigger why = h.t;
        const std::string said = why == Trigger::PHRASE && h.cat >= 0 ? pack.cats[h.cat] : "";
        const auto is = [&](std::initializer_list<const char *> any) { return std::any_of(any.begin(), any.end(), [&](const char *s) { return said == s; }); };
        const bool talk = why == Trigger::SPOKE || why == Trigger::LOUD || why == Trigger::WHISPER || why == Trigger::LAUGHED;
        const bool touched = why == Trigger::POKE || why == Trigger::TOP;
        if (why == Trigger::QUIET) return {};

        // ---- She may be in danger. Always the same words, whatever else is going on.
        if (said == "say.crisis") { mode = CARD; tender = {now, 6 * 3600000}; return {pickCat(h.cat)}; }
        if (mode == CARD) {
            if (why == Trigger::TIMEOUT) { mode = NONE; return {}; }
            if (talk || touched || why == Trigger::STROKE) return {pick("crisis.stay")};
            if (why != Trigger::PHRASE && why != Trigger::TASK) return {};    // no small talk now
            mode = NONE;
        }

        // ---- What it was waiting for
        const Mode was = mode;
        mode = NONE;
        if (why == Trigger::TASK) { mode = REMIND; open = h.cat; return {pickCat(h.cat)}; }
        if (why == Trigger::TIMER) {
            if (!std::exchange(offerBreak, false)) return {pickCat(h.cat)};
            mode = ASK; open = pack.cat("q.break");
            return {pickCat(h.cat), pickCat(open)};
        }
        // A bump or a noise does not close an open question or reminder.
        const bool answers = why == Trigger::PHRASE || why == Trigger::TIMEOUT || touched || talk;
        if (was != NONE && (!answers || (was == REMIND && talk))) { mode = was; return {}; }
        if (was == REMIND) {
            const int i = day.find(pack.cats[open].substr(5));
            if (why == Trigger::TIMEOUT || i < 0) return {};                  // day.ring() has planned the next one
            if (is({"say.done", "say.yes", "say.okay", "say.thanks"}) || (said == "say.water" && day.task[i].repeats())) {
                day.tick(i, true, c);
                std::vector<int> all = {pick(said == "say.water" ? said : "done")};
                if (const int w = pick("win." + std::to_string(++memory.wins)); w >= 0) all.push_back(w);
                if (!day.task[i].repeats() && day.allDone(c.day)) all.push_back(pick("alldone"));
                return all;
            }
            if (day.isAuto(i) && is({"say.no", "say.stop"})) return {pick("glad")};
            if (is({"say.later", "say.no", "say.wait", "say.stop"})) { day.later(i, c); return {pick("later")}; }
            if (touched) { mode = REMIND; return {pickCat(open)}; }           // say that again
        }
        if (was == ASK) {
            const std::string topic = pack.cats[open].substr(1);              // q.eaten, y.eaten, n.eaten
            if (why == Trigger::TIMEOUT) return {};
            if (is({"say.yes", "say.okay", "say.done"})) { if (topic == ".check") timer(now, 30, "checkin"); if (topic == ".break") timer(now, BREAK_MIN, "breakover"); return {pick("y" + topic)}; }
            if (is({"say.no", "say.later"})) return {pick("n" + topic)};
            if (talk) return {pick("ask.else")};
        }
        if (was == OFFER) {
            if (why == Trigger::TIMEOUT) return {};
            if (is({"say.more", "say.yes", "say.next", "say.again"})) {
                if (++given > 4) return {pick("tipsend")};
                mode = OFFER;
                return {pickCat(open)};
            }
            if (is({"say.thanks", "say.no", "say.okay", "say.done", "say.stop"})) return {pick("glad")};
            if (talk) { mode = OFFER; return {}; }
        }
        if (was == STEPS) {
            if (talk) { mode = STEPS; spoke = true; return {}; }              // it listens until she stops
            if (is({"say.stop", "say.no"})) return {pick("glad")};
            if (why == Trigger::TIMEOUT && !spoke) return {pick("glad")};     // she has wandered off
            if (why == Trigger::TIMEOUT || touched || is({"say.next", "say.okay", "say.yes", "say.done", "say.more"})) return {step()};
        }
        if (why == Trigger::TIMEOUT) return {};
        if (why == Trigger::FOCUSEND) { if (!left(focus, now)) return {}; endFocus(now); return {pick("glad")}; }

        // ---- What she asks for
        if (said == "glad") { setPlay(false); return {pick("glad")}; } // "calm mode"
        if (said == "play.boot" || said == "play.ball") {
            if (!available(now,c)) return {pick("sweet")};
            if (said == "play.boot") setPlay(true);
            return {pickCat(h.cat)};
        }
        if (why == Trigger::PHRASE) {
            if (said == "say.ghost") listen = true;
            if (said == "say.stop" || said == "say.focus") pokes = 0;
            return answer(h.cat, said, now, c);
        }

        // ---- The first hello of the day
        const bool meets = touched || why == Trigger::STROKE || why == Trigger::ARRIVE || why == Trigger::LIFT || why == Trigger::KNOCK || why == Trigger::CHECKIN;
        if (touched && !left(focus, now) && !(playful && !asleep && available(now, c))) listen = true;
        if (meets && c.set && !c.night() && day.greeted != c.day) return {greet(c)};
        if (why == Trigger::CHECKIN) return {idle(now, c)};
        if (asleep && (touched || why == Trigger::STROKE || why == Trigger::KNOCK) && random() % 2) return {pick("wake")};
        if (playful && !asleep && available(now,c)) {
            if (touched) {
                pokes = now - lastPoke < 25000 ? pokes + 1 : 1;
                lastPoke = now;
                if (pokes >= 5) { pokes = 0; return {pick("play.rage")}; }
                return {pick(pokes == 3 ? "play.again" : "play.poke")};
            }
            switch (why) {
                case Trigger::SHAKE: return {pick("play.shake")};
                case Trigger::STROKE: pokes = 0; return {pick("play.stroke")};
                case Trigger::LIFT: return {pick("play.lift")};
                case Trigger::DIZZY: return {pick("play.dizzy")};
                case Trigger::UPSIDE: return {pick("play.upside")};
                case Trigger::KNOCK: return {pick("play.knock")};
                case Trigger::PUTDOWN: return {pick("play.putdown")};
                case Trigger::CARRY: return {pick("play.carry")};
                case Trigger::CROOKED: return {pick("play.crooked")};
                case Trigger::CLAP: return {pick("play.clap")};
                default: break;
            }
        }
        switch (why) {
            case Trigger::POKE: case Trigger::TOP: {
                if (left(tender, now)) return {pick("sweet")};
                if (left(focus, now)) return {pick("focuson")};
                if (c.night()) return {pick("late")};
                return {};                                                // it listens instead
            }
            case Trigger::STROKE: return random() % 4 ? std::vector{pick("stroke")} : std::vector<int>{};
            case Trigger::NUDGE: return {pick("nudge")};
            case Trigger::BREATHED: return {pick("breathed")};
            case Trigger::UNHEARD: return {pick("unheard")};
            case Trigger::SHAKE: return {pick("shake")};
            case Trigger::LIFT: return {pick("lift")};
            case Trigger::DIZZY: return {pick("dizzy")};
            case Trigger::UPSIDE: return {pick("upside")};
            case Trigger::MUTED: return {pick("muted")};
            case Trigger::UNMUTED: return {pick("unmuted")};
            case Trigger::HOT: return {pick("hot")};
            case Trigger::COLD: return {pick("cold")};
            case Trigger::ARRIVE: return {pick("arrive")};
            case Trigger::LEAVE: return {pick("leave")};
            case Trigger::KNOCK: return {pick("knock")};
            case Trigger::CARRY: return {pick("carry")};
            case Trigger::CLAP: return {pick("clap")};
            default: return {};                    // put down, crooked, lying: not worth a word. Talk: not meant for it
        }
    }

    std::vector<int> answer(int cat, const std::string &said, uint32_t now, const Clock &c) {
        if (said == "say.stop") { hush = {now, QUIET_MIN * 60000}; return {pickCat(cat)}; }
        if (said == "say.focus") {
            endFocus(now);
            // The recordings say "twenty five minutes": any other length starts without a word and ends like a timer.
            const bool usual = focusMin == FOCUS_MIN;
            focus = {now, uint32_t(focusMin) * 60000};
            timer(now, focusMin, usual ? "focusdone" : "timerup");
            timers.back().focus = true;
            return usual ? std::vector{pickCat(cat)} : std::vector<int>{};
        }
        if (said == "say.cancel") {
            const bool any = !timers.empty() || left(focus, now);
            endFocus(now);
            timers.clear(); hush = {};
            return {any ? pickCat(cat) : pick("notimer")};
        }
        if (!said.compare(0, 6, "timer.")) { timer(now, std::max(1, atoi(said.c_str() + 6)), "timerup"); return {pickCat(cat)}; }
        if (said == "say.tasks") {
            if (!day.any()) return {pick("notasks")};
            if (day.allDone(c.day)) return {pick("alldone")};
            std::vector<int> all = {pickCat(cat)};
            for (int i = 0; i < day.count; i++) if (day.task[i].on() && (day.task[i].repeats() || day.task[i].done != c.day)) all.push_back(pick(std::string("name.") + day.task[i].name));
            return all;
        }
        if (said == "say.water") { if (const int i = day.find("water"); i >= 0) day.tick(i, true, c); return {pickCat(cat)}; }      // also without a reminder
        if (said == "say.time") return {c.set ? pickCat(cat) : pick("noclock")};
        if (said == "say.hello") return {c.set && !c.night() ? greet(c) : pickCat(cat)};
        if (said == "say.again") return {pickCat(lastTold >= 0 ? lastTold : pack.cat("cheer"))};
        if (said == "say.more") return {idle(now, c)};
        if (said == "say.cheer") return {pick("cheer")};
        // Something is wrong: a kind word and a first step, then more ideas, or questions one by one.
        const std::string topic = said.substr(std::min<size_t>(3, said.size()));                 // ".sad"
        if (const int k = pack.cat("steps" + topic); k >= 0) { mode = STEPS; open = k; at = 0; return {pickCat(cat), step()}; }
        if (const int k = pack.cat("tip" + topic); k >= 0) { mode = OFFER; open = k; given = 1; return {pickCat(cat), pickCat(k)}; }
        if (said == "say.joke" || said == "say.story" || said == "say.fact") lastTold = cat;
        return {pickCat(cat)};
    }

    // The next question of [steps.xyz], in the order of lines.txt. After the last one it offers to look in later.
    int step() {
        int n = 0;
        for (size_t i = 0; i < pack.clips.size(); i++) if (pack.clips[i].cat == open && !(pack.clips[i].flags & FOLLOWS) && n++ == at) {
            at++; spoke = false; mode = STEPS;
            return i;
        }
        mode = ASK; open = pack.cat("q.check");
        return pickCat(open);
    }
    int greet(const Clock &c) {
        if (!c.night()) day.greeted = c.day;
        return pick(c.night() ? "late" : c.minute < 12 * 60 ? "morning" : c.minute < 17 * 60 ? "afternoon" : "evening");
    }
    // A question for her: "q." and a topic. Takes the one it asked longest ago.
    int ask(const Clock &c) {
        int best = -1, n = 0;
        for (size_t i = 0; i < pack.clips.size(); i++) {
            const std::string &s = pack.cats[pack.clips[i].cat];
            if (s.compare(0, 2, "q.") || s == "q.check" || s == "q.break" || pack.clips[i].flags & FOLLOWS) continue;
            if (s == "q.slept" && (!c.set || c.minute >= 12 * 60)) continue;
            if (best < 0 || used[i] < used[best]) { best = i; n = 1; }
            else if (used[i] == used[best] && random() % ++n == 0) best = i;
        }
        if (best < 0) return pick("cheer");
        mode = ASK; open = pack.clips[best].cat;
        used[best] = tickUsed();
        return best;
    }
    int idle(uint32_t now, const Clock &c) {
        if (left(tender, now)) return pick("sweet");
        const int r = random() % 20;
        if (r < 8) return pick("cheer");
        if (r < 12) return ask(c);
        if (r < 14) return pick("people");
        if (r < 16) { lastTold = pack.cat(r == 14 ? "say.joke" : "say.fact"); return pickCat(lastTold); }
        return pick("sweet");
    }

    const Pack &pack;
    std::function<uint32_t()> random;
    Mode mode = NONE;
    int open = -1;                                 // the section that is being asked, offered, gone through or reminded of
    int given = 0, at = 0;                         // tips given; next step
    bool spoke = false;                            // she has said something to this step
    Span focus, hush, tender;                      // tender: after a hard moment, no jokes and no questions
    std::vector<Timer> timers;
    uint32_t nudgedAt = 0;
    bool offerBreak = false;                       // a focus session has just run its full time
    int lastTold = -1;                             // what "again" repeats
    uint16_t clock = 0;

    uint32_t print() const { return pack.clips.empty() ? 0 : pack.clips.size() * 2654435761u ^ pack.clips.back().pos ^ pack.clips[pack.clips.size() / 2].pos << 7; }
    int pick(const std::string &name) { return pickCat(pack.cat(name)); }
    int pickCat(int cat) {
        if (cat < 0) return -1;
        std::vector<int> can;
        for (size_t i = 0; i < pack.clips.size(); i++) if (pack.clips[i].cat == cat && !(pack.clips[i].flags & FOLLOWS)) can.push_back(i);
        if (can.empty()) return -1;
        size_t n = std::count_if(can.begin(), can.end(), [&](int i) { return !used[i]; });
        std::sort(can.begin(), can.end(), [&](int a, int b) { return used[a] < used[b]; });
        if (!n) n = std::max<size_t>(1, can.size() / 3);
        const int c = can[random() % n];
        used[c] = tickUsed();
        return c;
    }
    uint16_t tickUsed() {
        if (clock == 65535) {                      // the counter is full: forget the older half
            for (auto &u : used) u = u > 32768 ? u - 32768 : u ? 1 : 0;
            clock = 32767;
        }
        return ++clock;
    }
};
