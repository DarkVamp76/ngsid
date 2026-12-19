/* SPDX-License-Identifier: GPL-3.0-or-later */
/* engine.h - C interface to the playback engine: libsidplayfp (cycle exact 6510/VIC-II/CIA/PLA,
 * PSID and RSID) with reSIDfp as the SID; the ngSid synth runs silently alongside for the displays. */
#ifndef ENGINE_H
#define ENGINE_H

#include <stddef.h>
#include <stdint.h>
#include "ngsid.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct engine engine;

typedef struct {
    int pal_override;        /* -1 = from the tune, 1 = PAL, 0 = NTSC */
    int sid_model;           /* -1 = from the tune header, 0 = MOS 6581, 1 = MOS 8580 */
} engine_opts;

/* Load a PSID/RSID image from memory and select `song` (1-based, 0 = default).
 * On failure returns NULL and writes a message to err. */
engine *engine_create(const uint8_t *buf, size_t len, int song, int rate, const ngsid_config *cfg,
                      const engine_opts *opts, char *err, size_t errlen);
void engine_destroy(engine *e);

/* Render `frames` stereo frames of signed 16-bit PCM (L,R interleaved). */
size_t engine_render(engine *e, int16_t *out, size_t frames);

/* Number of SID chips the tune uses, and the model each one runs as (6581 or 8580, 0 if unknown). */
unsigned engine_sid_count(const engine *e);
int engine_sid_model(const engine *e, unsigned n);

/* Mute voices: bits 0-2 = voices, bit 3 = samples (volume register). */
void engine_mute(engine *e, unsigned mask);

/* The synth that is being played (for visualisation only). */
ngsid *engine_synth(engine *e);                       /* synth of SID 1 (display only) */
ngsid *engine_synth_at(engine *e, unsigned n);          /* synth of SID n+1, null if there is none */

/* 0 while playback is healthy, otherwise a message. */
const char *engine_error(const engine *e);

/* The 6581 filter: 0 = ngSid's curve (measured on a real chip), 1 = the reSIDfp default. Takes effect for the next engine; engine_apply_filter() puts it on a running one. */
void engine_set_filter6581(int resid_default);
void engine_apply_filter(engine *e);

/* Every register write of the machine, for all chips of the engine that renders: chip no. (0..2), register, value, PHI1 cycle since the machine started.
 * Called from the thread that renders; cb = NULL switches it off. */
typedef void (*engine_write_cb)(void *user, int chip, uint8_t reg, uint8_t val, uint64_t cycle);
void engine_set_write_tap(engine_write_cb cb, void *user);
/* The same for the calling thread only, replacing the global tap on that thread: a second engine that runs ahead on a worker thread (see gui/u64.inc) does not disturb the one that plays. */
void engine_set_thread_tap(engine_write_cb cb, void *user);

/* Library version string. */
const char *engine_version(void);

#ifdef __cplusplus
}
#endif

#endif
