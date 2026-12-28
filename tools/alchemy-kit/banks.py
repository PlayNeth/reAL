#!/usr/bin/env python3
"""banks.py <folder of ms-banks.txt and .wav>: which sound each note of tests/banktest.c is: its level, and how far its
spectrum is (dB) from the same program's on bank 0 as the synthesizer starts"""
import re, sys, wave
import numpy as np
d = sys.argv[1]
w = wave.open(d + '/ms-banks.wav'); r = w.getframerate()
x = np.frombuffer(w.readframes(10 ** 9), '<i2').reshape(-1, w.getnchannels()).sum(1) / 65536.0
notes = [(int(m[1]) / 1000, m[2]) for m in (re.match(r'\s*(\d+) ms (.*)', l) for l in open(d + '/ms-banks.txt', errors='replace')) if m]
e = np.array([np.sqrt((x[i:i + r // 200] ** 2).mean()) for i in range(0, len(x) - r // 200, r // 200)])
start = np.nonzero(e > 1e-3)[0][0] / 200 - notes[0][0]
def seg(t):
    a = int((t + start + 0.01) * r); return x[a:a + int(0.3 * r)]
def spec(s):
    p = np.abs(np.fft.rfft(s * np.hanning(len(s)))) ** 2; f = np.fft.rfftfreq(len(s), 1 / r); n = np.geomspace(60, 9000, 60)
    return np.array([10 * np.log10(p[(f >= lo) & (f < hi)].sum() + 1e-6) for lo, hi in zip(n, n[1:])])
ref = {}
for t, what in notes:
    s = seg(t); key = re.search(r'program \d+|kit', what)[0]; lv = 20 * np.log10(np.sqrt((s ** 2).mean()) + 1e-6); sp = spec(s)
    ref.setdefault(key, sp); a = ref[key]; m = a > a.max() - 40
    print('%-40s %6.1f dB, %5.1f from the first' % (what, lv, np.sqrt(((sp - a)[m] ** 2).mean())))
