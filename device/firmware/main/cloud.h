#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include "room.h"
#include "sense.h"

// No free-form commands. All cloud controls are bounded and idempotent.
namespace Cloud {
enum class Control { Ignore, Mode, Brightness, Volume };
inline Control validate(const char *key, double value) {
    if (!key || !std::isfinite(value) || std::trunc(value)!=value) return Control::Ignore;
    if (!strcmp(key,"setpoint-1") && (value==0 || value==1)) return Control::Mode;
    if (!strcmp(key,"setpoint-2") && value>=10 && value<=100) return Control::Brightness;
    if (!strcmp(key,"setpoint-4") && value>=0 && value<=100) return Control::Volume;
    return Control::Ignore;
}
constexpr uint32_t SAMPLE_MS=30*60*1000;
constexpr uint32_t HEARTBEAT_MS=60000;
constexpr uint32_t SENSE_MS=5*60*1000, SENSE_SOON_MS=10000;      // the sensors: at least and at most this often
constexpr uint32_t ROOM_MS=5000;       // changes in the room are sent at most this often
struct Schedule {
    bool sent=false;
    uint32_t last=0;
    bool due(uint32_t now, uint32_t interval) const { return !sent || now-last>=interval; }
    void mark(uint32_t now) { last=now; sent=true; }
};
inline bool telemetry(char *out, size_t size, int rssi, unsigned minutes, int brightness, bool playful) {
    if (rssi>0 || rssi < -127 || brightness<10 || brightness>100) return false;
    int n=snprintf(out,size,
        R"({"reqID":"%u","data":[{"variable":"analog-input-1","value":%d,"timestamp":0},)"
        R"({"variable":"count-1","value":%u,"timestamp":0},)"
        R"({"variable":"percentage-1","value":%d,"timestamp":0},)"
        R"({"variable":"level-1","value":%d,"timestamp":0}]})",
        minutes+1,rssi,minutes,brightness,playful?1:0);
    return n>0 && size_t(n)<size;
}
void start();
int takeMode();
int takeLight();
int takeVolume();
void askLight(int v);                  // the same requests, from a conversation
void askVolume(int v);
bool takeRoom(Thing &t, int &v);      // what the dashboard switched, one at a time
void reportRoom(const Room &r);
void reportSense(const Sense &s);
void reportMode(bool play);
void reportLight(int light);
} // namespace Cloud
