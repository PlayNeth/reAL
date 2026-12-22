#!/bin/bash
# regress.sh [words of a line]: every comparison with Microsoft's DirectMusic and DirectSound (tests/comcmp.sh, see there
# for the variables it takes), against what each gave before (tests/expected/regress.txt).  With words, only the lines
# that have them ("dx7test").
#
#   BUILD   a build to test (build/): copy it first, if you go on building
#   OUT     each line's outputs, in a folder by its number (/tmp/real/sp/regress); emptied first
#
# Takes about 45 minutes.  Prints MATCH or DIFF for each; a line that matched before and does not now is run twice
# more, as some depend on how the threads meet.  Ends with 1 if any then still does not match.
here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib.sh"
unset DISPLAY           # (or a crash of Microsoft's side waits at a dialogue for its time-out)
export BUILD=${BUILD:-$here/../build}
[ -d "${MS_PREFIX:-/tmp/real/sp/msprefix}/drive_c" ] || { echo "no Microsoft prefix: see tests/mkprefix.sh"; exit 2; }
OUT=$(fresh "${OUT:-/tmp/real/sp/regress}") || exit 2
export COMCMP_DIR=$OUT/run; STY=$OUT/sty; P="Z:${STY//\//\\}"
mkdir "$STY" "$COMCMP_DIR"
python3 "$here/../tools/sty/cases.py" "$STY" >/dev/null || exit 2
cp "$STY"/* "$COMCMP_DIR/"
n=0; same=0; ran=0; worse=0; better=0
while IFS='|' read -r was line why; do
    was=${was%% *}; line=${line# }; line=${line% }
    case "$was" in MATCH|DIFF|EITHER) ;; *) continue ;; esac
    n=$((n + 1))
    [ -n "$1" ] && case "$line" in *"$1"*) ;; *) continue ;; esac
    ran=$((ran + 1))
    read -r -a args <<< "${line//STY/"$P"}"
    for try in 1 2 3; do
        r=$(SHOW=0 sh "$here/comcmp.sh" "${args[@]}" 2>&1 | head -1)
        [[ $r = MATCH* || $was = DIFF ]] && break
    done
    mkdir -p "$OUT/$n"; cp "$COMCMP_DIR"/{ms,real,diff}.txt "$OUT/$n/" 2>/dev/null
    note=
    if [[ $r = MATCH* ]]; then same=$((same + 1)); [ "$was" = DIFF ] && { better=$((better + 1)); note="   (a DIFF before)"; }
    elif [ "$was" = MATCH ]; then worse=$((worse + 1)); note="   <-- MATCH before; see $OUT/$n"; fi
    [ "$try" -gt 1 ] && note="$note   (try $try)"
    echo "$r | $line$note"
done < "$here/expected/regress.txt" || exit 2
echo "regress: $same of $ran match; $worse that matched before do not, $better that did not before do"
[ $worse = 0 ] && [ $ran -gt 0 ]
