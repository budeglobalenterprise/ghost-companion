#pragma once
#include <cstdint>
#include <cstring>

struct Profile {
    char revision[37]{};
    char note[91]{};
    bool play = false;
    uint32_t received = 0;
};

inline bool decodeProfile(Profile &out, const char* revision, const char* mode, const char* note) {
    if (!revision || !mode || !note || strlen(revision)!=36 || strlen(note)>90) return false;
    if (strcmp(mode,"calm") && strcmp(mode,"play")) return false;
    for (int i=0; i<36; ++i) {
        const bool dash = i==8 || i==13 || i==18 || i==23;
        if (dash ? revision[i]!='-' : !strchr("0123456789abcdef",revision[i])) return false;
    }
    for (const char *s=note; *s; ++s) if (*s<32 || *s>126) return false;
    strcpy(out.revision,revision);
    strcpy(out.note,note);
    out.play = !strcmp(mode,"play");
    return true;
}

void startLink();
bool takeProfile(Profile &p);
void appliedProfile(const Profile &p);
bool networkTime();
int utcOffsetMinutes();
