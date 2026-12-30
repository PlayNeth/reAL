"""cfgkeys.py - the configurator against reAL itself: python3 tests/cfgkeys.py [repository]

- every key reAL reads (src/config.c) has a field on the configurator's pages, or is one of those said below, and the other way round;
- a number's limits, a list's choices and what holds without the key are the same in both, and in reAL.ini.example;
- the Games page has no key that the pages for all games have not, and no other choices.
Settings that reAL had and the configurator had not, or that it took and reAL did not, were found by hand until 4.0.0."""
import os, re, sys
top = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
read = lambda f: open(os.path.join(top, f), encoding="utf-8").read()
conf, cfg, example = read("src/config.c"), read("config/reALcfg.c"), read("reAL.ini.example")
bad = 0
def say(*a):
    global bad
    bad += 1; print(*a)

# reAL's: the keys of apply(), a clamp's limits, and defaults()
body = conf[conf.index("static void apply("):conf.index("static int load_stream(")]
keys = list(dict.fromkeys(re.findall(r'_stricmp\(key, "(\w+)"\)', body)))
limits = {}
for m in re.finditer(r'_stricmp\(key, "(\w+)"\)\)\s*g_cfg\.\w+ = (?:[^;]*?: )?clampi\(atoi\(val\), (-?\d+), (-?\d+)\)', body): limits[m[1]] = (int(m[2]), int(m[3]))
m = re.search(r'"outrate"\).*?>= (\d+) && atoi\(val\) <= (\d+)', body, re.S); limits["outrate"] = (int(m[1]), int(m[2]))
fields = dict(re.findall(r'_stricmp\(key, "(\w+)"\)\)\s*g_cfg\.(\w+) =', body))
start = dict(re.findall(r"g_cfg\.(\w+) = (-?\w+);", conf[conf.index("static void defaults("):conf.index("static char *trim(")]))
words = {}                                                      # (each key's own branch: the words it knows)
branches = re.split(r'(?=else if \(!_stricmp\(key, )', body)
for b in branches:
    for k in re.findall(r'_stricmp\(key, "(\w+)"\)', b): words[k] = set(re.findall(r'_stricmp\(val, "([\w.]+)"\)', b))

# the configurator's
sets = {}
for m in re.finditer(r'\{ PAGE_\w+,\s*(T_\w+),\s*L"(\w+)",\s*L"(?:[^"\\]|\\.)*",\s*(NULL|(?:L"[^"]*"\s*)+),\s*L"([^"]*)"', cfg):
    opts = re.findall(r'L"([^"]*)"', m[3 + 0]) if m[3] != "NULL" else []
    sets[m[2]] = (m[1], [o for x in opts for o in x.split("\\0") if o], m[4])
gsets = {m[1]: [o for x in re.findall(r'L"([^"]*)"', m[2]) for o in x.split("\\0") if o]
         for m in re.finditer(r'\{ L"(\w+)",\s*L"(?:[^"\\]|\\.)*",\s*(NULL|(?:L"[^"]*"\s*)+), NULL \}', cfg)}
ranges = {m[1]: (int(m[2]), int(m[3])) for m in re.finditer(r'\{ L"(\w+)", (?:NULL|L"[^"]*"), (-?\d+), (-?\d+) \}', cfg)}
if len(sets) < 25 or len(gsets) < 12 or len(ranges) < 6 or len(keys) < 30: say("this script no longer reads the tables:", len(sets), len(gsets), len(ranges), len(keys))

# ALchemy's own names for logging, for its files' sake; what reAL accepts and does nothing with; the name before 2.0
alchemy = {k for k in keys if k.startswith("logdirectsound")} | {"music"} | {m for b in branches if "meaningless" in b for m in re.findall(r'_stricmp\(key, "(\w+)"\)', b)}
for k in keys:
    if k not in sets and k not in alchemy: say("reAL reads %s=, and the configurator has no field for it" % k)
for k in sets:
    if k not in keys: say("the configurator sets %s=, which reAL does not read" % k)
for k, lo_hi in limits.items():
    if k in sets and sets[k][0] == "T_LIST" and sets[k][1] == [str(x) for x in range(lo_hi[0], lo_hi[1] + 1)]: continue        # (log: every one of them)
    if ranges.get(k) != lo_hi: say("%s=: %s here, %s in reAL" % (k, ranges.get(k), lo_hi))
    label = re.search(r'L"%s",\s*L"((?:[^"\\]|\\.)*)"' % k, cfg)[1]
    said = re.search(r"\((-?\d+) to (\d+)", label)
    if said and (int(said[1]), int(said[2])) != lo_hi: say("%s=: the label says %s" % (k, said[0] + ")"))
for k, (kind, opts, d) in sets.items():
    if k not in words: continue
    for o in opts:
        known = o in words[k] or o in ("true", "false") or re.fullmatch(r"\d+", o) or o == d and not re.fullmatch(r"\d+(\.\d)?", o)
        if not known: say("%s=%s: a choice reAL does not know" % (k, o))
    is_ = start.get(fields.get(k, ""), "0")
    if kind == "T_CHECK" and (d == "true") != (is_ not in ("0",)): say("%s=: %s without the key here, %s in reAL" % (k, d, is_))
    if kind == "T_EDIT" and re.fullmatch(r"-?\d+", d or "x") and is_ != d: say("%s=: %s without the key here, %s in reAL" % (k, d, is_))
for k, opts in gsets.items():
    if k not in sets: say("the Games page has %s=, and the pages for all games have not" % k); continue
    want = sets[k][1] or (["true", "false"] if sets[k][0] == "T_CHECK" else [])
    if sorted(want) != sorted(opts): say("%s=: the Games page's choices are %s, not %s" % (k, opts, want))
told = set(re.findall(r"(?m)^;?([a-z0-9]+)=", example))
for k in sets:
    if k not in told: say("reAL.ini.example does not have %s=" % k)
for k in told:
    if k not in keys: say("reAL.ini.example has %s=, which reAL does not read" % k)
print("cfgkeys: %d keys, %d fields, %d on the Games page%s" % (len(keys), len(sets), len(gsets), "" if bad else ": all passed"))
sys.exit(bad != 0)
