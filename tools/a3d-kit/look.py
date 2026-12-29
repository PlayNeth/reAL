"""look.py - what a recording of the A3D kit holds (run.bat's 5 and 6)

    python3 tools/a3d-kit/look.py a3d.wav rec2.txt [rec1.txt]

First whether the 1000 Hz at its start is whole (an emulator that can't keep up leaves holes), then for each sound the level
of either ear, how much later the right ear hears it, and the level by octave; for a click, what comes when.  Needs numpy."""
import re, sys, wave
import numpy as np

w = wave.open(sys.argv[1])
rate, ch = w.getframerate(), w.getnchannels()
assert w.getsampwidth() == 2, "16-bit"
x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, ch)[:, :2] / 32768.0
db = lambda v: 10 * np.log10(max(v, 1e-12))

def lines(name):
    out = []
    for l in open(name, errors="replace"):
        m = re.match(r" *(\d+) (.*\S)", l)
        if m: out.append((int(m.group(1)) / 1000, m.group(2)))
    return out
ev = lines(sys.argv[2])
assert ev, "no times in " + sys.argv[2]
if ev[0][1] != "tone":                          # RUN2.BAT's: each sound by the one before it, the first by the first that is heard
    ev = None

n = rate // 100
if ev:
    # the tone: a sine of 1000 Hz fitted to each 10 ms; a hole or a jump shows in its phase and level
    n = rate // 100
    t = np.arange(len(x) // n * n)
    z = (x[:len(t), 0] * np.exp(-2j * np.pi * 1000 * t / rate)).reshape(-1, n).mean(1) * 2
    f = lambda a: np.abs(a)
    lev = np.median(f(z)[f(z) > 0.5 * f(z).max()]) if len(z) else 0
    pure = np.array([f(z[k]) > 0.7 * lev and np.sqrt(np.mean((x[k * n:(k + 1) * n, 0] - np.real(z[k] * np.exp(2j * np.pi * 1000 * t[k * n:(k + 1) * n] / rate))) ** 2)) < 0.1 * lev for k in range(len(z))])
    # its stretches (0.1 s or more), and all of it: those not more than 2 s apart
    runs, k = [], 0
    while k < len(pure):
        j = k
        while j < len(pure) and pure[j]: j += 1
        if j - k >= 10: runs.append((k, j))
        k = j + 1
    assert runs, "no tone in the recording"
    long = max(range(len(runs)), key=lambda k: runs[k][1] - runs[k][0])
    lo = hi = long
    while lo > 0 and runs[lo][0] - runs[lo - 1][1] < 200: lo -= 1
    while hi + 1 < len(runs) and runs[hi + 1][0] - runs[hi][1] < 200: hi += 1
    first, last = runs[lo][0], runs[hi][1]
    ph = np.unwrap(np.angle(z[first:last]))
    fit = np.polyfit(np.arange(len(ph)), ph, 1) if len(ph) > 2 else (0, 0)
    jumps = int(np.sum(np.abs(np.diff(ph) - np.median(np.diff(ph))) > 0.1)) if len(ph) > 2 else 0
    print(f"{rate} Hz, {len(x) / rate:.1f} s, loudest {20 * np.log10(max(np.abs(x).max(), 1e-6)):.1f} dB")
    print(f"tone: {(last - first) / 100:.2f} s from {first / 100:.2f} s, {20 * np.log10(max(lev, 1e-6)):.2f} dB, {1000 + fit[0] * 100 / 2 / np.pi:.3f} Hz, "
          f"{int((~pure[first:last]).sum())} of {last - first} parts broken, {jumps} jumps")
    if hi > lo: print("  whole from-to: " + ", ".join(f"{a / 100:.2f}-{b / 100:.2f}" for a, b in runs[lo:hi + 1]))

def part(at_, length):
    a = int(at_ * rate)
    return x[max(a, 0):max(a, 0) + int(length * rate)]
def octaves(s):
    p = np.abs(np.fft.rfft(s, axis=0)) ** 2 / len(s) ** 2 * 2
    q = np.fft.rfftfreq(len(s), 1 / rate)
    return [[db(p[(q >= c / 2 ** .5) & (q < c * 2 ** .5), e].sum()) for c in (125, 250, 500, 1000, 2000, 4000, 8000, 16000)] for e in (0, 1)]
if ev: base = last / 100 - ev[0][0] - 10               # the recording's time less the guest's, by the tone's end; then sound by sound
else:
    m = np.abs(x).max(1); loud = np.nonzero(m > 0.003)[0]
    assert len(loud), "nothing in the recording"
    heard = loud[np.r_[True, np.diff(loud) > rate // 5]] / rate            # each start after a fifth of a second of silence
    told = np.array([w + 0.6 * t.startswith("echo, ") for name in sys.argv[2:] for w, t in lines(name)])
    # what lines up the most sounds: the first ones can be missing
    def fits(b): return (np.abs(heard[:, None] - told - b).min(0) < 0.06).sum()
    base = float(max((h - t for h in heard for t in told), key=fits))
    print(f"{fits(base)} of {len(told)} sounds found where they should be")
    print(f"{rate} Hz, {len(x) / rate:.1f} s, loudest {20 * np.log10(max(m.max(), 1e-6)):.1f} dB")
for name in sys.argv[2:]:
    print(f"-- {name}")
    every = lines(name)
    for nr, (when, what) in enumerate(every):
        if what == "tone": continue
        click, start = "click" in what, when + base - 0.2
        late = what.startswith("echo, ")                             # (a click 0.6 s into its sound)
        if late:
            a = int((when + base + 0.5) * rate); m = np.abs(x[a:a + int(0.6 * rate)]).max(1)
            if not len(m) or m.max() < 1e-4: print(f"{what}: silent"); continue
            on = a + int(np.argmax(m > 0.1 * m.max())); one = rate // 1000; got = []
            for k in range(on - 5, on + int(0.45 * rate), one):
                b = np.abs(x[k:k + one])
                if not len(b) or b.max() <= 0.001 * m.max(): continue
                if got and k - got[-1][0] <= one: got[-1][0] = k     # (the same one's tail)
                else: got.append([k, b.max(0), k + int(b.max(1).argmax())])
            print(f"{what}: " + ", ".join(f"{(q - got[0][2]) * 1000 / rate:.2f} ms {20 * np.log10(v[0] + 1e-6):.1f}/{20 * np.log10(v[1] + 1e-6):.1f} dB" for _, v, q in got[:8]))
            continue
        short = nr + 1 < len(every) and every[nr + 1][0] - when < 1     # (0.5 s of noise, not one)
        s = part(start, 0.45 if click else 0.8 if short else 1.6)
        m = np.abs(s).max(1) if len(s) else np.zeros(1)
        if m.max() < 1e-4: print(f"{what}: silent"); continue
        on = int(np.argmax(m > 0.1 * m.max()))
        off = start + on / rate - when - (0.01 if click else 0)      # (the click is 10 ms into its sound)
        if abs(off - base) < 0.2: base = off
        if "click" in what:
            s = part(when + base - 0.02, 0.45)   # (its echo too)
            m, got = np.abs(s), []
            for k in range(0, len(s) - n, n):
                b = m[k:k + n]
                if b.max() > 0.02 * m.max(): got.append((k + int(b.max(1).argmax()), b.max(0)))
            keep = []
            for g in got:
                if not keep or g[0] - keep[-1][0] > rate // 50: keep.append(g)
            if not keep: print(f"{what}: silent"); continue
            t0 = keep[0][0]
            print(f"{what}: " + ", ".join(f"{(k - t0) * 1000 / rate:.2f} ms {20 * np.log10(v[0] + 1e-6):.1f}/{20 * np.log10(v[1] + 1e-6):.1f} dB" for k, v in keep[:8]))
            continue
        s = s[on + rate // 10:on + rate // 10 + rate * (3 if short else 7) // 10]
        if len(s) < rate // 5: print(f"{what}: only a tick"); continue
        l, r = s[:, 0], s[:, 1]
        m = 1 << int(np.ceil(np.log2(2 * len(s))))
        c = np.fft.irfft(np.conj(np.fft.rfft(l, m)) * np.fft.rfft(r, m), m)
        lag = rate // 500
        c = np.concatenate([c[-lag:], c[:lag + 1]])
        o = octaves(s)
        print(f"{what}: left {db(np.mean(l * l)):.1f} right {db(np.mean(r * r)):.1f} dB, right {(int(np.argmax(c)) - lag) * 1e6 / rate:+.0f} us")
        print("    left  " + " ".join(f"{v:6.1f}" for v in o[0]) + "\n    right " + " ".join(f"{v:6.1f}" for v in o[1]))
