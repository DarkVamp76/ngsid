#!/usr/bin/env python3
"""Resonance / mode mix part (Filter_Res_xxxx.sid from gen_sweep.py ... res). Usage: analyze_res.py name=file.wav [--rate-name=47983] ...
Per mode and resonance, at 5 cutoffs: the peak against the passband (dB) and where it is (Hz)."""
import sys
import numpy as np
import analyze as A

PLAN = [(m, r) for m in ('LP', 'BP', 'HP') for r in range(16)] + [(m, r) for m in ('LP+BP', 'LP+HP', 'BP+HP', 'ALL') for r in (0, 15)]
CUTS = [17, 51, 85, 136, 204]; FR = 30 * 19656 / 985248.0
A.STEP = FR; A.STEPS = len(CUTS); A.PASSES = len(PLAN)

def metrics(f, d, mode):
    c, r = A.smooth(f, d)
    if mode.startswith('LP') and 'HP' not in mode and 'BP' not in mode: ref = np.nanmean(r[(c >= 100) & (c <= 300)])
    elif mode == 'HP': ref = np.nanmax(r[c >= 6000])
    else: ref = 0.0
    i = int(np.nanargmax(r)); return float(r[i] - ref), float(c[i])

if __name__ == '__main__':
    rates = {a[7:].split('=')[0]: float(a.split('=')[1]) for a in sys.argv[1:] if a.startswith('--rate-')}
    runs = {}
    for a in sys.argv[1:]:
        if a.startswith('--'): continue
        n, p = a.split('=', 1); runs[n] = A.analyse(p, rates.get(n))
    names = list(runs)
    for ci in (1, 3):
        print('\ncutoff hi=%d   peak dB @ Hz   (%s)' % (CUTS[ci], ' | '.join(names)))
        for pi, (m, r) in enumerate(PLAN):
            print('%-6s res %2d  ' % (m, r) + '  |  '.join('%+5.1f @%6.0f' % metrics(runs[n][0], runs[n][1][pi, ci], m) for n in names))
