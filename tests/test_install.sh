#!/bin/sh
# install.sh on made-up prefixes with a stand-in for Wine: what it leaves of the DLLs, the ini, the overrides and a game's own
# files, run twice, cut short, called wrongly and undone.  In build/test_install, a folder for each case; no Wine needed.
cd "$(dirname "$0")/.." || exit 2
rm -rf build/test_install
mkdir -p build/test_install/rel build/test_install/bin || exit 2
T=$PWD/build/test_install
cp install.sh reAL.ini.example "$T/rel/" || exit 2
echo 'reAL.ini reAL_winmm_bind' > "$T/rel/dsound.dll"
echo 'reAL_winmm_proxy' > "$T/rel/winmm.dll"
# (wineboot -u puts back what is missing; the registry is a file: "key|name|value")
cat > "$T/bin/wine" <<'EOS'
#!/bin/sh
S=$WINEPREFIX/drive_c/windows/system32 R=$WINEPREFIX/reg
drop() { K="$1|$2|" awk 'index($0, ENVIRON["K"]) != 1' "$R" > "$R.new"; mv "$R.new" "$R"; }
case "$1 $2" in
"wineboot -u") for d in dsound winmm; do [ -e "$S/$d.dll" ] || echo "Wine builtin DLL $d" > "$S/$d.dll"; done ;;
"reg query") v=$(K="$3|$5|" awk 'index($0, ENVIRON["K"]) == 1 { print substr($0, length(ENVIRON["K"]) + 1) }' "$R")
    [ -n "$v" ] || exit 1
    printf '%s\r\n    %s    REG_SZ    %s\r\n\r\n' "$3" "$5" "$v" ;;
"reg add") drop "$3" "$5"; printf '%s|%s|%s\n' "$3" "$5" "$7" >> "$R" ;;
"reg delete") drop "$3" "$5" ;;
esac
EOS
printf '#!/bin/sh\nexit 0\n' > "$T/bin/wineserver"
chmod +x "$T/bin/wine" "$T/bin/wineserver"
PATH=$T/bin:$PATH
fails=0 n=0
check() { if eval "$2"; then :; else echo "FAIL test_install: $1"; fails=$((fails + 1)); fi; }
new() {         # another prefix, and a game
    n=$((n + 1))
    export WINEPREFIX="$T/$n/pfx"
    W=$WINEPREFIX/drive_c/windows S=$WINEPREFIX/drive_c/windows/system32 G="$T/$n/a game" R=$WINEPREFIX/reg
    mkdir -p "$S" "$G"
    for d in dsound winmm; do echo "Wine builtin DLL $d" > "$S/$d.dll"; done
    : > "$R"; : > "$G/game.exe"
}
inst() { (cd "$T/rel" && ./install.sh "$@") > "$T/out" 2>&1; }
real() { grep -q reAL "$1"; }
wines() { grep -q "Wine builtin DLL $1" "$2"; }
clean() { [ "$(ls "$S" | tr '\n' ' ')" = "dsound.dll winmm.dll " ] && wines dsound "$S/dsound.dll" && wines winmm "$S/winmm.dll"; }

new; inst --winmm; inst --winmm
check "twice: reAL's in place" 'real "$S/dsound.dll" && real "$S/winmm.dll"'
check "twice: Wine's beside" 'wines dsound "$S/dsound.dll.wine" && wines winmm "$S/winmm.dll.wine"'
check "twice: one realdsound=" '[ "$(grep -c "^realdsound=" "$W/reAL.ini")" = 1 ]'
inst --uninstall
check "uninstalled: Wine's back, nothing left" 'clean && [ ! -s "$R" ]'
check "uninstalled: the ini as it was" 'cmp -s "$W/reAL.ini" "$T/rel/reAL.ini.example"'
inst --uninstall
check "uninstalled twice" 'clean'

