// Draws the ghost. Plain C++, no ESP headers, so test/preview.cpp can run it on a PC.
#pragma once
#include <cstdint>

constexpr int SCREEN_W = 320, SCREEN_H = 240;

enum Mood : uint8_t { HAPPY, CALM, CARE, SURPRISED, LOVE, LAUGH, MOOD_COUNT };  // order as in make_voices.py

struct FaceState {
    Mood mood = CALM;
    float t = 0;          // seconds, drives all idle motion
    float mouth = 0;      // 0 closed .. 1 wide open
    float blink = 0;      // 0 open .. 1 shut
    float lookX = 0, lookY = 0;   // -1 .. 1
    float hop = 0;        // 0 .. 1, a small sway after a touch
    float mic = -1;       // -1 not listening, else 0 .. 1 how loud she is
    int volume = -1;      // -1 hidden, else 0 .. 100
    float breath = -1;    // -1 no exercise, else 0 empty .. 1 full

    // The film: colours, camera, scenery. direct() moves these along.
    float iris = 0;       // 0 black .. 1 fully open
    float grade[MOOD_COUNT] = {};         // how much of each sky is mixed in
    float zoom = .8f, camX = 0, camY = 0;
    int shot = 0;
    float tiltX = 0, tiltY = 0;   // -1 .. 1, the box is being tilted
    float sleep = 0;      // 0 awake .. 1 fast asleep

    // Below the picture: one of these at a time, the words first
    const char *sub = nullptr;    // subtitle, or nothing
    float subAt = 0;      // 0 .. 1, how much of it has been said
    bool hers = false;    // the subtitle is what she said
    const char *left = nullptr, *right = nullptr;     // two buttons
    int minute = -1;      // the time of day, -1 unknown
    char upcoming[20] = {};
    uint8_t talk = 0;     // 1 it listens to her, 2 it thinks about an answer
    float focus = -1;     // -1 no session, else how much of it is left, 1 .. 0
    int focusLeft = 0, drifts = 0;        // seconds; times she tapped "Drifted" today
    bool card = false;    // the helpline numbers, instead of the ghost's words
};
constexpr int BUTTONS_Y = 198;    // the buttons are below this, left and right of the middle
constexpr int DRIFT_X = 196;      // in a focus session: "Drifted" is right of this

// Moves the film along by dt seconds. shot: any number, a new one now and then.
void direct(FaceState &s, float dt, int shot);

// Draws rows y0 .. y0+h-1 into px (SCREEN_W * h pixels, RGB565, high byte first as the LCD wants).
void drawFace(const FaceState &s, uint16_t *px, int y0, int h);
