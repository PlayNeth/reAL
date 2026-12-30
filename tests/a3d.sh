#!/bin/sh
# A3D (src/a3d.c, src/a3d1.c) under Wine: build/a3dtest.exe and a3d1test.exe with this build's dsound.dll and winmm.dll.
#
#   WINEPREFIX=... [BUILD=build] sh tests/a3d.sh
#
# WINEPREFIX a prefix to use as it is (only read, but for the last check, which makes a copy).  Needs a sound output
# and a display (a window is made).  Checks:
#   aureal    with fixes=false, answer for answer what Aureal's a3dapi.dll 3.02 gave on Windows 11 without its card
#             (tests/a3dtest_aureal.txt), but for what says that there is a card, and a fault of Aureal's
#   sources   the rest, which that DLL does not do there, as it was when last looked at (tests/a3dtest_real.txt)
#   walls     lists of polygons and what gets through walls, with the fixes and without (tests/a3dtest_walls.txt)
#             (the lists' answers as that DLL's too: tests/a3dtest_aureal_lists.txt)
#   mirrors   what walls send back, with the fixes and without, from reAL's log (tests/a3dtest_mirrors.txt)
#   a3dreflections  half as loud with 50
#   heard     (with PulseAudio) the echoes of a click as recorded: at their times, after a Stop, a Play and a Release
#   beside    the game's own DirectSound and a second A3D object next to A3D: its listener, DSSCL_WRITEPRIMARY; and
#             velocities that are not finite
#   switch    a source made native and 3D again while it is locked, copied and played
#   off       without a3d=true, or with it for another game: no A3D
#   galaxy    Unreal's order: A3D found the first time it looks, and heard
#   manual    what the A3D SDK's manual says of sources: answers (tests/a3dtest_manual.txt), events, and as recorded
#             (tests/a3d_manual.py): cones, Eq, a source that goes from 3D to native and back, echoes by mode
#   late      DirectSound found by name through COM, as on Windows, and no winmm.dll: A3D not offered at all
#   as a3dapi.dll  a program that loads nothing of reAL's but a copy of its dsound.dll under that name
#   1.x       A3D 1.x's answers as Aureal's driver gave them on Windows 98 (tests/a3d1test_aureal.txt), however the game
#             comes by it: from COM, from an a3d.dll of the game's own (build/a3dstub.dll), from reAL's dsound.dll under
#             that name; and without a3d=true plain DirectSound from that a3d.dll
#   stress    sources and lists released on other threads while A3D flushes and closes
here=$(cd "$(dirname "$0")" && pwd)
B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
[ -n "$WINEPREFIX" ] || { echo "WINEPREFIX is not set"; exit 2; }
T=$(mktemp -d); bad=0; said=
export WINEDEBUG=-all WINEDLLOVERRIDES="dsound,winmm=n,b"
run() { (cd "$T/$1" && shift && timeout 120 wine a3dtest.exe "$@" </dev/null 2>/dev/null | tr -d '\r' | sed 's/-0\.0000/0.0000/g'); }
put() { mkdir -p "$T/$1"; cp "$B/a3dtest.exe" "$B/dsound.dll" "$T/$1/"; [ "$3" = no ] || cp "$B/winmm.dll" "$T/$1/"; printf "$2" > "$T/$1/reAL.ini"; }
say() { if [ "$2" = 0 ]; then echo "ok    a3d $1"; else echo "FAIL  a3d $1"; bad=1; fi; }
measured() { sed '/^-- a source/,/^-- matrices/d' "$1" | grep -v 'listener moved\|source too\|head-rel\|BindSource P(s)\|^  SRC_\|^ROOT_GetOutputMode P(&a)\|^  reflections\|^  hardware caps\|^GEOM_Enable D(2)\|^  on:'; }

put cmp 'a3d=true\nfixes=false\n'
run cmp nocoop > "$T/out.txt"
measured "$T/out.txt" > "$T/a"; measured "$here/a3dtest_aureal.txt" > "$T/b"
diff "$T/a" "$T/b"; say aureal $?
diff "$T/out.txt" "$here/a3dtest_real.txt"; say sources $?
for v in true false; do
    put walls "a3d=true\nfixes=$v\n"
    echo "== fixes=$v"; run walls occlude
