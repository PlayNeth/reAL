"""a3d_echo.py - a recording of `a3dtest.exe echo` (48 kHz, stereo, 32-bit float): is every click where it should be?

    python3 tests/a3d_echo.py recording fixes(true|false)

A click and, 0.3 s later and louder on the right, its echo.  Five rounds, two seconds apart: played to its end, twice;
stopped before its end (no echo); played again at 0.2 s, when it is over (both echoes); and let go at 0.2 s (the echo
goes on with the fixes only)."""
import array, sys
x = array.array("f", open(sys.argv[1], "rb").read())
hits, i, n = [], 0, len(x) // 2
while i < n:
    if max(abs(x[2 * i]), abs(x[2 * i + 1])) > 0.05:
        j = max(range(i, min(i + 480, n)), key=lambda k: abs(x[2 * k]) + abs(x[2 * k + 1]))
        l, r = abs(x[2 * j]), abs(x[2 * j + 1])
        hits.append((j / 48000, "echo" if r > 1.5 * l else "click"))
        i = j + 480
    else:
        i += 1
rounds = []
for t, what in hits:
    if not rounds or t - rounds[-1][0][0] > 1:
        rounds.append([])
    rounds[-1].append((t, what))
got = [[(round(t - r[0][0], 4), w) for t, w in r] for r in rounds]
C, E = "click", "echo"
want = [[(0, C), (.3, E)], [(0, C), (.3, E)], [(0, C)], [(0, C), (.2, C), (.3, E), (.5, E)], [(0, C), (.3, E)] if sys.argv[2] == "true" else [(0, C)]]
ok = len(got) == len(want)
for g, w in zip(got, want):
    ok = ok and len(g) == len(w) and all(a[1] == b[1] and abs(a[0] - b[0]) < (.0015 if b[0] == .3 else .05) for a, b in zip(g, w))
if not ok:
    print("heard:   ", got)
    print("expected:", want)
sys.exit(not ok)
