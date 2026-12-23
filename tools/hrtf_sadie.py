#!/usr/bin/env python3
"""Generate src/hrtf_ku100_data.h, reAL's built-in HRTF (hrtf=builtin), from the SADIE II database's KU100 dummy head.

usage: hrtf_sadie.py D1_48K_24bit_256tap_FIR_SOFA.sofa src/hrtf_ku100_data.h        (needs numpy and h5py)

Source: subject D1 (Neumann KU100) of the SADIE II database, AudioLab, University of York, 2018 (version 2-2,
https://zenodo.org/records/12092466, D1_HRIR_SOFA.zip), Apache License 2.0.  Its responses are diffuse-field equalised,
with the bass below about 200 Hz, which a small loudspeaker cannot measure, put back flat.

The data are 8,802 directions of 256 taps.  What is kept of them:
* rings at the measured elevations 9 to 15 degrees apart, from straight below to straight above, 5 degrees between
  directions near the horizon and more towards the poles (what they are heard as is as wide);
* the right half of each ring (azimuth 0..180): the head is built symmetric, so each direction is the average (of the
  levels in dB, and of the delays) of its two measurements, one on either side;
* for each ear 64 taps of minimum phase, and a whole-sample delay counted from the earliest of the whole set: for the
  louder ear where they fit the measured response best below 1.5 kHz, for the other so that the time between the ears
  there stays the measured one.  (Cut out of the response from its onset on, 64 taps lose
  the bass: 5 dB at 100 Hz, as part of it is spread before the onset);
* one factor for everything, so that the mean energy of the horizontal ring (both ears) is 0.82, the level of the
  ALchemy measurement reAL was tuned with, as 16-bit integers.
src/hrtf_sofa.c does the same to a SOFA file.
"""
import sys

import h5py
import numpy as np

TAPS, FADE, FFT = 64, 8, 4096
TARGET_E0 = 0.82
RINGS = [(-90, 1), (-75, 20), (-64.8, 30), (-54, 40), (-45, 45), (-35.3, 60), (-25, 72), (-15, 72), (0, 72), (15, 72),
         (25, 72), (35.3, 60), (45, 45), (54, 40), (64.8, 30), (75, 20), (90, 1)]


def spectrum_db(h):
    m = np.abs(np.fft.fft(h, FFT))
    return 20 * np.log10(np.maximum(m, m.max() * 1e-4))


