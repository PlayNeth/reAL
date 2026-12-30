"""a3d1_sides.py - a recording of `a3d1test.exe sides` (raw, 32-bit float, stereo, 48000 Hz): each sound to the right against the
same to the left, one within the head from no side, and the distance's level.  For tests/a3d.sh."""
import sys
import numpy as np

x = np.fromfile(sys.argv[1], "<f4"); x = x[:len(x) // 2 * 2].reshape(-1, 2)
r, n = 48000, 480
loud = np.abs(x[:len(x) // n * n]).reshape(-1, n * 2).max(1) > 2e-5
runs, k = [], 0
while k < len(loud):
    j = k
    while j < len(loud) and loud[j:j + 10].any(): j += 1
    if j - k > 30: runs.append((k, j))
    k = j + 1
if len(runs) != 11: print("sounds heard: %d, not 11" % len(runs)); sys.exit(1)
v = [10 * np.log10((x[(a + 10) * n:(a + 40) * n] ** 2).mean(0) + 1e-20) for a, b in runs]
bad = 0
def check(what, got, want, off):
    global bad
    if abs(got - want) > off: print("%s: %.1f dB, not %.1f" % (what, got, want)); bad = 1
for name, a in (("beside the head", 1), ("within it", 3), ("a cone", 5), ("ahead to the side", 7)):
    for e in 0, 1: check("%s, right and left, ear %d" % (name, e), v[a][e] - v[a + 1][1 - e], 0, 0.6)
check("within the head, the ears", v[3][0] - v[3][1], v[0][0] - v[0][1], 0.3)
check("within the head, the level", v[3].mean() - v[0].mean(), 0, 0.3)
check("8 away, a maximum of 4 against none", v[10].mean() - v[9].mean(), 8.9, 0.5)      # (6.0 of it the distance, the rest the treble)
sys.exit(bad)
