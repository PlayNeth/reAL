"""a3d_manual.py - what tools/a3d-kit/fit.py makes of a recording of "a3dtest.exe manual", against what is to be: python3 a3d_manual.py rec.wav rec8.txt"""
import os, re, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
out = subprocess.run([sys.executable, os.path.join(here, "..", "tools", "a3d-kit", "fit.py")] + sys.argv[1:3], capture_output=True, text=True).stdout
got = {}
for l in out.splitlines(): got.setdefault(l[:56].strip(), l[56:])
# low frequencies against "1 ahead" in dB, the low-pass, how much louder the right ear is (None: not looked at)
want = {"facing away, a cone of 60 90 0.1": (-20, 0, 0), "facing away, a cone of 0 0 0.1": (0, 0, 0), "8 to the right": (-19.4, 0.492, 6.1),
        "native from 3D": (5.5, 0, 0), "native from 3D, Eq 0.3": (5.5, 0, 0), "native from 3D, all of it Eq 0.3": (5.5, 0, 0), "native from 3D, pan 1 0.5": (5.5, 0, -6.1),
        "3D again, 8 to the right": (-19.4, 0.492, 6.1), "made native, 8 to the right": (5.5, 0, 0), "3D from native, 8 to the right": (-19.4, 0.492, 6.1),
        "stereo, only its left, 1 ahead": (-6, 0, 0), "8 to the right, 10 to the metre": (-19.4, 0.492, 6.1),
        "mono, 8 to the right": (2, 0, 0), "mono, 8 to the right, Eq 0.3": (2, 0, 0), "mono, 8 to the right, all of it Eq 0.3": (2, 0, 0)}
bad = 0
for n, w in want.items():
    v = [float(x) for x in re.findall(r"-?\d+\.\d+", got.get(n, ""))]
    ok = len(v) > 3 and abs(v[2] - w[0]) < 0.5 and abs(v[3] - w[1]) < 0.02 and abs(v[1] - v[0] - w[2]) < 0.5
    if not ok: print("%s: %s, should be %s" % (n, got.get(n, "not heard").strip(), w)); bad = 1
for n, w in {"3D without them": False, "native": False, "3D again": True}.items():
    if (" ms, " in got.get(n, "")) != w: print("echo, %s: %s" % (n, got.get(n, "not heard").strip())); bad = 1
sys.exit(bad)