def minimum_phase(db):
    """the minimum phase response with these levels, from the folded cepstrum, cut to TAPS"""
    c = np.fft.ifft(db * np.log(10) / 20).real
    c[1:FFT // 2] *= 2
    c[FFT // 2 + 1:] = 0
    h = np.fft.ifft(np.exp(np.fft.fft(c))).real[:TAPS].copy()
    h[TAPS - FADE:] *= 0.5 + 0.5 * np.cos(np.pi * (np.arange(FADE) + 1) / FADE)
    return h


LOW = np.abs(np.fft.fftfreq(FFT, 1 / 48000)) < 1500


def lag(x, y, lo, hi):
    """by how many samples x is later than y, by what is below 1.5 kHz (to a fraction)"""
    c = np.fft.ifft(np.fft.fft(x, FFT) * np.conj(np.fft.fft(y, FFT)) * LOW).real
    k = max(range(lo, hi + 1), key=lambda i: c[i])
    a, b, d = c[k - 1], c[k], c[(k + 1) % FFT]
    return k + 0.5 * (a - d) / (a - 2 * b + d)


def delays_of(ir, h):
    """where each ear's h goes in the measured response"""
    loud = int(np.abs(ir[1]).max() > np.abs(ir[0]).max())
    at = [0.0, 0.0]
    at[loud] = lag(ir[loud], h[loud], 0, ir.shape[1] - 1)
    at[1 - loud] = at[loud] + lag(ir[1 - loud], ir[loud], -48, 48) - lag(h[1 - loud], h[loud], -48, 48)
    return np.array(at)


def build(irs, where):
    """(half rings' directions) -> delays and taps, [ring order][ear: left, right]"""
    delays, taps = [], []
    for el, n in RINGS:
        for k in range(n // 2 + 1):
            az = k * 360.0 / n                           # clockwise; SOFA's goes the other way round
            one, other = irs[where((360 - az) % 360, el)], irs[where(az, el)]
            other = other[::-1]                          # (the other side's measurement has the ears swapped)
            h = np.array([minimum_phase((spectrum_db(one[e]) + spectrum_db(other[e])) / 2) for e in (0, 1)])
            delays.append((delays_of(one, h) + delays_of(other, h)) / 2)
            taps.append(h)
    return np.array(delays), np.array(taps)


def load(path):
    f = h5py.File(path, "r")
    irs, pos = f["Data.IR"][:].astype(float), f["SourcePosition"][:]
    assert f["Data.SamplingRate"][0] == 48000 and irs.shape[1:] == (2, 256) and not f["Data.Delay"][:].any()
    index = {}
    for i, (a, e, _) in enumerate(pos):
        index.setdefault((round(a * 10) % 3600, round(e * 10)), i)
    return irs, pos, lambda az, el: index[(0 if abs(el) == 90 else round(az * 10) % 3600, round(el * 10))]


def main():
    src, dst = sys.argv[1], sys.argv[2]
    irs, _, where = load(src)
    delays, taps = build(irs, where)
    delays = np.rint(delays - delays.min()).astype(int)
    first = sum(n // 2 + 1 for el, n in RINGS if el < 0)
    n0 = dict(RINGS)[0]
    e = (taps[first:first + n0 // 2 + 1] ** 2).sum((1, 2))
    e0 = (e.sum() * 2 - e[0] - e[-1]) / n0               # (the full circle)
    taps *= np.sqrt(TARGET_E0 / e0)
    q = 32767.0 / np.abs(taps).max()
    coef = np.rint(taps * q).astype(int)
    assert 0 <= delays.min() and delays.max() < 256

    def rows(v, width=118):
        line = "   "
        for x in v:
            s = " %d," % x
            if len(line) + len(s) > width:
                yield line
                line = "   "
            line += s
        yield line

    with open(dst, "w", newline="\n") as f:
        f.write("""/* reAL - built-in HRTF data (hrtf=builtin).  Generated by tools/hrtf_sadie.py: do not edit.
 *
 * Derived from subject D1 (Neumann KU100 dummy head) of the SADIE II database,
 * https://www.york.ac.uk/sadie-project/database.html (version 2-2, https://zenodo.org/records/12092466).
 * Modified: fewer directions, both sides averaged, made minimum phase, shortened, scaled (see the tool).
 *   This product includes data developed at The Audio Lab, University of York, UK (Cal Armstrong, Lewis Thresh,
 *   Gavin Kearney) as part of the SADIE Project.
 *   Copyright 2018, University of York.  Licensed under the Apache License, Version 2.0; you may not use this file
 *   except in compliance with the License: see LICENSE-HRTF, or http://www.apache.org/licenses/LICENSE-2.0.
 * C. Armstrong, L. Thresh, D. Murphy, G. Kearney, "A Perceptual Evaluation of Individual and Non-Individual HRTFs: A
 * Case Study of the SADIE II Database", Applied Sciences 8(11), 2029, 2018.
 *
 * Each ring's right half, azimuths k * 360 / n_az clockwise for k = 0 .. n_az / 2, { left ear, right ear }; the left
 * half is its mirror image with the ears swapped.  Delays are whole samples at 48 kHz; coefficient = value / KU100_Q. */
""")
        f.write(f"#define KU100_RATE  48000\n#define KU100_TAPS  {TAPS}\n#define KU100_RINGS {len(RINGS)}\n")
        f.write(f"#define KU100_HALF  {len(coef)}\n#define KU100_Q     {q:.4f}f\n\n")
        f.write("static const struct { float el; uint16_t n_az; } ku100_rings[KU100_RINGS] = {\n")
        f.write("\n".join(rows([]))[:0])
        f.write("    " + " ".join("{ %.1ff, %d }," % r for r in RINGS[:9]) + "\n")
        f.write("    " + " ".join("{ %.1ff, %d }," % r for r in RINGS[9:]) + "\n};\n\n")
        f.write("static const uint8_t ku100_delay[KU100_HALF][2] = {\n")
        for i in range(0, len(delays), 12):
            f.write("    " + " ".join("{ %d, %d }," % tuple(d) for d in delays[i:i + 12]) + "\n")
        f.write("};\n\nstatic const int16_t ku100_coef[KU100_HALF][2][KU100_TAPS] = {\n")
        for lr in coef:
            f.write("    {\n" + "".join("    {\n" + "\n".join("    " + r for r in rows(c, 114)) + "\n    },\n" for c in lr) + "    },\n")
        f.write("};\n")
    print(f"wrote {dst}: {sum(n for _, n in RINGS)} directions ({len(coef)} stored), {len(coef) * (2 * 2 * TAPS + 2)} bytes")


if __name__ == "__main__":
    main()