done > "$T/w"
sed -n '/== fixes=false/,$p' "$T/w" | sed -n '/^-- lists/,/^-- walls/p' | grep -v '^-- walls' > "$T/l"
diff "$T/w" "$here/a3dtest_walls.txt" && diff "$T/l" "$here/a3dtest_aureal_lists.txt"; say walls $?
for v in true false; do
    put mir$v "a3d=true\nlog=3\nfixes=$v\n"
    run mir$v reflect > "$T/m"
    echo "== fixes=$v"
    # the reflections the last walk before each mark left, under what a3dtest.exe called it (without the fixes there may
    # have been only one walk since the sound started: all are new then, or none)
    tr -d '\r' < "$T/mir$v/reAL.log" | awk -v f=$v '
        NR == FNR { if ($1 + 0) { k = $1; sub(/^[0-9]+ /, ""); name[k] = $0 } else rest = rest $0 "\n"; next }
        /A3D: [0-9]+ reflections$/ { n = 0 }
        /A3D: reflection / { sub(/.*A3D: reflection /, ""); if (f == "false") sub(/ new:/, ":"); b[n++] = $0 }
        /Compat\(4711, / { sub(/.*4711, /, ""); sub(/\).*/, ""); print "-- " name[$0]; for (i = 0; i < n; i++) print "  " b[i]; n = 0 }
        END { printf "%s", rest }' "$T/m" -
done > "$T/w"
diff "$T/w" "$here/a3dtest_mirrors.txt"; say mirrors $?
put half 'a3d=true\nlog=3\na3dreflections=50\n'
run half reflect > /dev/null
[ "$(grep -c 'late, gain 0.0307, damping 0.4591' "$T/half/reAL.log")" -gt 0 ]; say "a3dreflections" $?
if command -v parec >/dev/null && command -v python3 >/dev/null; then
    for v in true false; do
        put heard "a3d=true\nfixes=$v\n"
        parec -d "$(pactl get-default-sink).monitor" --format=float32le --rate=48000 --channels=2 --latency-msec=50 > "$T/rec" & rec=$!
        sleep 2; run heard echo > /dev/null; sleep 1; kill $rec
        python3 "$here/a3d_echo.py" "$T/rec" $v || touch "$T/unheard"
    done
    [ ! -e "$T/unheard" ]; say heard $?
else echo "      a3d heard: not run (no parec)"; said=" (but \"heard\" not run: no parec)"; fi
for v in true false; do
    put bes$v "a3d=true\nfixes=$v\n"
    run bes$v beside > "$T/g"; grep -qx ok "$T/g" || { cat "$T/g"; touch "$T/besides"; }
done
[ ! -e "$T/besides" ]; say beside $?
for v in true false; do
    put turn$v "a3d=true\nfixes=$v\n"
    run turn$v switch > "$T/g"; grep -qx ok "$T/g" || { cat "$T/g"; touch "$T/unturned"; }
done
[ ! -e "$T/unturned" ]; say switch $?
put off 'log=0\n[other.exe]\na3d=true\n'
run off galaxy | grep -q 'open: A3D no'; say off $?
put gal '[A3DTEST.exe]\na3d = on\n'
run gal galaxy > "$T/g"; grep -q 'the sound plays' "$T/g" && grep -qx ok "$T/g"; say galaxy $?
# what the SDK's manual says: the answers (of the events only whether they come), and how it sounds
# (Aureal's own: its a3dapi.dll knows A3D 3.0 as well; the event at 0.6 s is set just as the sound is there)
said() { tr -d '\r' < "$1" | sed -e '/^the window/d' -e '/^with /d' -e '/^  IA3d5/d' -e '/^  \(and then\|Stop\):/s/ [^ ]* (tenths/ (tenths/' -e '/(tenths/s/ [0-9][0-9]*/ yes/g'; }
put man 'a3d=true\n'
run man manual quiet > "$T/g"; said "$T/g" > "$T/a"; said "$here/a3dtest_manual.txt" > "$T/b"
diff "$T/a" "$T/b" || touch "$T/unmanual"
if command -v parecord >/dev/null && command -v python3 >/dev/null; then
    parecord -d "$(pactl get-default-sink).monitor" --file-format=wav --format=s16le --rate=48000 --channels=2 --latency-msec=20 "$T/rec.wav" & rec=$!
    sleep 2; run man manual to:rec8.txt > /dev/null; sleep 1; kill $rec
    python3 "$here/a3d_manual.py" "$T/rec.wav" "$T/man/rec8.txt" || touch "$T/unmanual"
