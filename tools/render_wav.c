/* SPDX-License-Identifier: GPL-3.0-or-later */
/* render_wav - plays a SID file through the engine of ngSid (libsidplayfp + reSIDfp) without a window and writes a 16-bit stereo WAV.
 * Usage: render_wav in.sid out.wav seconds [song] [model: 6581|8580] [rate] */
#include "engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void le32(FILE *f, unsigned v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); fputc((v >> 16) & 255, f); fputc(v >> 24, f); }
static void le16(FILE *f, unsigned v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); }

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s in.sid out.wav seconds [song] [6581|8580] [rate]\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)len); if (fread(buf, 1, (size_t)len, f) != (size_t)len) return 1; fclose(f);
    double secs = atof(argv[3]); int song = argc > 4 ? atoi(argv[4]) : 0;
    engine_opts o = { -1, argc > 5 && atoi(argv[5]) ? (atoi(argv[5]) == 8580) : -1 };
    int rate = argc > 6 ? atoi(argv[6]) : 44100;
    ngsid_config cfg; ngsid_config_default(&cfg); cfg.stereo = 1; cfg.sample_rate = rate;
    char msg[160];
    engine *e = engine_create(buf, (size_t)len, song, rate, &cfg, &o, msg, sizeof msg);
    if (!e) { fprintf(stderr, "engine: %s\n", msg); return 1; }
    size_t total = (size_t)(secs * rate);
    FILE *w = fopen(argv[2], "wb"); if (!w) { perror(argv[2]); return 1; }
    fwrite("RIFF", 1, 4, w); le32(w, (unsigned)(36 + total * 4)); fwrite("WAVEfmt ", 1, 8, w); le32(w, 16); le16(w, 1); le16(w, 2); le32(w, (unsigned)rate); le32(w, (unsigned)rate * 4); le16(w, 4); le16(w, 16);
    fwrite("data", 1, 4, w); le32(w, (unsigned)(total * 4));
    int16_t raw[2048]; size_t done = 0;
    while (done < total) {
        size_t n = total - done < 1024 ? total - done : 1024;
        size_t got = engine_render(e, raw, n);
        if (!got) break;
        fwrite(raw, 4, got, w); done += got;
    }
    fclose(w); engine_destroy(e);
    fprintf(stderr, "%zu frames, %s\n", done, argv[2]);
    return 0;
}
