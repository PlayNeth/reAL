#!/usr/bin/env python3
"""banks.py <folder of ms-banks.txt and .wav> [name]: which sound each note of tests/banktest.c is: its level, and how far its
spectrum is (dB) from the same program's on bank 0 as the synthesizer starts"""
import re, sys, wave
import numpy as np
d = sys.argv[1]; name = sys.argv[2] if len(sys.argv) > 2 else 'ms-banks'
w = wave.open(d + '/' + name + '.wav'); r = w.getframerate()
x = np.frombuffer(w.readframes(10 ** 9), '<i2').reshape(-1, w.getnchannels()) / 65536.0
lr = x; x = x.sum(1)
notes = [(int(m[1]) / 1000, m[2]) for m in (re.match(r'\s*(\d+) ms (.*)', l) for l in open(d + '/' + name + '.txt', errors='replace')) if m]
e = np.array([np.sqrt((x[i:i + r // 200] ** 2).mean()) for i in range(0, len(x) - r // 200, r // 200)])
# where the notes' times are in the recording: where most of them begin loud after quiet (the first can come late)
def fits(o):
    k = [int(round((t + o) * 200)) for t, _ in notes]
    return sum(min(e[a + 2:a + 12].mean(), 0.02) - min(e[a - 8:a - 1].mean(), 0.02) for a in k if a >= 8 and a + 12 < len(e))
start = max(np.arange(-1, 4, 0.005), key=fits)
def seg(t):
    a = int((t + start + 0.01) * r); return x[a:a + int(0.3 * r)]
def spec(s):
    p = np.abs(np.fft.rfft(s * np.hanning(len(s)))) ** 2; f = np.fft.rfftfreq(len(s), 1 / r); n = np.geomspace(60, 9000, 60)
    return np.array([10 * np.log10(p[(f >= lo) & (f < hi)].sum() + 1e-6) for lo, hi in zip(n, n[1:])])
ref = {}
for t, what in notes:
    s = seg(t)
    if len(s) < r // 5: continue
    key = re.findall(r'program \d+|kit', what)[-1]; a = int((t + start + 0.01) * r)
    side = [20 * np.log10(np.sqrt((lr[a:a + int(0.3 * r), c] ** 2).mean()) + 1e-6) for c in (0, -1)]; lv = 20 * np.log10(np.sqrt((s ** 2).mean()) + 1e-6); sp = spec(s)
    ref.setdefault(key, sp); a = ref[key]; m = a > a.max() - 40
    print('%-58s %6.1f dB, %5.1f from the first; left - right %5.1f' % (what, lv, np.sqrt(((sp - a)[m] ** 2).mean()), side[0] - side[1]))
