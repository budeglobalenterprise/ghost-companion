// The pages behind the red circle: Home and the ones it leads to. What they change is saved on the box.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "config.h"
#include "day.h"
#include "habits.h"
#include "room.h"

enum Film : uint8_t { FULL, SUBTITLES, PLAIN };     // subtitles and chimes, subtitles only, neither (a reminder always chimes)
enum HerVoice : uint8_t { CHAT_TOO, PHRASES };      // what it answers to. PHRASES: nothing she says ever leaves the box

struct Settings {
    uint8_t version = 1, checkins = 2, voice = CHAT_TOO, nudges = 1, film = FULL, volume = VOLUME, light = 80;
    void clean() {                                  // whatever was saved, make it usable
        if (version != 1) *this = {};
        checkins = std::min<uint8_t>(checkins, 3);
        voice = std::min<uint8_t>(voice, PHRASES);
        for (uint8_t Settings::*v : {&Settings::nudges, &Settings::film}) this->*v = std::min<uint8_t>(this->*v, 2);
        volume = std::min<uint8_t>(volume, 100); light = std::clamp<uint8_t>(light, 10, 100);
    }
};

struct Exchange { char heard[128] = {}, reply[208] = {}; };     // the last thing said, for the Chat page

struct RoomReadings {
    int tenthC = 0, humidity = -1, lux = -1, present = -1;
    bool readAir(bool ok, float rawC, float rh) {
        humidity = -1;
        if (!ok || !(rawC >= -40 && rawC <= 85 && rh >= 0 && rh <= 100)) return false;
        tenthC = std::lround((rawC - DOCK_WARMER_C) * 10);
        humidity = std::lround(rh);
        return true;
    }
    static int toLux(uint8_t hi, uint8_t lo) {
        return (((int(hi) << 8) | lo) * 5 + 3) / 6;
    }
};

struct Pages {
    RoomReadings readings;
    Settings s;
    Day day;
    Clock clock;
    Habits habits;
    Room room;
    Exchange last;
    float t = 0;                                    // seconds, for what moves on a page
    uint8_t link = 0;                               // Talk::link()
    int focusLeft = 0, focusLength = 0;             // the running session: seconds left, 0 for none, and its minutes
    bool moved = false;                             // she has set the clock; it starts running when the page closes
};

enum Tab : uint8_t { HOME, FOCUS, ENERGY, MENTOR, PROGRESS, MY_DAY, TALK, ROOM, CHAT, SETTINGS, CONTEST, DEBUG_STEPS, ROOM_INFO };
enum class MenuHit { NOTHING, CHANGED, CLOSE, SAY, END_FOCUS, LISTEN, COPY };          // SAY: she picked something, see menuSays(). LISTEN: she wants to talk. COPY: it says back what she says
void drawMenu(const Pages &p, uint16_t *px, int y0, int h);              // same strips as drawFace
MenuHit menuTouch(Pages &p, int x, int y, bool first);                   // first: the finger just landed; then called every 20 ms
void menuOpen(Tab t);
uint32_t menuIdleMs();
const char *menuSays();                                                  // a section of lines.txt
