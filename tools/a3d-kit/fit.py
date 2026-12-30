"""fit.py - A3D's rules out of a recording of the kit's RUN.BAT, RUN2.BAT or RUN3.BAT

    python3 tools/a3d-kit/fit.py a3d.wav rec3.txt [rec4.txt ...] ["ref=8 ahead, absorb 0.06=0.053"]

The program's logs give the times; all of one recording's together, as their clock is found from them.  For each
  noise   its level in either ear, and against the log's first "1 ahead" or "at 0 1": the level of the low frequencies and the pole of
          the low-pass, run twice, that is nearest to the rest (rl_a3d_pole's; "off": how near, in dB)
  1000 Hz the frequency
  click   each echo: how much later, its level in either ear against the click itself, and its treble (4800 to 9600 Hz) against its low
          frequencies.  RUN3.BAT's are against the one of the wall 24 away, which comes when the others are over
A3D 1.x gives each ear its own angle, which near by changes the treble: its poles come out up to 0.08 low against one from
another distance, and to 0.001 against one from the same (ref=: that sound, and its own pole).
src/a3dlaw.c, src/a3dwalk.c, rl_spatial_echo_pan and tests/test_a3dlaw.c are made from these.  Needs numpy."""
import sys, wave
import numpy as np

own = next((a[4:].rsplit("=", 1) for a in sys.argv if a.startswith("ref=")), None)
sys.argv = [a for a in sys.argv if not a.startswith("ref=")]
w = wave.open(sys.argv[1]); r = w.getframerate()
assert w.getsampwidth() == 2 and w.getnchannels() == 2 and r == 48000, "16-bit stereo at 48000 Hz"
x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, 2) / 32768.0
logs = [[(int(l[:7]) / 1000, l[7:].strip()) for l in open(f, errors="replace") if l[:7].strip().isdigit()] for f in sys.argv[2:]]
click = lambda n: n.startswith("echo")
at = np.array([t + 0.6 * click(n) for g in logs for t, n in g])                     # (a click comes 0.6 s after its line)

# the program's clock against the recording's: where most lines have a sound that starts
heard = np.nonzero(np.abs(x).max(1) > 0.003)[0]
heard = heard[np.r_[True, np.diff(heard) > r // 50]] / r
clock = max((h - t for h in heard for t in at), key=lambda c: (np.abs(heard[:, None] - at - c).min(0) < 0.05).sum())

# the programs' noise, which both make the same way
s, v = 1, []
for k in range(r):
    s = (s * 1664525 + 1013904223) & 0xffffffff
    v.append(int(((s >> 16) - 32768) / 4))
noise = np.array(v) / 32768.0
db = lambda p: 10 * np.log10(np.maximum(p, 1e-20))
M = 1 << 17
bins = np.fft.rfftfreq(M, 1 / r)
edge = np.geomspace(150, 9000, 40); mid = np.sqrt(edge[1:] * edge[:-1])
bands = [(bins >= a) & (bins < b) for a, b in zip(edge, edge[1:])]
pole_db = lambda p: 20 * np.log10((1 - p) ** 2 / (1 - 2 * p * np.cos(2 * np.pi * mid / r) + p * p))
poles = np.linspace(0, 0.985, 986); table = np.array([pole_db(p) for p in poles]) - (pole_db(float(own[1])) if own else 0)

def spectrum(t, long):
    """what plays from t on, in bands, the left ear's: 0.44 s (or 0.25) of it, lined up on the noise"""
    a, n = (26000, 21000) if long else (6000, 12000)
    g = x[int((t - 0.05) * r):][:r + 4000]
    f = np.fft.rfft(noise, 1 << 18)
    q = int(np.argmax(np.abs(np.fft.irfft(np.fft.rfft(g.mean(1), 1 << 18) * np.conj(f) / (np.abs(f) + 1e-9)))[:4000]))
    z = np.abs(np.fft.rfft(g[q + a:q + a + n, 0] * np.hanning(n), M)) ** 2
    return db(np.array([z[b].sum() for b in bands]))

for g in logs:
    rows = [(t + clock, n) for t, n in g]
    gap = np.median(np.diff([t for t, n in rows if not click(n)])) if sum(not click(n) for t, n in rows) > 1 else 0
    ref = next((spectrum(t, gap > 1) for t, n in rows if (n == own[0] if own else n == "1 ahead" or n.startswith("at 0 1,"))), None)
    for t, n in rows:
        if click(n) or n.startswith("fade"):
            continue
        q = x[int((t + 0.15) * r):int((t + 0.15 + min(0.4, gap / 2)) * r)]
        out = "%-56s L %6.1f R %6.1f dB" % (n[:56], *db((q ** 2).mean(0)))
        if n.startswith("1000 Hz"):
            q = x[int((t + 0.2) * r):int((t + 1.0) * r)].sum(1)
            out += "  %.2f Hz" % (np.abs(np.fft.rfft(q * np.hanning(len(q)), 1 << 21)).argmax() * r / (1 << 21))
        elif np.abs(q).max() > 3e-4:
            if ref is not None:
                d = spectrum(t, gap > 1) - ref - table; low = d[:, :6].mean(1); off = np.sqrt(((d - low[:, None]) ** 2).mean(1)); k = off.argmin()
                out += "  low %6.2f dB, pole %.3f, off %.2f" % (low[k], poles[k], off[k])
        print(out)

    # clicks
    F = np.fft.rfftfreq(8192, 1 / r)
    lv = lambda q, lo=150, hi=600: db((np.abs(np.fft.rfft(q, 8192, axis=0))[(F >= lo) & (F < hi)] ** 2).mean(0))
    got = {}
    for t, n in rows:
        if click(n):
            q = x[int((t + 0.5) * r):int((t + 1.1) * r)]; k = int(np.argmax(np.abs(q).max(1) > 0.1 * np.abs(q).max()))
            got[n[6:]] = q[max(0, k - 30):k + int(0.4 * r)]
    alone = next((q for n, q in got.items() if "24 away" in n), None)
    for n, q in got.items():
        if n == "none" or not len(q): continue
        d = lv(q[:200] if alone is None else alone[:300]).mean()
        e = q.copy(); e[:200 if "24 away" not in n else 1000] = 0
        if alone is not None and "24 away" not in n:
            k = min(len(q), len(alone)); e = q[:k] - alone[:k]; e = e[:1400] if "12 away" not in n else e[:2700]
        k = int(np.abs(e).max(1).argmax())
        if np.abs(e).max() < 2.5 / 32768: print("%-56s no echo" % n[:56]); continue
        z = e[max(0, k - 60):k + 400]
        print("%-56s %6.2f ms, L %6.1f R %6.1f dB, treble L %6.1f R %6.1f" % (n[:56], (k - 30) * 1000 / r, *(lv(z) - d), *(lv(z, 4800, 9600) - lv(z))))
