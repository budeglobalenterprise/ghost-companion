// The knobs. Change, then: idf.py build app-flash   (the voices stay on the box)
#pragma once
#include <cstdint>

// First-time values; the settings page on the box changes and remembers them.
constexpr int VOLUME = 0;               // 0 .. 100

constexpr float MIC_GAIN_DB = 33;       // raise it if the box misses her, lower it if it hears things
constexpr int VOICE_MIN = 260;          // mic level that counts as somebody talking (levels are in the log)
constexpr int LOUD_LEVEL = 8000;        // mic level that counts as shouting
constexpr int CLAP_LEVEL = 4000;        // a short bang above this is a clap

constexpr int WHISPER_LEVEL = 900;      // talk below this that is mostly breath is a whisper
constexpr int HOLD_MS = 700;            // after she spoke it waits this long for the recogniser to come up with a word
constexpr float WORD_SURE = 0.35f;      // how sure it must be of a single word, 0 .. 1; longer phrases need less
constexpr float PHRASE_SURE = 0.12f;
constexpr float BARGE_SURE = 0.45f;     // and of "stop" while it is talking itself

constexpr uint32_t CHECKIN_MIN[4][2] = {{0, 0}, {60, 120}, {25, 60}, {10, 25}};      // minutes between check-ins: Off, Rare, Some, Often
constexpr uint32_t NUDGE_MIN[3] = {0, 120, 60};              // minutes between "drink some water, stretch": Off, 2 h, 1 h
constexpr int COMEBACK_MS = 6000;       // after a line it waits this long for her answer, then it goes quiet
constexpr int TALK_MS = 8000, TALK_TURNS = 12, TALK_MISSES = 2;           // in a conversation it listens this long for the next sentence
constexpr int COPY_MS = 20000, COPY_TURNS = 40;                             // the same for "copy me"
constexpr uint32_t SLEEP_AFTER_S = 600; // nothing happened for this long: it falls asleep

// Reminders
constexpr int NIGHT_FROM = 22, NIGHT_TO = 7;        // hours: only the reminders she set herself will speak
constexpr int AGAIN_MIN = 10;           // no answer, or "later": ask again after this many minutes
constexpr int ASK_TIMES = 3;            // without any answer it stops after this many
constexpr int LATE_MIN = 120;           // missed by more than this, because the box was off: don't mention it
constexpr int FOCUS_MIN = 25;           // a focus session, unless the Focus page says otherwise; the recordings name this number
constexpr int BREAK_MIN = 5;            // offered after a session; the recordings name this number
constexpr int WATER_MIN = 60, WATER_STEP = 30, WATER_MAX = 240;       // My day: water comes back every so many minutes, by day
constexpr int QUIET_MIN = 60;           // "be quiet" lasts this long

// Breathing: in, then out for longer, in ms
constexpr int BREATHE_IN = 4000, BREATHE_OUT = 6000, BREATHS = 6;

constexpr float SHAKE_G = 0.6f;         // how rough a shake must be, in g
constexpr float KNOCK_G = 0.12f;        // a bump on the table; lower it if knocks are missed, raise it if typing sets it off
constexpr float DROP_G = 0.35f;         // put down harder than this
constexpr uint32_t REST_MS = 4000;      // still for this long before the next move counts as a new one
constexpr float STILL_G = 0.08f;        // less than this, and turning slower than STILL_DPS, is standing still
constexpr float STILL_DPS = 12;
constexpr float TILT_SIDE = 1;          // -1 if the scenery slides the wrong way when the box is tilted
constexpr float VOICE_SIDE = 1;         // -1 if the eyes look away from her voice instead of towards it

// Only with the SENSOR dock
constexpr float HOT_C = 33, COLD_C = 18;
constexpr float DOCK_WARMER_C = 3;      // the dock reads this much too warm, as in Espressif's own demo
constexpr int AWAY_S = 180;             // no movement on the radar for this long: she has left, so it stops talking

constexpr bool USE_BH1750 = false;      // optional light sensor on dock I2C, ADDR low (0x23)