fi
[ ! -e "$T/unmanual" ]; say manual $?
# what is reAL's own there: the caps, the largest distance, and that each interface of a buffer counts for itself
one() { sed -e '/^a3d.dll /d' -e '/^  caps /d' -e 's/, distance 1 .*, mode/, mode/' -e '/^-- buffers/,$s/\(another\|the same\), then [01]$/then/' -e '/^  let go /d' "$1"; }
ask() { (cd "$T/$1" && cp "$B/a3d1test.exe" . && timeout 120 wine a3d1test.exe </dev/null 2>/dev/null | tr -d '\r'); }
one "$here/a3d1test_aureal.txt" > "$T/b"
put com 'a3d=true\n'; put stub 'a3d=true\n'; cp "$B/a3dstub.dll" "$T/stub/a3d.dll"; put name 'a3d=true\n' no; cp "$B/dsound.dll" "$T/name/a3d.dll"
# (from COM the program's own A3dCreate answers, 0)
for w in com stub name; do ask $w > "$T/g"; [ $w = com ] && sed -i '/^-- A3dCreate/,/^  0*$/s/^  00000000$/  00000001/' "$T/g"; one "$T/g" > "$T/a"; diff "$T/a" "$T/b" || touch "$T/not1"; done
if command -v parec >/dev/null && command -v python3 >/dev/null; then
    for v in off builtin; do            # (and heard: reAL's own directions, with A3D's levels for each ear)
        put sides "a3d=true\\nhrtf=$v\\n"; cp "$B/a3d1test.exe" "$T/sides/"
        parec -d "$(pactl get-default-sink).monitor" --format=float32le --rate=48000 --channels=2 --latency-msec=20 > "$T/rec" & rec=$!
        sleep 2; (cd "$T/sides" && timeout 60 wine a3d1test.exe sides </dev/null >/dev/null 2>&1); sleep 1; kill $rec
        python3 "$here/a3d1_sides.py" "$T/rec" || { echo "(hrtf=$v)"; touch "$T/not1"; }
    done
fi
if command -v parecord >/dev/null && command -v python3 >/dev/null; then       # (by the version the game says, as recorded in 86Box)
    put says 'a3d=true\nfixes=false\n'; cp "$B/a3dstub.dll" "$T/says/a3d.dll"; cp "$B/a3d1test.exe" "$T/says/"
    parecord -d "$(pactl get-default-sink).monitor" --file-format=wav --format=s16le --rate=48000 --channels=2 --latency-msec=20 "$T/rec.wav" & rec=$!
    sleep 2; (cd "$T/says" && timeout 150 wine a3d1test.exe manual to:rec9.txt </dev/null >/dev/null 2>&1); sleep 1; kill $rec
    python3 "$here/a3d1_manual.py" "$T/rec.wav" "$T/says/rec9.txt" || touch "$T/not1"
    grep -q 'pan -1500 (80004005, reads 0)' "$T/says/rec9.txt" && grep -q 'to write the primary.*play 80004005' "$T/says/rec9.txt" || { echo "(what is refused)"; touch "$T/not1"; }
fi
# an ini with a UTF-8 mark, which reAL's winmm.dll reads for itself: the first line counts too
put mark '\357\273\277a3d=true\n'
run mark galaxy > "$T/g"; grep -q 'open: A3D yes' "$T/g" && grep -qx ok "$T/g"; say "a UTF-8 mark" $?
put none ''; cp "$B/a3dstub.dll" "$T/none/a3d.dll"
ask none > "$T/g"; [ "$(grep -A3 '^-- A3dCreate' "$T/g" | sed -n '3p;4p' | tr -d '\n')" = '  00000000  IUnknown 00000000, the same, then 1' ] && grep -q '^  IA3d 80004002' "$T/g" || touch "$T/not1"
[ ! -e "$T/not1" ]; say 1.x $?
put st 'a3d=true\n'
put st2 'a3d=true\nfixes=false\n'
run st stress 300 | grep -qx ok && run st2 stress 60 | grep -qx ok; say stress $?
cp -a "$WINEPREFIX" "$T/pfx" && (
    export WINEPREFIX="$T/pfx"
    for v in '' 'Wow6432Node\'; do
        wine reg add "HKLM\\Software\\Classes\\${v}CLSID\\{47D4D946-62E8-11CF-93BC-444553540000}\\InprocServer32" /ve /d dsound.dll /f </dev/null >/dev/null 2>&1
    done
    put late 'a3d=true\n' no
    run late galaxy > "$T/g"
    # a program that loads neither dsound.dll nor reAL's winmm.dll: reAL's under the name of Aureal's a3dapi.dll
    wine reg add 'HKLM\Software\Classes\CLSID\{92FA2C24-253C-11D2-90FB-006008A1F441}\InprocServer32' /ve /d a3dapi.dll /f </dev/null >/dev/null 2>&1
    wine reg add 'HKLM\Software\Classes\Wow6432Node\CLSID\{92FA2C24-253C-11D2-90FB-006008A1F441}\InprocServer32' /ve /d a3dapi.dll /f </dev/null >/dev/null 2>&1
    put alone 'a3d=true\n' no; mv "$T/alone/dsound.dll" "$T/alone/a3dapi.dll"
    run alone galaxy > "$T/h"
    wineserver -k 2>/dev/null
    grep -q 'the sound plays' "$T/h" && grep -qx ok "$T/h" || touch "$T/notalone"
    grep -q 'open: A3D no' "$T/g" && grep -qx ok "$T/g")
say late $?
[ ! -e "$T/notalone" ]; say "as a3dapi.dll" $?
rm -rf "$T"
[ $bad = 0 ] && echo "a3d: all passed$said" || echo "a3d: FAILED"
exit $bad
