// Focus history, the energy check-in and the words of the day. Plain C++, tested on a PC. Saved on the box as it is.
#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>

constexpr int GOALS[] = {25, 50, 100, 150};        // focus minutes a day
constexpr int LENGTHS[] = {15, 25, 45, 60};        // minutes in a session

struct Habits {                                    // its own record, so older settings stay readable
    uint32_t version = 1, day = 0, last = 0, total = 0, energyDay = 0;     // day: the one in week[6]; last: with a session
    uint16_t week[7] = {}, streak = 0, sessions = 0, drifts = 0;           // minutes, today at the end; the last two are for today
    uint8_t length = 25, goal = 1, theme = 0, energy = 0;

    void clean() {
        if (version != 1) *this = {};
        if (std::find(std::begin(LENGTHS), std::end(LENGTHS), length) == std::end(LENGTHS)) length = 25;
        goal = std::min<uint8_t>(goal, 3); theme = std::min<uint8_t>(theme, 2); energy = std::min<uint8_t>(energy, 2);
        for (auto &m : week) m = std::min<uint16_t>(m, 1440);
    }
    // A clock that was moved back does not rewrite the past.
    void roll(uint32_t today) {
        if (today <= day) return;
        const uint32_t by = std::min<uint32_t>(today - day, 7);
        for (uint32_t i = 0; i < 7; i++) week[i] = i + by < 7 ? week[i + by] : 0;
        day = today; sessions = drifts = 0;
    }
    void add(int minutes, uint32_t today) {
        roll(today);
        if (minutes <= 0) return;
        week[6] = uint16_t(std::min(1440, week[6] + minutes));
        total += minutes;
        sessions++;
        if (last != day) { streak = last && last + 1 == day ? streak + 1 : 1; last = day; }
    }
    void drift() { if (drifts < 99) drifts++; }
    int today(uint32_t now) const { return day == now ? week[6] : 0; }     // focus minutes
    int days() const { return last && last + 1 >= day ? streak : 0; }      // today may still come
    int weekMinutes() const { int n = 0; for (int m : week) n += m; return n; }
    int goalMinutes() const { return GOALS[goal]; }
};

// One line for each day. They have to fit on one row of the screen, see brain_test.cpp.
constexpr const char *MOTTOS[] = {
    "Start small. Small still counts.",
    "One thing at a time is fast enough.",
    "You only need the next step.",
    "Done today beats perfect someday.",
    "Slow progress is still progress.",
    "Make it work, then make it nice.",
    "Begin before you feel ready.",
    "A calm mind debugs faster.",
    "Protect one quiet hour today.",
    "Rest is part of the work.",
    "Curious beats certain.",
    "Finish one thing you started.",
    "You have solved hard things before.",
    "Leave it better than you found it.",
    "Ask early. It saves the afternoon.",
    "Today is a fresh page.",
};

struct Lesson { const char *title, *body; };
constexpr Lesson LESSONS[] = {
    {"Name the next step", "Turn the task into one action with a verb. Not \"the project\", but \"write the first test\"."},
    {"Two minute start", "Promise yourself only two minutes. Starting is the hard part, and you may stop after that."},
    {"Hard thing first", "Give your clearest hour to the task you keep avoiding. Leave messages for later."},
    {"Stuck for a while?", "Write down what you expected, what happened, and what you tried. The gap often shows itself."},
    {"Change one thing", "When debugging, change one thing at a time and note the result. Guessing twice hides the cause."},
    {"Ask a good question", "Say your goal, what you tried and where it broke. People can help much faster with that."},
    {"Make it smaller", "If a task scares you, it is too big. Cut it until the first piece fits in one session."},
    {"Park the thought", "A stray idea in the middle of work? Write it on paper, then come back. It will still be there."},
    {"Learn by building", "Read a little, then make something tiny with it today. Your hands remember better than notes."},
    {"Explain it simply", "Describe your work as if to a new colleague. Where you hesitate is what to learn next."},
    {"Leave a trail", "Before you stop, write one line about what comes next. Tomorrow you can start without thinking."},
    {"Say no kindly", "Every yes takes time from something. \"Not this week\" is a full and friendly answer."},
    {"Review your day", "What went well? What got in the way? What will you change tomorrow? One line for each."},
    {"Mistakes are data", "Skip the blame. Ask what made the mistake easy, and fix that part."},
    {"Take a real break", "Stand up, look far away, drink some water. Scrolling is not rest for a tired head."},
    {"Good enough", "Decide what done means before you start. When you reach it, stop polishing and share it."},
};
