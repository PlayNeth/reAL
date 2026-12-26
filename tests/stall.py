#!/usr/bin/env python3
"""stall.py <recording: s16le stereo 44100>: acttest stall's clicks (4 kHz) and the time from each to its note (523 Hz);
stall.py <recording> same: the gaps in acttest same's sound"""
import sys
import numpy as np
x = np.fromfile(sys.argv[1], '<i2').reshape(-1, 2).mean(1) / 32768
W, H = 441, 88                          # windows of 10 ms, every 2 ms
def level(hz, w):
    e = np.exp(-2j * np.pi * hz * np.arange(w) / 44100) * np.hanning(w)
    return np.array([abs(np.dot(x[i:i + w], e)) for i in range(0, len(x) - 4 * W, H)]) / w
def onsets(v, thr, quiet):
    out, last = [], -10 ** 9
    for i in np.nonzero(v > thr)[0]:
        if i - last > quiet: out.append(i * H / 44.1)
        last = i
    return out
if len(sys.argv) > 2:                   # acttest same: no clicks, the sound is to go on
    v = np.array([abs(x[i:i + 882]).max() < 200 / 32768 for i in range(0, len(x) - 882, 882)])
    on = np.nonzero(~v)[0]
    v = v[on[0]:on[-1]] if len(on) else v
    gaps = int(v[:1].sum() + (v[1:] & ~v[:-1]).sum())
    print('%.2f s of sound, silent for %.2f s of it in %d gaps' % (len(v) / 50, v.sum() / 50, gaps))
    sys.exit()
clicks, notes = onsets(level(4000, W), 0.02, 100), onsets(level(523.25, 2 * W), 0.012, 60)
for c in clicks:
    n = [t for t in notes if t > c + 20]
    print('click at %6.0f ms, its note %s ms after' % (c, '%4.0f' % (n[0] - c) if n else 'never'))
