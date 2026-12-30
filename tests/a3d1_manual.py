"""a3d1_manual.py - what tools/a3d-kit/fit.py makes of a recording of "a3d1test.exe manual" with fixes=false, against Aureal's own
driver's (RUN4.BAT): python3 a3d1_manual.py rec.wav rec9.txt"""
import os, re, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
out = subprocess.run([sys.executable, os.path.join(here, "..", "tools", "a3d-kit", "fit.py"), sys.argv[1], sys.argv[2], "ref=8 ahead=0.4917"], capture_output=True, text=True).stdout
got = [(l[:56].strip(), [float(x) for x in re.findall(r"-?\d+\.\d+", l[56:])]) for l in out.splitlines() if "pole" in l or "-200.0" in l]
# low frequencies against "8 ahead" in dB, the low-pass.  The first two ways to make it have no version, then 10 and 12
old = [("8 ahead", 0, 0.492), ("8 ahead, minimum 4", 12.04, 0.314), ("8 ahead, minimum 0.25", -12.05, 0.530), ("8 ahead, minimum 4, distance factor 2", 12.04, 0.314),
       ("8 ahead, minimum 1, distance factor 2", 6.02, 0.438), ("8 ahead, minimum 1, distance factor 0.25", 6.02, 0.438)]
new = [("8 ahead", 0, 0.492), ("8 ahead, minimum 4", 12.05, 0.113), ("8 ahead, minimum 0.25", -12.07, 0.808), ("8 ahead, minimum 4, distance factor 2", 12.05, 0.113),
       ("8 ahead, minimum 1, distance factor 2", 0, 0.492), ("8 ahead, minimum 1, distance factor 0.25", 0, 0.492)]
more = [("32 ahead, rolloff 1, then absorb 1", -6.04, 0.798), ("32 ahead, rolloff 0.1, then absorb 1", 4.81, 0.798), ("32 ahead, rolloff 0.05, then absorb 1", 5.41, 0.798),
        ("32 ahead, rolloff 0.01, then absorb 1", 5.89, 0.798), ("32 ahead, rolloff 0, then absorb 1", 18.06, 0.798), ("8 ahead, maximum 4, to be mute there", 6.02, 0.285),
        ("the same, its 3D off", 19.9, 0)]
want = old + more + old + new + new
got = [g for g in got if any(g[0] == w[0] for w in want)]
bad = [g[0] for g in got] != [w[0] for w in want]
if bad: print("heard:", [g[0] for g in got])
for (n, v), (_, low, pole) in zip(got, want):
    if len(v) < 4 or abs(v[2] - low) > 0.25 or abs(v[3] - pole) > 0.005: print("%s: %s, should be %s" % (n, v, (low, pole))); bad = True
sys.exit(bad)
