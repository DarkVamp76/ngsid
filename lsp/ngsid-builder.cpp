/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ngsid-builder.h"
#include "ngsid-emu.h"

#include <new>

libsidplayfp::sidemu *NgSidBuilder::create()
{
    try
    {
        libsidplayfp::NgSid *e = new libsidplayfp::NgSid(this);
        e->setConfig(m_cfg);
        e->setNoVolBurst(m_noBurst);
        for (unsigned v = 0; v < 4; v++) e->voice(v, (m_mute >> v) & 1u);
        return e;
    }
    catch (std::bad_alloc const &)
    {
        m_errorBuffer.assign(name()).append(" ERROR: Unable to create ngSid object");
        return nullptr;
    }
}

const char *NgSidBuilder::getCredits() const { return libsidplayfp::NgSid::getCredits(); }

void NgSidBuilder::setConfig(const ngsid_config &cfg)
{
    m_cfg = cfg;
    for (libsidplayfp::NgSid *e : m_locked) e->setConfig(m_cfg);
}

void NgSidBuilder::setMute(unsigned mask)
{
    m_mute = mask;
    for (libsidplayfp::NgSid *e : m_locked)
        for (unsigned v = 0; v < 4; v++) e->voice(v, (mask >> v) & 1u);
}

ngsid *NgSidBuilder::synth() const
{
    return m_locked.empty() ? nullptr : m_locked[0]->synth();
}

void NgSidBuilder::noteLock(libsidplayfp::NgSid *c) { c->setChipNo((int)m_locked.size()); m_locked.push_back(c); }

void NgSidBuilder::noteUnlock(libsidplayfp::NgSid *c)
{
    for (size_t i = 0; i < m_locked.size(); i++)
        if (m_locked[i] == c) { m_locked.erase(m_locked.begin() + (long)i); break; }
}

void NgSidBuilder::setNoVolBurst(bool on)
{
    m_noBurst = on;
    for (libsidplayfp::NgSid *e : m_locked) e->setNoVolBurst(on);
}

libsidplayfp::NgSid *NgSidBuilder::chip() const
{
    return m_locked.empty() ? nullptr : m_locked[0];
}

double NgSidBuilder::clockHz() const
{
    libsidplayfp::NgSid *c = chip();
    return c ? c->clockHz() : 985248.0;
}
