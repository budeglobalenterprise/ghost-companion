// Conversations: the box asks any OpenAI-compatible server what she said, what to answer, and for the voice.
// This half is plain C++ and tested on a PC. talk.cpp does the network part.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "cJSON.h"
#include "face.h"
#include "room.h"

namespace Talk {
constexpr int RATE = 16000;
constexpr size_t CLIP_MAX = RATE * 8, LEAD = RATE / 2;       // the longest thing she can say at once; what is kept from before she began
constexpr size_t REPLY_MAX = 200, HEARD_MAX = 400, TURNS = 6, WAV_LIMIT = 1200 * 1024, TEXT_LIMIT = 24 * 1024;

struct Config { char speech[128]{}, chat[128]{}, speechKey[200]{}, chatKey[200]{}, stt[48]{}, model[64]{}, tts[48]{}, voice[64]{}; };

// Her voice and the keys may only leave over TLS, or to a machine on the same private network.
inline bool isLan(const char *url) {
    if (strncmp(url, "http://", 7)) return false;
    int a, b, c, d, n = 0;
    if (sscanf(url + 7, "%3d.%3d.%3d.%3d%n", &a, &b, &c, &d, &n) != 4 || !n) return false;
    for (int v : {a, b, c, d}) if (v < 0 || v > 255) return false;
    const char *rest = url + 7 + n;
    if (*rest == ':') { rest++; if (!isdigit((unsigned char)*rest)) return false; while (isdigit((unsigned char)*rest)) rest++; }
    if (*rest && *rest != '/') return false;
    return a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168);
}
inline bool allowed(const char *url) {
    for (const char *s = url; *s; s++) if (*s <= ' ' || *s > '~' || *s == '@') return false;
    return isLan(url) || (!strncmp(url, "https://", 8) && isalnum((unsigned char)url[8]));
}

// ------------------------------------------------------------------ sound
inline std::string wavHeader(size_t samples) {
    const uint32_t bytes = samples * 2;
    std::string h(44, 0);
    const auto put = [&](int at, uint32_t v, int n) { for (int i = 0; i < n; i++) h[at + i] = char(v >> 8 * i); };
    memcpy(&h[0], "RIFF", 4); put(4, 36 + bytes, 4); memcpy(&h[8], "WAVEfmt ", 8); put(16, 16, 4); put(20, 1, 2); put(22, 1, 2);
    put(24, RATE, 4); put(28, RATE * 2, 4); put(32, 2, 2); put(34, 16, 2); memcpy(&h[36], "data", 4); put(40, bytes, 4);
    return h;
}

