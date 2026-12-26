#!/usr/bin/env python3
"""acttest.py <recording: s16le stereo 44100>: which notes of tests/acttest.c sound, every 50 ms from the first sound on"""
import sys
import numpy as np
x = np.fromfile(sys.argv[1], '<i2').reshape(-1, 2).mean(1) / 32768
n, w = 2205, 4096
loud = np.nonzero(np.abs(x) > 0.003)[0]
if not len(loud): sys.exit('silence')
x = x[loud[0]:]
f = np.fft.rfftfreq(w * 4, 1 / 44100)
last, t0 = None, 0
for i in range(0, len(x) - w, n):
    s = np.abs(np.fft.rfft(x[i:i + w] * np.hanning(w), w * 4)) / w
    got = []
    for note in range(46, 92):
        hz = 440 * 2 ** ((note - 69) / 12)
        b = (f > hz * 0.98) & (f < hz * 1.02)
        near = (f > hz * 0.94) & (f < hz * 1.06)
        if s[b].max() > 0.004 and s[b].max() >= s[near].max() * 0.999: got.append(note)
    # (overtones of a lower note)
    got = [g for g in got if not any(g - d in got and s[np.abs(f - 440 * 2 ** ((g - 69) / 12)).argmin()] <
           s[np.abs(f - 440 * 2 ** ((g - d - 69) / 12)).argmin()] * 0.5 for d in (12, 19, 24, 28, 31))]
    if got != last:
        if last is not None: print('%5d - %5d ms  %s' % (t0, i / 44.1, ' '.join(map(str, last)) or '-'))
        last, t0 = got, i / 44.1
print('%5d ms -          %s' % (t0, ' '.join(map(str, last)) or '-'))
