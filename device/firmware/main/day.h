// Tasks and their reminders. Plain C++, tested on a PC. Saved on the box as it is.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "config.h"

constexpr int MAX_TASKS = 12;
constexpr uint32_t FIRST_DAY = 20000;              // days are only counted, so that ticks end at midnight; the date does not matter

// One bounded line from the updater, in local seconds since 1970.
struct UsbTime {
    char line[19]{};
    unsigned used = 0;
    uint32_t feed(char ch) {
        if (ch != '\n') {
            if (used < sizeof line) line[used++] = ch;
            return 0;
        }
        const unsigned n = used;
        used = 0;
        if (n != 18 || memcmp(line, "G21TIME ", 8)) return 0;
        uint64_t seconds = 0;
        for (int i = 8; i < 18; ++i) {
            if (line[i] < '0' || line[i] > '9') return 0;
            seconds = seconds * 10 + line[i] - '0';
        }
        return seconds >= FIRST_DAY * 86400u && seconds < 4102444800u ? uint32_t(seconds) : 0;
    }
};

struct Clock {
    bool set = false;                              // false: the power was cut and nobody has set the time yet
    uint32_t day = FIRST_DAY;
    int minute = 0;                                // since midnight
    uint32_t stamp() const { return day * 1440 + minute; }
    bool night() const { return set && (minute >= NIGHT_FROM * 60 || minute < NIGHT_TO * 60); }
};

struct Task {
    char name[12] = {};
    int16_t at = ~(9 * 60);                        // minute of the day; when off, ~ of the time it had
    uint16_t tries = 0;
    uint32_t done = 0, quiet = 0, rang = 0;        // days: ticked, no more reminders, last reminder
    uint32_t snooze = 0;                           // not before this Clock::stamp()
    bool on() const { return at >= 0; }
    int time() const { return at >= 0 ? at : ~at; }
    // Water comes back: then `at` is every how many minutes, `snooze` when next, `done` the day of the last glass and `quiet` the glasses of that day.
    bool repeats() const { return !strcmp(name, "water"); }
    unsigned glasses(uint32_t today) const { return repeats() && done == today ? quiet : 0; }
};

// Keep the original NVS record readable when upgrading a box in place.
struct SavedDayV1 {
    uint32_t version = 1, day = FIRST_DAY, greeted = 0;       // day: the last one seen
    int32_t count = 0;
    Task task[MAX_TASKS];
};

struct Day : SavedDayV1 {
    uint32_t automatic = 0;  // bit per task, remapped by name when the voice pack changes

    bool isAuto(int i) const { return (automatic & (1u << i)) != 0; }

    void routine(bool enable, const Clock &c, bool defaultsOnly = false) {
        if (!enable) {
            for (int i = 0; i < count; ++i)
                if (isAuto(i)) setTime(i, ~task[i].time(), c);
            return;
        }
        const auto add = [&](const char *name, int at) {
            const int i = find(name);
            if (i < 0 || task[i].on() || (defaultsOnly && task[i].at != Task{}.at)) return;
            const uint32_t quiet = task[i].quiet;
            setTime(i, at, c);
            if (defaultsOnly) task[i].quiet = quiet;
            automatic |= 1u << i;
        };
        add("meal", 12 * 60 + 30);
        add("walk", 17 * 60 + 30);
        add("tidy", 20 * 60 + 30);
    }

    void startRoutineIfNew() {
        if (version != 1) return;
        routine(true, {}, true);
        version = 2;
    }

    // The tasks are the [task.xyz] sections of lines.txt. Keeps the times of those that are still there.
    void align(const std::vector<std::string> &names) {
        Day old = *this;
        if ((version != 1 && version != 2) || count < 0 || count > MAX_TASKS) old = {};
        *this = {};
        version = old.version;
        day = std::max(old.day, FIRST_DAY); greeted = old.greeted;
        for (auto &n : names) {
            if (count == MAX_TASKS) break;
            Task &t = task[count++];
            for (int i = 0; i < old.count; i++) if (!strncmp(old.task[i].name, n.c_str(), sizeof t.name - 1)) {
                t = old.task[i];
                if (t.time() < 0 || t.time() >= 1440) t = {};
                if (old.isAuto(i) && t.on()) automatic |= 1u << (count - 1);
            }
            memset(t.name, 0, sizeof t.name);
            strncpy(t.name, n.c_str(), sizeof t.name - 1);
            if (t.repeats() && (t.time() < WATER_STEP || t.time() > WATER_MAX)) {      // it used to be a time of day
                t.at = t.on() ? WATER_MIN : ~WATER_MIN;
                t.tries = 0; t.done = t.quiet = t.rang = t.snooze = 0;
            }
        }
    }
    int find(const std::string &name) const {
        for (int i = 0; i < count; i++) if (name == task[i].name) return i;
        return -1;
    }

