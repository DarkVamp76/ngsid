#!/usr/bin/env python3
"""Searches the reSIDfp 6581 filter settings (curve, range) that fit a recording of the real chip best.
Usage: fit6581.py hw.wav [rate]   (the recording of Filter_Sweep_6581.sid; only the first pass, LP res 0, is rendered and compared)
Needs ../../render_wav and the tune Filter_Sweep_6581.sid (gen_sweep.py)."""
import os, subprocess, sys, tempfile
import numpy as np
import analyze

here = os.path.dirname(os.path.abspath(__file__)); root = os.path.abspath(os.path.join(here, '..', '..'))
hw_path = sys.argv[1]; rate = float(sys.argv[2]) if len(sys.argv) > 2 else 47983
sid = os.path.expanduser('~/Musik/sid/Filter_Sweep_6581.sid')
analyze.PASSES = 1
hf, hres, _ = analyze.analyse(hw_path, rate)

def err(curve, rng, passes=1):
    env = dict(os.environ, NGSID_F6581_CURVE=str(curve), NGSID_F6581_RANGE=str(rng))
    with tempfile.TemporaryDirectory() as d:
        w = os.path.join(d, 's.wav'); subprocess.run([os.path.join(root, 'render_wav'), sid, w, '16'], env=env, check=True, capture_output=True)
        f, r, _ = analyze.analyse(w)
    tot = []; 
    for s in range(1, 13):
        c, a = analyze.smooth(hf, hres[0, s]); c2, b = analyze.smooth(f, r[0, s])
        m = (c >= 100) & (c <= 16000); tot.append(np.nanmean((a[m] - b[m]) ** 2))
    return float(np.sqrt(np.nanmean(tot)))

if __name__ == '__main__':
    grid = [(c, r) for c in np.linspace(0, 1, 11) for r in np.linspace(0, 1, 11)]
    res = sorted(((err(c, r), c, r) for c, r in grid))
    print('best (rms dB, curve, range):'); [print('%.2f  curve %.2f  range %.2f' % x) for x in res[:8]]
    print('now (0.5 / 0.5): %.2f' % err(0.5, 0.5))