# cut short between the two renames, and with a copy half made
new; inst; mv "$S/dsound.dll" "$S/dsound.dll.reAL"; inst
check "after a run cut short" 'real "$S/dsound.dll" && wines dsound "$S/dsound.dll.wine" && [ ! -e "$S/dsound.dll.reAL" ]'
echo half > "$S/winmm.dll.reAL"; inst --uninstall
check "a run cut short, undone" 'clean'

# the user's own overrides
new; wine reg add 'HKCU\Software\Wine\DllOverrides' /v winmm /d builtin /f; inst; inst --uninstall
check "the user's override is let be" 'grep -q "|winmm|builtin" "$R" && ! grep -q "|dsound|" "$R"'

# a game's own winmm.dll, the game named from its folder
new; echo "a mod's loader" > "$G/winmm.dll"
(cd "$G" && "$T/rel/install.sh" --winmm game.exe) > "$T/out" 2>&1
check "winmm.dll next to a game named from its folder" 'real "$G/winmm.dll"'
check "the game's own is kept" 'grep -q "mod.s loader" "$G/winmm.dll.reAL-backup"'
check "the game's overrides" '[ "$(grep -c "AppDefaults.game.exe.DllOverrides|.*|native,builtin" "$R")" = 2 ]'
inst --winmm "$G/game.exe"
check "again: the game's own still kept" 'real "$G/winmm.dll" && grep -q "mod.s loader" "$G/winmm.dll.reAL-backup"'
new; echo "a loader" > "$G/winmm.dll"; echo "another" > "$G/winmm.dll.reAL-backup"; inst --winmm "$G/game.exe"; rc=$?
check "two of the game's own: nothing touched" '[ $rc != 0 ] && clean && grep -q "a loader" "$G/winmm.dll" &&
    grep -q another "$G/winmm.dll.reAL-backup"'
new; inst --winmm "$G/game.exe" "$G/none.exe"; rc=$?
check "a game that is not there: nothing touched" '[ $rc != 0 ] && clean && [ ! -e "$G/winmm.dll" ]'

# called wrongly, and --app with a path
new; inst --unistall; rc=$?
check "an unknown option: nothing touched" '[ $rc = 2 ] && clean'
new; inst --app; rc=$?
check "--app without a name: nothing touched" '[ $rc = 2 ] && clean'
new; inst --app "$G/game.exe" 'C:\Games\other.exe'
check "--app takes the name" 'grep -q "AppDefaults.game.exe.DllOverrides|dsound" "$R" &&
    grep -q "AppDefaults.other.exe.DllOverrides|dsound" "$R"'

# realdsound=: one game's own does not stand for all, one for all does; the ini's rights and link kept
new; printf '[game.exe]\r\nrealdsound=C:\\x.dll\r\n[Default]\r\nlog=1' > "$W/reAL.ini"; chmod 600 "$W/reAL.ini"; inst
check "one game's realdsound=" '[ "$(grep -c "^realdsound=" "$W/reAL.ini")" = 2 ]'
check "the ini's rights" '[ "$(ls -l "$W/reAL.ini" | cut -c1-10)" = "-rw-------" ]'
new; printf '[default]\nrealdsound = C:\\x.dll\n' > "$W/reAL.ini"; inst
check "one set by hand for all" '[ "$(grep -c "^realdsound" "$W/reAL.ini")" = 1 ]'
new; printf '\357\273\277[game.exe]\nfixes=false\n' > "$W/reAL.ini"; inst
check "an ini with a UTF-8 mark" '[ "$(sed -n 2p "$W/reAL.ini")" = "[game.exe]" ] && ! LC_ALL=C grep -q "$(printf "\357\273\277")" "$W/reAL.ini"'
new; printf '[default]\nlog=1\n' > "$G/ini"; ln -s "$G/ini" "$W/reAL.ini"; inst
check "an ini that is a link" '[ -L "$W/reAL.ini" ] && grep -q "^realdsound=" "$G/ini" && [ ! -e "$W/reAL.ini.reAL" ]'

[ $fails = 0 ] && echo "test_install: all passed"
exit $fails