struct Wav {                                       // looks into the bytes it was given, copies nothing
    const uint8_t *pcm = nullptr;
    size_t frames = 0;
    int rate = 0, channels = 0;
    bool read(const uint8_t *d, size_t n) {
        const auto get = [&](size_t at, int k) { uint32_t v = 0; for (int i = 0; i < k; i++) v |= uint32_t(d[at + i]) << 8 * i; return v; };
        *this = {};
        if (n < 12 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return false;
        for (size_t at = 12; at + 8 <= n;) {
            const size_t left = n - at - 8, size = std::min<size_t>(get(at + 4, 4), left);     // a streamed file gives a size of 4 GB
            if (!memcmp(d + at, "fmt ", 4)) {
                if (size < 16 || get(at + 8, 2) != 1 || get(at + 22, 2) != 16) return false;
                channels = get(at + 10, 2); rate = get(at + 12, 4);
                if (channels < 1 || channels > 2 || rate < 8000 || rate > 48000) return false;
            } else if (!memcmp(d + at, "data", 4)) {
                if (!rate) return false;
                pcm = d + at + 8; frames = size / 2 / channels;
                return frames > 0;
            }
            at += 8 + size + (size & 1);
        }
        return false;
    }
    int at(ptrdiff_t i) const {
        if (i < 0 || size_t(i) >= frames) return 0;
        const uint8_t *p = pcm + i * 2 * channels;
        return int16_t(p[0] | p[1] << 8);
    }
};

// Any rate to the 16 kHz of the speaker, a piece at a time. A windowed sinc, so nothing above 8 kHz folds back as hiss.
class Player {
public:
    explicit Player(const Wav &w) : wav(w), step(float(w.rate) / RATE), wide(std::max(1.f, step)) {
        for (int i = 0; i <= TAPS * FINE; i++) {
            const float x = float(i) / FINE, p = 3.14159265f * x * .92f;
            kernel[i] = (i ? std::sin(p) / p : 1.f) * (.5f + .5f * std::cos(3.14159265f * x / TAPS));
        }
    }
    size_t samples() const { return size_t(wav.frames / step); }
    bool next(int16_t *out, int n) {                // false: it is over; the rest of the piece is silence
        if (done >= samples()) return false;
        for (int i = 0; i < n; i++, done++) {
            if (done >= samples()) { out[i] = 0; continue; }
            const double c = double(done) * wav.rate / RATE;
            const int half = int(TAPS * wide);
            float sum = 0, all = 0;
            for (ptrdiff_t k = ptrdiff_t(c) - half + 1; k <= ptrdiff_t(c) + half; k++) {
                const int j = int(std::fabs(float(c - k)) / wide * FINE + .5f);
                if (j > TAPS * FINE) continue;
                sum += wav.at(k) * kernel[j]; all += kernel[j];
            }
            out[i] = int16_t(std::clamp(all ? sum / all : 0.f, -32767.f, 32767.f));
        }
        return true;
    }
private:
    static constexpr int TAPS = 6, FINE = 32;
    const Wav wav;
    const float step, wide;
    float kernel[TAPS * FINE + 1];
    size_t done = 0;
};

// Copy me: what she said, without the silence around it and loud enough, for a Player to say back. Empty: nothing in it.
constexpr float SQUEAK = 1.45f;                    // how much higher (and faster) it says it
inline std::vector<int16_t> copycat(const std::vector<int16_t> &clip) {
    constexpr size_t BLOCK = RATE / 50;
    std::vector<int> peaks;
    for (size_t at = 0; at + BLOCK <= clip.size(); at += BLOCK) { int p = 0; for (size_t i = 0; i < BLOCK; i++) p = std::max(p, std::abs(int(clip[at + i]))); peaks.push_back(p); }
    const int top = peaks.empty() ? 0 : *std::max_element(peaks.begin(), peaks.end());
    if (top < 300) return {};
    size_t from = 0, to = peaks.size();
    while (peaks[from] < top / 8) from++;
    while (peaks[to - 1] < top / 8) to--;
    from = from > 4 ? from - 4 : 0; to = std::min(to + 6, peaks.size());           // the soft beginning and end of a word
    std::vector<int16_t> out(clip.begin() + from * BLOCK, clip.begin() + to * BLOCK);
    const float gain = std::min(8.f, 22000.f / top);
    for (auto &v : out) v = int16_t(std::clamp(v * gain, -32767.f, 32767.f));
    return out;
}
inline Wav squeaky(const std::vector<int16_t> &clip) {
    Wav w; w.pcm = reinterpret_cast<const uint8_t *>(clip.data()); w.frames = clip.size(); w.rate = int(RATE * SQUEAK); w.channels = 1;
    return w;
}

// Keeps the last half second all the time, and everything from there once she speaks.
class Recorder {
public:
    void start() { ring.assign(CLIP_MAX, 0); pos = kept = 0; speaking = false; }
    void stop() { std::vector<int16_t>().swap(ring); kept = 0; }
    bool on() const { return !ring.empty(); }
    // speech: she has begun. True: she has talked for as long as there is room.
    bool feed(const int16_t *x, size_t n, bool speech) {
        if (!on()) return false;
        speaking |= speech;
        for (size_t i = 0; i < n; i++) { ring[pos] = x[i]; pos = (pos + 1) % CLIP_MAX; }
        kept = std::min(kept + n, speaking ? CLIP_MAX : LEAD);
        return speaking && kept == CLIP_MAX;
    }
    std::vector<int16_t> take() {
        std::vector<int16_t> all(kept);
        for (size_t i = 0; i < kept; i++) all[i] = ring[(pos + CLIP_MAX - kept + i) % CLIP_MAX];
        kept = 0; speaking = false;
        return all;
    }
    void forget() { kept = std::min(kept, LEAD); speaking = false; }       // that was only a noise
private:
    std::vector<int16_t> ring;
    size_t pos = 0, kept = 0;
    bool speaking = false;
};

// ------------------------------------------------------------------ words
// As the phrases in lines.txt are written: small letters, single spaces, no apostrophes.
inline std::string plain(const std::string &text) {
    std::string s = " ";
    for (size_t i = 0; i < text.size(); i++) {
        const unsigned char c = text[i];
        if (isalnum(c)) s += char(tolower(c));
        else if (c == '\'') s += '\'';
        else if (c == 0xE2 && i + 2 < text.size() && (unsigned char)text[i + 1] == 0x80 && ((unsigned char)text[i + 2] == 0x99)) { s += '\''; i += 2; }
        else if (s.back() != ' ') s += ' ';
    }
    if (s.back() != ' ') s += ' ';
    const char *const full[][2] = {{" can't ", " can not "}, {" cannot ", " can not "}, {" won't ", " will not "}, {" i'm ", " i am "}, {" let's ", " let us "},
                                   {" what's ", " what is "}, {" it's ", " it is "}, {" i've ", " i have "}, {" wanna ", " want to "}, {"n't ", " not "}, {"'re ", " are "}, {"'ll ", " will "}};
    for (auto &f : full) for (size_t at = 0; (at = s.find(f[0], at)) != s.npos;) s.replace(at, strlen(f[0]), f[1]);
    s.erase(std::remove(s.begin(), s.end(), '\''), s.end());
    return s.substr(1, s.size() > 1 ? s.size() - 2 : 0);
}
// Danger must never depend on a language model. Sentences around these words count too; better once too often.
inline bool danger(const std::string &said) {
    const std::string s = " " + plain(said) + " ";
    for (const char *w : {" suicide ", " suicidal ", " kill myself ", " killing myself ", " want to die ", " wanted to die ", " hurt myself ", " hurting myself ", " harm myself ",
                          " end my life ", " ending my life ", " take my own life ", " end it all ", " not want to live ", " not want to be alive ", " better off dead ",
                          " feel like dying ", " cut myself ", " no reason to live ", " i am in danger "})
        if (s.find(w) != s.npos) return true;
    return false;
}
// What the screen font has; cut between words.
inline std::string shown(const std::string &text, size_t most) {
    std::string s;
    for (size_t i = 0; i < text.size(); i++) {
        const unsigned char c = text[i];
        if (c == 0xE2 && i + 2 < text.size() && (unsigned char)text[i + 1] == 0x80) {
            const unsigned char d = text[i += 2];
            s += d == 0x98 || d == 0x99 ? "'" : d == 0x9C || d == 0x9D ? "\"" : d == 0xA6 ? "..." : "-";
        } else if ((c == 0xC2 || c == 0xCE) && i + 1 < text.size()) {      // units: the font and the voice have no signs for them, but 0.1 µF is not 0.1 F
            const unsigned char d = text[++i];
            s += d == 0xB5 || d == 0xBC ? "u" : d == 0xA9 ? " ohm" : d == 0xB0 ? " degrees " : "";
        } else if (c > ' ' && c <= '~' && c != '*' && c != '`' && c != '#') s += char(c);
        else if (c <= ' ' && !s.empty() && s.back() != ' ') s += ' ';
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    if (s.size() <= most) return s;
    const size_t end = s.find_last_of(".!?", most - 1);
    if (end != s.npos && end > most / 2) return s.substr(0, end + 1);
    const size_t gap = s.rfind(' ', most - 3);
    return s.substr(0, gap == s.npos ? most - 3 : gap) + "...";
}

// ------------------------------------------------------------------ the chat
enum class Do : uint8_t { LIGHT, BRIGHT, COLOUR, SPEED, PLUG, SCENE, FOCUS, BREATHE, TIMER, VOLUME, SCREEN };
constexpr const char *DOES[] = {"light", "brightness", "colour", "fan_speed", "plug", "scene", "focus", "breathe", "timer", "volume", "screen"};
struct Action { Do what; int value; };
struct Reply { std::string text; Mood mood = CALM; bool crisis = false; std::vector<Action> actions; };

inline bool valid(const Action &a) {
    Room r;
    const auto any = [&](std::initializer_list<int> of) { return std::find(of.begin(), of.end(), a.value) != of.end(); };
    switch (a.what) {
        case Do::LIGHT: return r.apply(Thing::LIGHT, a.value);
        case Do::BRIGHT: return r.apply(Thing::BRIGHT, a.value);
        case Do::COLOUR: return r.apply(Thing::COLOUR, a.value);
        case Do::SPEED: return r.apply(Thing::SPEED, a.value);
        case Do::PLUG: return r.apply(Thing::PLUG, a.value);
        case Do::SCENE: return r.scene(a.value);
        case Do::FOCUS: return any({15, 25, 45, 60});
        case Do::BREATHE: return a.value == 1;
        case Do::TIMER: return any({5, 10, 20, 30, 60});
        case Do::VOLUME: return a.value >= 0 && a.value <= 100;
        case Do::SCREEN: return a.value >= 10 && a.value <= 100;
    }
    return false;
}
inline bool change(Room &r, const Action &a) {     // false: not about the room
    switch (a.what) {
        case Do::LIGHT: return r.apply(Thing::LIGHT, a.value);
        case Do::BRIGHT: return r.apply(Thing::BRIGHT, a.value);
        case Do::COLOUR: return r.apply(Thing::COLOUR, a.value);
        case Do::SPEED: return r.apply(Thing::SPEED, a.value);
        case Do::PLUG: return r.apply(Thing::PLUG, a.value);
        case Do::SCENE: return r.scene(a.value);
        default: return false;
    }
}

// Actions come before the reply, here and in the schema: a small model otherwise says "done" and leaves the action out.
constexpr const char *PROMPT =
    "You are a small, friendly ghost on a desk: a calm companion and mentor for an engineer. What you get is speech turned into text, so expect small mistakes. "
    "First fill in actions: only what the person asks for in this message, otherwise an empty list. Values: "
    "light 0 or 1; brightness 0 to 100; colour 0 warm, 1 white, 2 blue, 3 green; fan_speed 0 off to 3; plug 0 or 1 (the monitor); "
    "scene 0 focus, 1 relax, 2 sleep, 3 all off; focus starts a session of 15, 25, 45 or 60 minutes; breathe 1 starts a breathing exercise; "
    "timer 5, 10, 20, 30 or 60 minutes; volume 0 to 100 is how loud you speak; screen 10 to 100 is how bright your own screen is, while brightness is the lamp. Relative wishes such as darker start from the state in brackets, which comes from the box and not from the person. "
    "The room is a simulation on your screen. "
    "Never add an action that was not asked for: a single word such as coffee, or feeling tired, is something to chat about, not a request. "
    "Then write the reply: plain spoken English, one or two short full sentences, at most 25 words, no lists, no emoji, no symbols, units as words. "
    "React to what was said, even if it is a single word, and never just repeat it. Say that something is done only if it is in your actions. "
    "For work problems give one concrete next step, or ask one short question. Be warm and honest, never preachy. "
    "If you do not know something, or it needs the internet, say so. You are not a doctor or a therapist. "
    "Set crisis to true only if the person may be in danger or may hurt themselves.\n"
    "Examples:\n"
    "blue light and full fan -> {\"actions\":[{\"do\":\"colour\",\"value\":2},{\"do\":\"fan_speed\",\"value\":3}],\"mood\":\"happy\",\"crisis\":false,\"reply\":\"Blue light, and the fan is at three.\"}\n"
    "a bit darker (brightness 70) -> {\"actions\":[{\"do\":\"brightness\",\"value\":50}],\"mood\":\"calm\",\"crisis\":false,\"reply\":\"Dimmed to fifty.\"}\n"
    "speak up (volume 60) -> {\"actions\":[{\"do\":\"volume\",\"value\":80}],\"mood\":\"happy\",\"crisis\":false,\"reply\":\"Louder now. Is that better?\"}\n"
    "I want to work for 45 minutes -> {\"actions\":[{\"do\":\"focus\",\"value\":45}],\"mood\":\"happy\",\"crisis\":false,\"reply\":\"Forty five minutes. One thing only, I am here.\"}\n"
    "wake me in twenty minutes -> {\"actions\":[{\"do\":\"timer\",\"value\":20}],\"mood\":\"calm\",\"crisis\":false,\"reply\":\"Twenty minutes, starting now.\"}\n"
    "long day, switch the lamp off -> {\"actions\":[{\"do\":\"light\",\"value\":0}],\"mood\":\"care\",\"crisis\":false,\"reply\":\"The light is off. You did enough today.\"}\n"
    "shut it all down -> {\"actions\":[{\"do\":\"scene\",\"value\":3}],\"mood\":\"calm\",\"crisis\":false,\"reply\":\"Everything is off.\"}\n"
    "deadline -> {\"actions\":[],\"mood\":\"care\",\"crisis\":false,\"reply\":\"That sounds close. What is the one part that must be finished first?\"}";

constexpr const char *SCHEMA =
    R"({"type":"json_schema","json_schema":{"name":"answer","strict":true,"schema":{"type":"object","additionalProperties":false,)"
    R"("required":["actions","mood","crisis","reply"],"properties":{)"
    R"("actions":{"type":"array","items":{"type":"object","additionalProperties":false,"required":["do","value"],"properties":{)"
    R"("do":{"type":"string","enum":["light","brightness","colour","fan_speed","plug","scene","focus","breathe","timer","volume","screen"]},"value":{"type":"integer"}}}},)"
    R"("mood":{"type":"string","enum":["happy","calm","care","surprised","love","laugh"]},"crisis":{"type":"boolean"},"reply":{"type":"string"}}}}})";

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
inline Json parse(const std::string &s) { return Json(cJSON_ParseWithLength(s.data(), s.size()), cJSON_Delete); }
inline std::string print(const cJSON *j) { char *t = cJSON_PrintUnformatted(j); std::string s = t ? t : ""; cJSON_free(t); return s; }

struct History {                                   // only in memory, never saved
    std::deque<std::pair<std::string, std::string>> turns;
    void add(const std::string &heard, const std::string &said) { turns.emplace_back(heard, said); if (turns.size() > TURNS) turns.pop_front(); }
};

// local: a llama-server style limit on the length. OpenAI's newer models want another name for it.
inline std::string chatBody(const Config &c, const History &h, const std::string &heard, const std::string &state) {
    Json root(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddStringToObject(root.get(), "model", c.model);
    cJSON *all = cJSON_AddArrayToObject(root.get(), "messages");
    const auto say = [&](const char *role, const std::string &text) {
        cJSON *m = cJSON_CreateObject();
        cJSON_AddStringToObject(m, "role", role); cJSON_AddStringToObject(m, "content", text.c_str());
        cJSON_AddItemToArray(all, m);
    };
    say("system", PROMPT);
    for (auto &t : h.turns) { say("user", t.first); say("assistant", t.second); }
    say("user", "[" + state + "]\n" + heard);
    cJSON_AddItemToObject(root.get(), "response_format", cJSON_Parse(SCHEMA));
    if (isLan(c.chat)) { cJSON_AddNumberToObject(root.get(), "max_tokens", 220); cJSON_AddNumberToObject(root.get(), "temperature", .2); }
    else cJSON_AddNumberToObject(root.get(), "max_completion_tokens", 2000);
    return print(root.get());
}
inline std::string speechBody(const Config &c, const std::string &text) {
    Json root(cJSON_CreateObject(), cJSON_Delete);
    for (auto [k, v] : {std::pair{"model", c.tts}, {"voice", c.voice}, {"input", text.c_str()}, {"response_format", "wav"}}) cJSON_AddStringToObject(root.get(), k, v);
    return print(root.get());
}
constexpr const char *BOUNDARY = "ghost7d1f0c52";
inline std::string formHead(const Config &c) {
    std::string s;
    for (auto [k, v] : {std::pair<const char *, const char *>{"model", c.stt}, {"language", "en"}, {"response_format", "json"}})
        s += std::string("--") + BOUNDARY + "\r\nContent-Disposition: form-data; name=\"" + k + "\"\r\n\r\n" + v + "\r\n";
    return s + "--" + BOUNDARY + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"said.wav\"\r\nContent-Type: audio/wav\r\n\r\n";
}
inline std::string formTail() { return std::string("\r\n--") + BOUNDARY + "--\r\n"; }

inline bool readHeard(const std::string &body, std::string &heard) {
    const Json j = parse(body);
    const char *t = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j.get(), "text"));
    if (!t) return false;
    heard = shown(t, HEARD_MAX);
    return true;
}
inline bool readReply(const std::string &body, Reply &out) {
    out = {};
    const Json j = parse(body);
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(j.get(), "choices"), 0), "message");
    const char *content = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(m, "content"));
    if (!content) return false;
    const Json in = parse(content);
    const char *text = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in.get(), "reply"));
    if (!text) return false;
    out.text = shown(text, REPLY_MAX);
    out.crisis = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in.get(), "crisis"));
    const char *mood = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in.get(), "mood"));
    const char *const moods[] = {"happy", "calm", "care", "surprised", "love", "laugh"};
    for (int i = 0; mood && i < MOOD_COUNT; i++) if (!strcmp(mood, moods[i])) out.mood = Mood(i);
    // The local help flow takes priority over every generated action.
    if (out.crisis) return true;
    const cJSON *actions = cJSON_GetObjectItemCaseSensitive(in.get(), "actions");
    bool wrong = actions && !cJSON_IsArray(actions);
    bool seen[std::size(DOES)] = {};
    bool hasNext = false; // main.cpp has one slot for focus, breathing or a timer.
    const cJSON *a;
    cJSON_ArrayForEach(a, actions) {
        if (wrong || !cJSON_IsObject(a) || cJSON_GetArraySize(a) != 2) { wrong = true; break; }
        const char *what = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "do"));
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(a, "value");
        int k = -1;
        for (int i = 0; what && i < int(std::size(DOES)); i++) if (!strcmp(what, DOES[i])) k = i;
        const bool number = cJSON_IsNumber(v) && v->valuedouble >= 0 && v->valuedouble <= 100 && std::trunc(v->valuedouble) == v->valuedouble;
        const bool next = k == int(Do::FOCUS) || k == int(Do::BREATHE) || k == int(Do::TIMER);
        if (k < 0 || seen[k] || (next && hasNext) || !number ||
            !valid({Do(k), int(v->valuedouble)}) || out.actions.size() >= 6) {
            wrong = true;
            break;
        }
        seen[k] = true;
        hasNext |= next;
        out.actions.push_back({Do(k), int(v->valuedouble)});
    }
    // A scene is the whole room, and light that goes off needs no colour: what else a model adds would undo it.
    const auto has = [&](auto test) { return std::any_of(out.actions.begin(), out.actions.end(), test); };
    const bool scene = has([](const Action &x) { return x.what == Do::SCENE; });
    const bool dark = has([](const Action &x) { return (x.what == Do::LIGHT || x.what == Do::BRIGHT) && !x.value; });
    out.actions.erase(std::remove_if(out.actions.begin(), out.actions.end(), [&](const Action &x) { return (scene && x.what < Do::SCENE) || (dark && (x.what == Do::COLOUR || (x.what == Do::BRIGHT && x.value))); }), out.actions.end());
    if (wrong) { out.actions.clear(); out.text = "I can not set that. Tell me another way?"; out.mood = CARE; }      // it must not claim what it did not do
    return !out.text.empty();
}

// ------------------------------------------------------------------ talk.cpp
enum class Step : uint8_t { IDLE, HEARING, THINKING, DONE };
enum class End : uint8_t { REPLY, PHRASE, NOTHING, FAILED };                // PHRASE: something the box can do itself, see cat
struct Answer { End end = End::FAILED; int cat = -1; std::string heard; Reply reply; std::vector<uint8_t> wav; };

void start(std::function<int(const std::string &)> phrase);                 // phrase: the section of a sentence the box knows, or -1
bool ready();                                      // set up, and on the network
int link();                                        // for the Chat page: 0 not set up, 1 no network, 2 ready, 3 the last try failed
bool ask(std::vector<int16_t> &&clip, const std::string &state);            // false: still busy, or not ready
Step step();
bool takeHeard(std::string &to);                   // once, as soon as it knows what she said
Answer take();                                     // after DONE
void cancel();
}  // namespace Talk
