/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ngsid-emu.h - SID chip for ngSid: libsidplayfp supplies the cycle exact C64 (6510, VIC-II, CIA, PLA)
 * and reSIDfp produces the sound (as in the stock library). Every register write is also fed to the
 * ngSid synth (ngsid.c), which is silent here and only drives the displays: voice cards, ADSR,
 * digi channel. The synth renders in blocks of NGSID_BLOCK samples, so it lags the machine by one block:
 * writes are queued with their sample position and applied exactly there while a block is rendered. */
#ifndef NGSID_EMU_H
#define NGSID_EMU_H

#include <deque>
#include <vector>
#include <stdint.h>

#include "sidemu.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"    /* enableOld6581caps in the library header */
#include "residfp-emu.h"
#pragma GCC diagnostic pop
#include "Event.h"
#include "sidplayfp/SidConfig.h"

extern "C" {
#include "ngsid.h"
}

namespace libsidplayfp
{

class NgSid final : public sidemu
{
public:
    static const char *getCredits();

    NgSid(sidbuilder *builder);
    ~NgSid() override;

    bool lock(EventScheduler *scheduler) override;
    void unlock() override;

    bool getStatus() const { return m_status; }

    uint8_t read(uint_least8_t addr) override;
    void write(uint_least8_t addr, uint8_t data) override;
    void reset(uint8_t volume) override;
    void clock() override;
    void sampling(float systemclock, float freq, SidConfig::sampling_method_t method) override;
    void model(SidConfig::sid_model_t model, bool digiboost) override;

    /* ngSid specific */
    void setConfig(const ngsid_config &cfg);
    void setNoVolBurst(bool on) { m_noBurst = on; }
    ngsid *synth() const { return m_s; }
    double clockHz() const { return m_clk; }
    int sidModel() const { return m_model; }
    static void setResidDefaultFilter(bool on) { s_residDefault = on; }      /* the 6581 filter: ngSid's measured curve (default) or the reSIDfp default */
    void applyFilter();
    /* every register write of the machine (chip no., register, value, PHI1 cycle since the machine started): for the direct mode of the C64 Ultimate output */
    typedef void (*WriteTap)(void *user, int chip, uint8_t reg, uint8_t val, uint64_t cycle);
    static void setWriteTap(WriteTap cb, void *user) { s_tap = cb; s_tapUser = user; }
    static void setThreadTap(WriteTap cb, void *user) { t_tap = cb; t_tapUser = user; }     /* only for the calling thread (the look-ahead of the direct mode); it replaces the global tap there */
    void setChipNo(int n) { m_no = n; }     /* 6581 or 8580 once the player has set it, else 0 */

private:
    static bool s_residDefault;
    static WriteTap s_tap; static void *s_tapUser;
    static thread_local WriteTap t_tap; static thread_local void *t_tapUser;
    int m_no = 0;
    struct Op { uint64_t sample; uint8_t kind; uint8_t reg; uint32_t val; };
    enum { OP_WRITE, OP_DIGI, OP_VMOD, OP_HOLD };

    void visClock();
    void audSync();
    void rebuild();
    void renderBlock();
    uint64_t sampleOf(event_clock_t t) const;
    event_clock_t now() const;
    void queue(uint64_t sample, uint8_t kind, uint8_t reg, uint32_t val);
    void checkBurstEnd(event_clock_t t);
    static void sampleHook(void *user);
    void voiceWrite(unsigned addr, uint8_t data, event_clock_t t, uint64_t at);
    void advance(int v, event_clock_t t);
    uint8_t waveNow(int v) const;

    int m_model = 0;
    ngsid *m_s = nullptr;
    ngsid_config m_cfg;
    double m_clk = 985248.0, m_rate = 44100.0;
    bool m_haveClock = false;

    event_clock_t m_t0 = 0;
    bool m_t0Set = false;
    uint64_t m_served = 0, m_rendered = 0, m_cur = 0;
    std::deque<Op> m_ops;
    std::deque<uint8_t> m_fifo;         /* interleaved L,R raw synth bytes (lag included) */
    reSIDfpEmu *m_aud = nullptr;        /* the chip that makes the sound */

    /* cycle exact phase counters: waveform-switching digis need the oscillator value at the
     * moment the waveform is switched off, which a per-sample synth cannot provide */
    struct VState {
        uint32_t acc = 0;               /* 24 bit phase accumulator */
        event_clock_t last = 0;         /* time acc is valid for */
        uint8_t reg[7] = {0, 0, 0, 0, 0, 0, 0};
        event_clock_t lastCtrl = 0;
        int fast = 0;                   /* consecutive fast control register writes */
        bool hold = false;
    } m_vs[3];

    /* $D418 digi handling (VacSid): volume-register samples */
    bool m_noBurst = false;
    int m_volDigi = 0, m_volFast = 0;
    event_clock_t m_volLast = 0;
    uint8_t m_volBase = 15, m_volPrev = 15, m_volNib = 15, m_mainVol = 15;
};

}

#endif
