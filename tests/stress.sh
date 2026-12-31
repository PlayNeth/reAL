#!/bin/bash
# stress.sh [minutes] [realstress.exe's other words]: everything reAL does at once, under Wine (build/realstress.exe, whose
# top says what it does and watches for): 3 minutes in rounds of 8 s, unless told otherwise.  Fails too if reAL did not serve
# every part, as the program itself does not.
#
#   BUILD        a build to test (build/)
#   REAL_PREFIX  a plain Wine prefix (/tmp/real/sp/realprefix, made by tests/mkprefix.sh)
#   INI          more lines for reAL.ini ("hrtf=builtin\nfixes=false")
#
# The seed is a fixed one here; seed=N tries another.  Needs a sound output and a display.
here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib.sh"
B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
export WINEDEBUG=-all WINEPREFIX="${REAL_PREFIX:-/tmp/real/sp/realprefix}" WINEDLLOVERRIDES="dsound,winmm=n,b"
case "$1" in [0-9]*) minutes=$1; shift ;; *) minutes=3 ;; esac
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
cp "$B/realstress.exe" "$B/dsound.dll" "$B/winmm.dll" "$W/" && python3 "$here/../tools/mkdls.py" "$W/test.dls" && cd "$W" || exit 2
printf '[default]\nlog=1\na3d=true\nredm=true\nmidi=true\ngmdls=test.dls\n%b\n' "$INI" > reAL.ini
timeout $((${minutes%.*} * 60 + 180)) wine realstress.exe "$minutes" cycle=8 seed=340 "$@" </dev/null 2>err.txt | tr -d '\r' | tee out.txt
rc=${PIPESTATUS[0]}
# (its last line comes after every check: what falls later is Wine's, see wine_fell)
if [ "$rc" = 1 ] && [ "$(tail -1 out.txt)" = "realstress: ok" ] && wine_fell err.txt; then echo "(Wine's sound driver fell as it ended)"; rc=0; fi
if grep -qx 'realstress: ok' out.txt && [ "$rc" = 0 ]; then echo "stress: passed"; exit 0; fi
echo "-- the end of reAL.log"; tail -30 reAL.log
echo "stress: FAILED ($(tail -1 out.txt), exit code $rc)"
exit 1
