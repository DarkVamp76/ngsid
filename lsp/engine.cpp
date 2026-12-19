/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <exception>
#include "engine.h"
#include "ngsid-builder.h"
#include "ngsid-emu.h"

#include <sidplayfp/sidplayfp.h>
#include <sidplayfp/SidTune.h>
#include <sidplayfp/SidInfo.h>
#include <sidplayfp/SidConfig.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

struct engine {
    sidplayfp player;
    NgSidBuilder *builder = nullptr;
    SidTune *tune = nullptr;
    int rate = 44100;
    std::vector<short> pend;        /* mixed L,R samples of the last play() not handed out yet */
    size_t pos = 0;
    std::string error;
    bool failed = false;
};

static engine *engine_create_impl(const uint8_t *buf, size_t len, int song, int rate, const ngsid_config *cfg,
                      const engine_opts *opts, char *err, size_t errlen)
{
    auto fail = [&](const char *msg) -> engine * {
        if (err && errlen) snprintf(err, errlen, "%s", msg);
        return nullptr;
    };

    engine *e = new engine;
    e->builder = new NgSidBuilder("ngSid");
    if (cfg) e->builder->setConfig(*cfg);     /* the chips are created by the player on load */
    e->rate = rate;
    e->tune = new SidTune(buf, (uint_least32_t)len);
    if (!e->tune->getStatus())
    {
        std::string m = e->tune->statusString();
        engine_destroy(e);
        return fail(m.c_str());
    }
    e->tune->selectSong(song > 0 ? (unsigned)song : 0);

    SidConfig c = e->player.config();
    c.frequency = (uint_least32_t)rate;
    c.samplingMethod = SidConfig::RESAMPLE_INTERPOLATE;    /* the library default, as sidplayfp */
    c.ciaModel = SidConfig::MOS6526;    /* old CIA as sidplayfp and libsidplayfp 2 (the 3.x default is 8521) */
    c.sidEmulation = e->builder;
    c.defaultSidModel = SidConfig::MOS6581;     /* a tune header can ask for the 8580 */
    if (opts && opts->sid_model >= 0)
    {
        c.forceSidModel = true;
        c.defaultSidModel = opts->sid_model ? SidConfig::MOS8580 : SidConfig::MOS6581;
    }
    if (opts && opts->pal_override >= 0)
    {
        c.forceC64Model = true;
        c.defaultC64Model = opts->pal_override ? SidConfig::PAL : SidConfig::NTSC;
    }
    else
    {
        c.defaultC64Model = SidConfig::PAL;
    }
    if (!e->player.config(c))
    {
        std::string m = e->player.error();
        engine_destroy(e);
        return fail(m.c_str());
    }
    if (!e->player.load(e->tune))
    {
        std::string m = e->player.error();
        engine_destroy(e);
        return fail(m.c_str());
    }
    e->player.initMixer(true);      /* the chips exist now; stereo as in sidplayfp */
    return e;
}

engine *engine_create(const uint8_t *buf, size_t len, int song, int rate, const ngsid_config *cfg,
                      const engine_opts *opts, char *err, size_t errlen)
{
    try {
        return engine_create_impl(buf, len, song, rate, cfg, opts, err, errlen);
    } catch (const std::exception &x) {
        fprintf(stderr, "engine exception: %s\n", x.what()); if (err && errlen) snprintf(err, errlen, "exception: %s", x.what());
    } catch (...) {
        fprintf(stderr, "engine: unknown exception\n"); if (err && errlen) snprintf(err, errlen, "unknown exception");
    }
    return nullptr;
}

void engine_destroy(engine *e)
{
    if (!e) return;
    delete e->tune;
    delete e->builder;      /* after the player has let go of the chips */
    delete e;
}

unsigned engine_sid_count(const engine *e)
{
    unsigned n = e->tune ? e->tune->getInfo()->sidChips() : 1;
    if (n > e->builder->count()) n = e->builder->count();
    return n ? n : 1;
}

int engine_sid_model(const engine *e, unsigned n)
{
    return n < e->builder->count() ? e->builder->chipAt(n)->sidModel() : 0;
}

/* as sidplayfp 3: run the machine for a slice of cycles, then let the library mix the chip buffers
 * into stereo (1 chip: L = R; 2 chips: L = 1 + 0.5*2, R = 0.5*1 + 2; 3 chips: L = 1+2+0.5*3, R = 0.5*1+2+3) */
static const unsigned SLICE = 5000;         /* cycles per play(), ~5 ms */

size_t engine_render(engine *e, int16_t *out, size_t frames)
{
    if (e->failed) { memset(out, 0, frames * 4); return frames; }
    size_t done = 0;
    int idle = 0;
    while (done < frames)
    {
        if (e->pos >= e->pend.size())
        {
            const int n = e->player.play(SLICE);
            if (n <= 0)
            {
                if (n < 0 || ++idle > 100)
                {
                    e->failed = true;
                    e->error = e->player.error();
                    if (e->error.empty()) e->error = "playback stopped";
                    break;
                }
                continue;
            }
            e->pend.resize((size_t)n * 2);
            e->pend.resize(e->player.mix(e->pend.data(), (unsigned)n));
            e->pos = 0;
        }
        size_t k = (e->pend.size() - e->pos) / 2;
        if (k > frames - done) k = frames - done;
        memcpy(out + done * 2, e->pend.data() + e->pos, k * 4);
        e->pos += k * 2;
        done += k;
    }
    if (done < frames) memset(out + done * 2, 0, (frames - done) * 4);
    return frames;
}

void engine_mute(engine *e, unsigned mask)
{
    e->builder->setMute(mask);      /* kept for chips the player creates later */
}

ngsid *engine_synth(engine *e) { return e->builder->synth(); }

ngsid *engine_synth_at(engine *e, unsigned n)
{
    return n < e->builder->count() ? e->builder->chipAt(n)->synth() : nullptr;
}

const char *engine_error(const engine *e) { return e->failed ? e->error.c_str() : nullptr; }

const char *engine_version(void) { return "libsidplayfp"; }

void engine_set_filter6581(int resid_default) { libsidplayfp::NgSid::setResidDefaultFilter(resid_default != 0); }
void engine_apply_filter(engine *e)
{
    if (!e) return;
    for (unsigned i = 0; i < e->builder->count(); i++) e->builder->chipAt(i)->applyFilter();
}
void engine_set_write_tap(engine_write_cb cb, void *user) { libsidplayfp::NgSid::setWriteTap(cb, user); }
void engine_set_thread_tap(engine_write_cb cb, void *user) { libsidplayfp::NgSid::setThreadTap(cb, user); }
