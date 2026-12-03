#!/usr/bin/env python3
"""Filter sweep test tunes (PSID, hand assembled): white noise on voice 1 through the filter.

1.5 s unfiltered noise (the level reference and the alignment mark), then 9 passes (LP, BP, HP x resonance 0, 8, 15)
of 16 cutoff steps (hi byte 0, 17 ... 255) of 0.8 s each, then silence. Two files: the header asks for the 6581 or the 8580.
Usage: gen_sweep.py <outdir> [sweep|res] [sustain 0..15 = input level]"""
import struct, sys, os

CODE_BASE = 0x1000
KIND = sys.argv[2] if len(sys.argv) > 2 else 'sweep'
SUSTAIN = int(sys.argv[3]) if len(sys.argv) > 3 else 15        # the level of the noise going into the filter (15 = full): a quieter input shows whether the real chip saturates
# sweep: 9 passes (LP, BP, HP x resonance 0, 8, 15) x 16 cutoffs. res: every resonance 0..15 (LP, BP, HP) and the mode mixes, 5 cutoffs each.
if KIND == 'sweep':
    PLAN = [(m, r) for m in (0x10, 0x20, 0x40) for r in (0, 8, 15)]; CUTS = [i * 17 for i in range(16)]; STEP_FRAMES = 40
else:
    PLAN = [(m, r) for m in (0x10, 0x20, 0x40) for r in range(16)] + [(m, r) for m in (0x30, 0x50, 0x60, 0x70) for r in (0, 15)]
    CUTS = [17, 51, 85, 136, 204]; STEP_FRAMES = 30
INTRO, STEPS, PASSES = 75, len(CUTS), len(PLAN)
code = bytearray(); labels = {}; fix = []

def L(n): labels[n] = CODE_BASE + len(code)
def b(*x): code.extend(x)
def abs_(op, n): code.append(op); fix.append((len(code), n, 'abs')); code.extend((0, 0))
VCNT, VSTEP, VPASS, VINTRO = 0x1F00, 0x1F01, 0x1F02, 0x1F03     # variables in plain RAM at the end of the tune's own page
def sta_ram(a): b(0x8D, a & 255, a >> 8)
def lda_ram(a): b(0xAD, a & 255, a >> 8)
def inc_ram(a): b(0xEE, a & 255, a >> 8)
def dec_ram(a): b(0xCE, a & 255, a >> 8)
def ldx_ram(a): b(0xAE, a & 255, a >> 8)
def rel(op, n): code.append(op); fix.append((len(code), n, 'rel')); code.append(0)

abs_(0x4C, 'init'); abs_(0x4C, 'play')                         # $1000 init, $1003 play
L('init')
b(0xA2, 0x18, 0xA9, 0x00)                                      # LDX #$18 ; LDA #0
L('clr'); abs_(0x9D, 'sid0'); b(0xCA); rel(0x10, 'clr')        # STA $D400,X ; DEX ; BPL
sid = lambda r: 0xD400 + r
def sta(reg): code.extend((0x8D, sid(reg) & 255, sid(reg) >> 8))
b(0xA9, 0x80); sta(1)                                          # frequency hi $80: the noise shifts fast, flat to the top
b(0xA9, 0x00); sta(5); b(0xA9, SUSTAIN << 4); sta(6)                   # attack/decay 0, sustain 15
b(0xA9, 0x0F); sta(0x18)                                       # volume 15, no filter mode
b(0xA9, 0x81); sta(4)                                          # noise + gate
b(0xA9, INTRO); sta_ram(VINTRO); b(0xA9, 0x00); sta_ram(VCNT); sta_ram(VSTEP); sta_ram(VPASS); b(0x60)
L('play')
lda_ram(VINTRO); rel(0xF0, 'main')
dec_ram(VINTRO); rel(0xD0, 'ret'); abs_(0x4C, 'apply')
L('main')
lda_ram(VPASS); b(0xC9, PASSES); rel(0xB0, 'ret')                  # finished
inc_ram(VCNT); lda_ram(VCNT); b(0xC9, STEP_FRAMES); rel(0xD0, 'ret')
b(0xA9, 0x00); sta_ram(VCNT); inc_ram(VSTEP); lda_ram(VSTEP); b(0xC9, STEPS); rel(0xD0, 'cut')
b(0xA9, 0x00); sta_ram(VSTEP); inc_ram(VPASS); lda_ram(VPASS); b(0xC9, PASSES); rel(0xD0, 'apply')
b(0xA9, 0x80); sta(4); b(0x60)                                 # the end: gate off (silence)
L('apply')
ldx_ram(VPASS); abs_(0xBD, 'modetab'); sta(0x18); abs_(0xBD, 'restab'); sta(0x17)
L('cut')
ldx_ram(VSTEP); abs_(0xBD, 'cuttab'); sta(0x16); b(0xA9, 0x00); sta(0x15)
L('ret'); b(0x60)
L('modetab'); code.extend(m | 0x0F for m, r in PLAN)
L('restab'); code.extend((r << 4) | 1 for m, r in PLAN)
L('cuttab'); code.extend(CUTS)
labels['sid0'] = 0xD400
for pos, n, kind in fix:
    a = labels[n]
    if kind == 'abs': code[pos:pos + 2] = struct.pack('<H', a)
    else:
        d = a - (CODE_BASE + pos + 1)
        assert -128 <= d <= 127, n
        code[pos] = d & 255

def sid_file(model, name):
    h = bytearray(0x7C)
    h[0:4] = b'PSID'; struct.pack_into('>HHHHHHHI', h, 4, 2, 0x7C, 0, labels['init'], labels['play'], 1, 1, 0)
    for off, s in ((0x16, name), (0x36, 'filter lab'), (0x56, 'ngSid')): h[off:off + len(s)] = s.encode()
    struct.pack_into('>H', h, 0x76, 0x04 | (1 << 4 if model == 6581 else 2 << 4))   # PAL, SID model
    return bytes(h) + struct.pack('<H', CODE_BASE) + bytes(code)

out = sys.argv[1] if len(sys.argv) > 1 else '.'
os.makedirs(out, exist_ok=True)
for m in (6581, 8580):
    nm = ('Filter_Sweep' if KIND == 'sweep' else 'Filter_Res') + ('' if SUSTAIN == 15 else '_s%d' % SUSTAIN)
    open(os.path.join(out, '%s_%d.sid' % (nm, m)), 'wb').write(sid_file(m, '%s %d' % (nm.replace('_', ' '), m)))
print('written to', out, '- length %.1f s' % (INTRO / 50.125 + PASSES * STEPS * STEP_FRAMES / 50.125))
