#!/usr/bin/env python3
"""Filter response out of a recording of Filter_Sweep_xxxx.sid (see gen_sweep.py).
Usage: analyze.py name=file.wav [name=file.wav ...] [--rate-<name>=47983] [--png out.png]
Every cutoff step is compared with the unfiltered intro noise: the response in dB per frequency, and for each pass the -3 dB corner (LP, HP) or the peak (BP)."""
import sys, wave
import numpy as np

FRAME = 19656 / 985248.0                                   # PAL frame in s
INTRO, STEP, STEPS, PASSES = 75 * FRAME, 40 * FRAME, 16, 9
MODES = ['LP', 'BP', 'HP']; RES = [0, 8, 15]
NFFT = 4096

def load(path):
    w = wave.open(path); n = w.getnframes(); ch = w.getnchannels(); rate = w.getframerate()
    a = np.frombuffer(w.readframes(n), dtype='<i2').reshape(-1, ch).astype(np.float64) / 32768.0
    return rate, a.mean(axis=1)

def spectrum(x, rate):
    if len(x) < NFFT: return None
    win = np.hanning(NFFT); acc = np.zeros(NFFT // 2 + 1); k = 0
    for s in range(0, len(x) - NFFT + 1, NFFT // 2):
        acc += np.abs(np.fft.rfft(x[s:s + NFFT] * win)) ** 2; k += 1
    return acc / k

def analyse(path, rate_override=None):
    rate, x = load(path)
    if rate_override: rate = rate_override
    env = np.abs(x); thr = max(env.max() * 0.05, 1e-4)
    on = int(np.argmax(env > thr))
    freqs = np.fft.rfftfreq(NFFT, 1.0 / rate)
    ref = spectrum(x[on + int(0.3 * rate):on + int((INTRO - 0.1) * rate)], rate)
    out = np.zeros((PASSES, STEPS, len(freqs)))
    for p in range(PASSES):
        for s in range(STEPS):
            t0 = on + int((INTRO + (p * STEPS + s) * STEP + 0.25) * rate)
            sp = spectrum(x[t0:t0 + int(0.5 * rate)], rate)
            out[p, s] = 10 * np.log10((sp + 1e-20) / (ref + 1e-20)) if sp is not None else np.nan
    return freqs, out, on / rate

def smooth(f, d):                                           # 1/3 octave, for reading
    c = np.array([40 * 2 ** (i / 3) for i in range(0, 25) if 40 * 2 ** (i / 3) < 19000])
    r = [np.nanmean(d[(f >= x / 2 ** (1 / 6)) & (f < x * 2 ** (1 / 6))]) for x in c]
    return c, np.array(r)

def corner(f, d, mode):
    """LP/HP: frequency where the response is 3 dB under the passband (interpolated, log f); BP: the peak. nan if it never gets there."""
    c, r = smooth(f, d)
    if mode == 1: return c[int(np.nanargmax(r))]
    if mode == 0:
        ref = np.nanmean(r[(c >= 100) & (c <= 400)]); idx = [k for k in range(len(c)) if r[k] < ref - 3 and c[k] > 400]
        if not idx or idx[0] == 0: return float('nan')
        k = idx[0]; a, b = r[k - 1], r[k]
        return c[k - 1] * (c[k] / c[k - 1]) ** ((a - (ref - 3)) / (a - b)) if a != b else c[k]
    top = np.nanmax(r[(c >= 4000)]); idx = [k for k in range(len(c) - 1, -1, -1) if r[k] < top - 3 and c[k] < 12000]
    if not idx or idx[0] == len(c) - 1: return float('nan')
    k = idx[0]; a, b = r[k + 1], r[k]
    return c[k + 1] * (c[k] / c[k + 1]) ** ((a - (top - 3)) / (a - b)) if a != b else c[k]

def peak_db(f, d, mode):
    """resonance: highest point against the passband (LP: 100..400 Hz, HP: the top, BP: the 3 dB of its own side is not defined: raw level)"""
    c, r = smooth(f, d)
    ref = np.nanmean(r[(c >= 100) & (c <= 400)]) if mode == 0 else (np.nanmax(r[c >= 4000]) if mode == 2 else 0.0)
    return float(np.nanmax(r) - ref)

if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    png = None
    for a in sys.argv[1:]:
        if a.startswith('--png='): png = a[6:]
    rates = {a[7:].split('=')[0]: float(a.split('=')[1]) for a in sys.argv[1:] if a.startswith('--rate-')}
    res = {}
    for a in args:
        name, path = a.split('=', 1)
        res[name] = analyse(path, rates.get(name)); print('%s: onset %.3f s' % (name, res[name][2]))
    names = list(res)
    print('\ncorner / peak frequency (Hz) per pass and cutoff step (hi byte = step*17):')
    for p in range(PASSES):
        print('\n%s res %d' % (MODES[p // 3], RES[p % 3]))
        print('step  ' + ''.join('%20s' % n for n in names))
        for s in range(0, STEPS):
            print('%4d  ' % s + ''.join('%8.0f Hz %+5.1f dB' % (corner(res[n][0], res[n][1][p, s], p // 3), peak_db(res[n][0], res[n][1][p, s], p // 3)) for n in names))
    if png:
        import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
        fig, ax = plt.subplots(3, 3, figsize=(18, 12))
        for p in range(PASSES):
            a = ax[p // 3][p % 3]
            for ni, n in enumerate(names):
                f, o, _ = res[n]
                for s in range(1, STEPS, 3):
                    c, r = smooth(f, o[p, s]); a.semilogx(c, r, color=['C0', 'C3', 'C2'][ni % 3], alpha=0.35 + 0.65 * s / STEPS, lw=1.2)
            a.set_title('%s res %d' % (MODES[p // 3], RES[p % 3])); a.set_ylim(-60, 25); a.grid(True, alpha=0.3)
        fig.legend(names, loc='upper right'); fig.tight_layout(); fig.savefig(png, dpi=80)
        print('png', png)
