// Render device art using the same RGB565 drawing path as the physical display.
#include "face.h"
#include <cstdio>
#include <vector>
int main() {
    for (bool play : {false,true}) {
        FaceState frame;
        frame.t = 1.6f;
        frame.mood = play ? LAUGH : CALM;
        frame.iris = 1;
        frame.mouth = play ? .7f : 0;
        for(int i=0;i<60;i++) direct(frame,.03f,1);
        FILE *out = fopen(play ? "build/play.ppm" : "build/calm.ppm","wb");
        if (!out) return 1;
        fprintf(out,"P6 320 240 255\n");
        std::vector<uint16_t> strip(320*40);
        for(int y=0;y<240;y+=40) {
            drawFace(frame,strip.data(),y,40);
            for(uint16_t v:strip) {
                uint16_t c = __builtin_bswap16(v);
                fputc((c>>11)*255/31,out);
                fputc(((c>>5)&63)*255/63,out);
                fputc((c&31)*255/31,out);
            }
        }
        fclose(out);
    }
}
