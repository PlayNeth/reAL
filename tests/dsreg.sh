#!/bin/bash
# dsreg.sh [words of a line]: reAL's own DirectSound, DirectMusic, waveOut and MIDI tests under Wine (no Microsoft DLLs),
# as listed with their settings and what a good run prints in tests/expected/dsreg.txt.  With words, only the lines that
# have them.
#
#   BUILD        a build to test (build/)
#   REAL_PREFIX  a plain Wine prefix (/tmp/real/sp/realprefix, made by tests/mkprefix.sh)
#   OUT          what each printed (.txt, .err), and its reAL.log, by number (/tmp/real/sp/dsreg)
#
# A test fails if it ends with an error, does not print its text, or never had reAL loaded (or its DirectMusic, for
# "music"): under Wine it would then pass or fail on Wine's own DLLs.
here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib.sh"
B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
O=$(fresh "${OUT:-/tmp/real/sp/dsreg}") || exit 2
W=$(mktemp -d)
cp "$B"/*.exe "$B/dsound.dll" "$B/exitclose.dll" "$W/"
python3 "$here/../tools/sty/cases.py" "$W" >/dev/null && python3 "$here/../tools/mkdls.py" "$W/test.dls" || exit 2
export WINEDEBUG=-all WINEPREFIX="${REAL_PREFIX:-/tmp/real/sp/realprefix}" WINEDLLOVERRIDES="dsound,winmm=n,b"
cd "$W" || exit 2
trim() { local s=$1; s=${s#"${s%%[![:space:]]*}"}; echo "${s%"${s##*[![:space:]]}"}"; }
n=0; ran=0; bad=0
while IFS='|' read -r set line text; do
    case "$set" in ''|\#*) continue ;; esac
    n=$((n + 1)); set=$(trim "$set"); line=$(trim "$line"); text=$(trim "$text")
    [ -n "$1" ] && case "$line" in *"$1"*) ;; *) continue ;; esac
    ran=$((ran + 1))
    { echo '[default]'; echo 'gmdls=test.dls'
      case $set in music*) echo log=2 ;; *) echo log=1 ;; esac        # (2: names the COM objects it makes)
      for s in ${set//,/ }; do case $s in music) echo redm=1 ;; *=*) echo "$s" ;; esac; done; } > reAL.ini
    rm -f reAL.log winmm.dll; case ",$set," in *,wave,*) cp "$B/winmm.dll" . ;; esac
    for try in 1 2 3; do    # (again where Wine itself fell, see wine_fell; the exit code says nothing of the test then)
        # shellcheck disable=SC2086
        timeout 300 wine $line </dev/null 2>"$O/$n.err" | tr -d '\r' > "$O/$n.txt"; rc=${PIPESTATUS[0]}
        [ "$rc" != 0 ] && [ $try != 3 ] && wine_fell "$O/$n.err" || break
        echo "      (Wine's sound driver fell as $line ended: again)"; rm -f reAL.log
    done
    cp reAL.log "$O/$n.log" 2>/dev/null
    why=
    if [ "$rc" != 0 ]; then why="exit code $rc"
    elif ! grep -qF -- "$text" "$O/$n.txt"; then why="did not print \"$text\""
    elif [ ! -s reAL.log ]; then why="reAL was not loaded"
    elif [[ ,$set, = *,music,* ]] && ! grep -q "CoCreateInstance(.*): reAL" reAL.log; then why="reAL's DirectMusic was not used"; fi
    if [ -z "$why" ]; then echo "ok    $line"; else echo "FAIL  $line: $why; see $O/$n.txt"; bad=1; fi
done < "$here/expected/dsreg.txt" || bad=1
[ $ran -gt 0 ] || { echo "no such test"; bad=1; }
cd /; rm -rf "$W"
[ $bad = 0 ] && echo "dsreg: all passed" || echo "dsreg: FAILED"
exit $bad