    // Which task to remind of now, -1 for none.
    int due(const Clock &c, bool allowAuto = true) const {
        if (!c.set) return -1;
        for (int i = 0; i < count; i++) {
            const Task &t = task[i];
            if (t.repeats()) {                     // waits for a good moment instead of being skipped; a clock set back must not silence it
                if (t.on() && allowAuto && !c.night() && (c.stamp() >= t.snooze || t.snooze - c.stamp() > WATER_MAX)) return i;
                continue;
            }
            if (!t.on() || t.done == c.day || t.quiet == c.day || c.minute < t.at || c.stamp() < t.snooze) continue;
            if (isAuto(i)) {
                if (!allowAuto || c.night()) continue;
                // No backlog after a power cut. Only an explicit "Later" extends the window.
                const uint32_t at = t.rang == c.day ? t.snooze : c.day * 1440 + t.at;
                if (c.stamp() < at + 15) return i;
            } else if (c.minute - t.at < LATE_MIN || t.rang == c.day) return i;
        }
        return -1;
    }
    // It has reminded her: when nothing comes back it asks again later, a few times.
    void ring(int i, const Clock &c) {
        Task &t = task[i];
        t.tries = t.rang == c.day ? t.tries + 1 : 1;
        t.rang = c.day;
        t.snooze = c.stamp() + AGAIN_MIN;
        if (t.repeats()) {
            if (t.tries >= ASK_TIMES) { t.tries = 0; t.snooze = c.stamp() + t.at; }
            return;
        }
        if (isAuto(i) || t.tries >= ASK_TIMES) t.quiet = c.day;
    }
    void later(int i, const Clock &c) { Task &t = task[i]; t.tries = 0; if (!t.repeats()) t.quiet = 0; t.rang = c.day; t.snooze = c.stamp() + AGAIN_MIN; }
    void tick(int i, bool done, const Clock &c) {
        if (Task &t = task[i]; t.repeats()) {      // had some: the next one from now
            t.quiet = std::min(t.glasses(c.day) + 1, 99u); t.done = c.day;
            t.tries = 0; t.snooze = c.stamp() + t.time();
            return;
        }
        task[i].done = done ? c.day : 0;
        if (!done && c.minute >= task[i].time()) task[i].quiet = c.day;       // taken back late: don't ring at once
    }
    void setTime(int i, int at, const Clock &c) {
        automatic &= ~(1u << i); // a hand-edited time belongs to the user
        Task &t = task[i];
        t.at = at; t.tries = 0; t.snooze = 0; t.rang = 0;
        if (t.repeats()) { t.snooze = c.stamp() + t.time(); return; }
        t.quiet = c.set && at >= 0 && at <= c.minute ? c.day : 0;             // that time has passed: from tomorrow
    }
    // The clock was moved by hand.
    void clockMoved() { for (Task &t : task) { t.snooze = 0; t.tries = 0; } }

    bool any() const { return std::any_of(task, task + count, [](const Task &t) { return t.on(); }); }
    int next(const Clock &c, int &soonest) const {
        int best = -1;
        soonest = 1440;
        if (c.set) for (int i = 0; i < count; ++i) {
            const auto &t = task[i];
            if (!t.on() || (!t.repeats() && (t.done == c.day || t.quiet == c.day))) continue;
            const int then = int(t.snooze) - int(c.day * 1440);
            const int at = !t.repeats() ? std::max<int>(t.at, then) : then - c.minute > WATER_MAX ? c.minute : std::max({c.minute, then, NIGHT_TO * 60});
            if (t.repeats() && at >= NIGHT_FROM * 60) continue;
            if (at >= c.minute && at < soonest) { best = i; soonest = at; }
        }
        return best;
    }
    unsigned glasses(uint32_t today) const { const int i = find("water"); return i < 0 ? 0 : task[i].glasses(today); }
    bool allDone(uint32_t today) const {           // water is never done
        return std::any_of(task, task + count, [](const Task &t) { return t.on() && !t.repeats(); }) &&
               std::all_of(task, task + count, [&](const Task &t) { return !t.on() || t.repeats() || t.done == today; });
    }
};
