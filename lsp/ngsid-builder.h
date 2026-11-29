/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NGSID_BUILDER_H
#define NGSID_BUILDER_H

#include "sidplayfp/sidbuilder.h"
#include <vector>

namespace libsidplayfp { class NgSid; }

extern "C" {
#include "ngsid.h"
}

/* libsidplayfp 3 creates a chip in lock() and deletes it in unlock() (on every load/config), so the
 * settings that must survive that (synth config, mute mask, burst detection) live here. */
class NgSidBuilder final : public sidbuilder
{
public:
    NgSidBuilder(const char *name) : sidbuilder(name) { ngsid_config_default(&m_cfg); }
    ~NgSidBuilder() override { m_locked.clear(); remove(); }

    void setConfig(const ngsid_config &cfg);
    void setNoVolBurst(bool on);
    void setMute(unsigned mask);    /* bits 0-2 = voices, bit 3 = samples; for all chips */
    ngsid_config &config() { return m_cfg; }
    /* "SID 1, 2, 3" is the order in which the player locked the chips (base SID first) */
    ngsid *synth() const;           /* SID 1, or null */
    libsidplayfp::NgSid *chip() const;    /* SID 1, or null */
    unsigned count() const { return (unsigned)m_locked.size(); }
    libsidplayfp::NgSid *chipAt(unsigned n) const { return m_locked[n]; }
    void noteLock(libsidplayfp::NgSid *c);
    void noteUnlock(libsidplayfp::NgSid *c);
    double clockHz() const;

protected:
    libsidplayfp::sidemu *create() override;
    const char *getCredits() const override;

private:
    ngsid_config m_cfg;
    bool m_noBurst = false;
    unsigned m_mute = 0;
    std::vector<libsidplayfp::NgSid *> m_locked;    /* lock order = SID 1, 2, 3 */
};

#endif
