"""cfglang.py - the configurator's texts and their translations (config/reALcfg.c, config/lang.h):

    python3 tests/cfglang.py [folder of config]         says what is wrong, if anything
    python3 tests/cfglang.py list                       the English texts, one a line
    python3 tests/cfglang.py status                     of them those the status line shows, for tests/cfgcheck.c

- every English text in the source that is shown has a row in lang.h, and every row's text is in the source;
- no translation is missing or empty; each has the same %ls, %d and %lu in the same order (they are given to it by place),
  the same quotes and line of dots at its end, no space at an end that the English has not;
- names stay as they are: reAL, reDM, the DLLs', the keys."""
import os, re, sys
here = os.path.dirname(os.path.abspath(__file__))
args = [a for a in sys.argv[1:] if a not in ("list", "status")]
folder = args[0] if args else os.path.join(here, "..", "config")
source = open(os.path.join(folder, "reALcfg.c"), encoding="utf-8").read()

LIT = r'L"((?:[^"\\]|\\.)*)"'
def unescape(t): return re.sub(r'\\(.)', lambda m: {"0": "\0", "n": "\n", "x": "\\x"}.get(m[1], m[1]), t)
def strings(text):
    """the wide literals, those next to each other joined; without comments"""
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"(?m)^\s*//.*$", " ", text)
    return ["".join(unescape(x) for x in re.findall(LIT, m[0])) for m in re.finditer(LIT + r'(?:\s*' + LIT.replace("((", "(?:(").replace("(?:(?:", "(?:(?:") + ")*", text)]

# not texts: paths, sections and keys, values, classes, formats of names alone, what goes into the registry or a file
NOT = re.compile(r'''^(|.*\\.*|[a-z0-9_%.|,=+*;/?-]*|[A-Za-z0-9]*\.(exe|dll|HE0)|BUTTON|STATIC|EDIT|COMBOBOX|InprocServer32|ThreadingModel|Both|APPDATA|\{.*\}
    |re|AL|reAL|reDM|reAL\.ini|reALcfg|Midnight\ Club\ 2|Nerf\ Arena\ Blast|Unreal|Unreal\ Tournament|Pajama\ Sam\ 2
    |DirectSound(\ 8)?\ \(redirected\ to\ reAL\)|reAL\ |reAL\ %ls%ls%ls|%ls%ls\ \(%ls\)|%ls\.reAL-backup|%ls"%ls"|"%ls"|/u\ |,\ |;\ |\.\ )$''', re.X)
shown = []
for t in strings(source):
    parts = [x for x in t.split("\0")]
    if len(parts) > 1 and not any("*." in x for x in parts):        # a list of values; WHERES' are words
        parts = parts if parts[0] == "its folder" else []
    elif len(parts) > 1: parts = parts[::2]                         # a file dialog's: a text, a pattern
    for x in parts:
        if x and not NOT.match(x) and x not in shown: shown.append(x)
if "list" in sys.argv: print("\n".join(x.replace("\n", "\\n") for x in shown)); sys.exit(0)

if "status" in sys.argv:
    said = "".join(m[0] for m in re.finditer(r"(?s)\bstatus\((.*?)\);", source))
    print("\n".join(x for x in shown if x in strings(said) and x not in ("something that cannot be read",))); sys.exit(0)
h = open(os.path.join(folder, "lang.h"), encoding="utf-8").read()
langs = re.findall(r"LANG_\w+", re.search(r"enum\s*\{(.*?)\}", h, re.S)[1])
rows = []
for m in re.finditer(r"(?s)\{\s*(\[LANG_EN\].*?)\n?\s*\},?\n", h[h.index("s_text["):]):
    rows.append({k: "".join(unescape(x) for x in re.findall(LIT, v)) for k, v in re.findall(r"\[(LANG_\w+)\]\s*=\s*((?:" + LIT.replace("((", "(?:(") + r"\s*)+)", m[1])})
bad = 0
def say(*a):
    global bad
    bad += 1; print(*a)
have = [r["LANG_EN"] for r in rows]
for t in shown:
    if t not in have: say("no row for:", t)
for t in have:
    if t not in shown: say("a row for nothing in the source:", t)
    if have.count(t) > 1: say("twice:", t)
spec = lambda t: re.findall(r"%(?:%|l?l?[a-z])", t)
names = re.compile(r"reAL|reDM|dsound\.dll|winmm\.dll|gm\.dls|dsound\.ini|regsvr32|listen\.exe|EAX|HRTF|CMSS-3D|DirectSound|ALchemy|MIDI|APPDATA|Use3dHardware=True|\[default\]|\w+\.ini|DisableDirectMusic")
for r in rows:
    en = r["LANG_EN"]
    for l in langs:
        t = r.get(l, "")
        if not t: say(l, "missing:", en); continue
        if spec(t) != spec(en): say(l, "other formats:", t, "|", en)
        if t.strip(" ") == t and en.strip(" ") != en or t.strip(" ") != t and en.strip(" ") == en: say(l, "space at an end:", repr(t), "|", repr(en))
        if en.endswith("...") != t.endswith(("...", "\u2026")): say(l, "dots at the end:", t, "|", en)
        if sorted(set(names.findall(t))) != sorted(set(names.findall(en))): say(l, "names:", t, "|", en)
print("cfglang: %d texts in %d languages%s" % (len(rows), len(langs), "" if bad else ": all passed"))
sys.exit(bad != 0)
