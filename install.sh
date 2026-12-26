#!/bin/sh
# Install reAL into a Wine prefix.
#
#   ./install.sh                       global: every app in the prefix uses reAL
#   ./install.sh --app game.exe ...    only these executables use reAL (others keep Wine's dsound)
#   ./install.sh --winmm /path/to/game.exe ...
#                                      also reAL's winmm.dll next to these games (their waveOut sound through reAL;
#                                      for games that never load DirectSound, it is what loads reAL).  A winmm.dll
#                                      the game has of its own is kept as winmm.dll.reAL-backup
#   ./install.sh --winmm               reAL's winmm.dll for every app in the prefix: it takes the place of Wine's in
#                                      the system directory, with Wine's kept beside it as winmm.dll.wine
#   ./install.sh --uninstall
#
# Uses $WINEPREFIX (default ~/.wine) and the wine in PATH, which should be the Wine the prefix is used with (any
# wine command brings a prefix to its own version).  After a Wine upgrade run this script again: reAL's DLLs stay
# in place, but the copies of Wine's own kept beside them (dsound.dll.wine, winmm.dll.wine) are the old Wine's
# until it has.
set -e
usage() { echo "usage: install.sh [--app game.exe ... | --winmm [/path/to/game.exe ...] | --uninstall]"; }
case "$1" in
    ''|--winmm|--uninstall) ;;
    --app) [ $# -gt 1 ] || { usage >&2; exit 2; } ;;
    -h|--help) usage; exit 0 ;;
    *) echo "install.sh: what is $1?" >&2; usage >&2; exit 2 ;;
esac
HERE=$PWD                       # (the games named are found from where the script was called)
cd "$(dirname "$0")"
PREFIX="${WINEPREFIX:-$HOME/.wine}"
DLL="build/dsound.dll"
if [ -f dsound.dll ]; then DLL="dsound.dll"; fi     # (a release package: the DLL next to this script)
export WINEPREFIX="$PREFIX"
export WINEDEBUG=-all

[ -d "$PREFIX/drive_c/windows" ] || { echo "no Wine prefix at $PREFIX"; exit 1; }

# 32-bit system dir: syswow64 in a 64-bit prefix, system32 in a 32-bit one
if [ -d "$PREFIX/drive_c/windows/syswow64" ]; then SYS="$PREFIX/drive_c/windows/syswow64"
else SYS="$PREFIX/drive_c/windows/system32"; fi

# Wine's own DLL is kept beside reAL's as <name>.wine (for winmm.dll, reAL's loads it from there).  It has to be
# this Wine's: a Wine upgrade leaves reAL's DLLs in place, and the copies kept would be the Wine before's.  So with
# reAL's in place already, it is removed first and Wine asked to put its own back (wineboot -u does that for a DLL
# that is missing); only if it does not is the copy kept before used again.  A copy kept that is a link (a prefix
# whose system DLLs are links into the Wine it uses) is this Wine's as it is, and goes back as the link it was.
is_real() {     # reAL's dsound.dll (any version names reAL.ini) or winmm.dll
    [ -f "$1" ] && grep -q -e 'reAL\.ini' -e reAL_winmm "$1"
}
from_here() { case "$1" in /*) printf "%s\n" "$1" ;; *) printf "%s\n" "$HERE/$1" ;; esac; }
there() { [ -e "$1" ] || [ -L "$1" ]; }
wine_back() {   # names: Wine's own DLLs in place again
    again=0
    for n in "$@"; do
        rm -f "$SYS/$n.reAL"    # (of a run cut short)
        if is_real "$SYS/$n" || { [ -L "$SYS/$n" ] && [ ! -e "$SYS/$n" ]; }; then rm -f "$SYS/$n"; fi
        if [ -L "$SYS/$n.wine" ] && [ ! -e "$SYS/$n.wine" ]; then rm -f "$SYS/$n.wine"; fi   # (to a Wine gone)
        if ! there "$SYS/$n"; then
            if [ -L "$SYS/$n.wine" ]; then mv -f "$SYS/$n.wine" "$SYS/$n"; else again=1; fi
        fi
    done
    if [ $again = 1 ]; then
        echo "Wine puts its own DLLs back (this waits for every program running in the prefix to end)"
        wine wineboot -u >/dev/null 2>&1 || true
        wineserver -w 2>/dev/null || true
    fi
    for n in "$@"; do
        # (a copy kept that is reAL's: an older reAL's dsound.dll, which the script of 1.8.1 did not know for one)
        if there "$SYS/$n" || is_real "$SYS/$n.wine"; then rm -f "$SYS/$n.wine"
        elif there "$SYS/$n.wine"; then mv -f "$SYS/$n.wine" "$SYS/$n"; fi
    done
}
# reAL's DLL in the system directory, Wine's moved aside (moved, and the place written anew: reAL must not be
# written through a link; and written beside it first, so that the place is never empty for longer than a rename)
put() {         # reAL's file, name
    cp -f "$1" "$SYS/$2.reAL"
    if there "$SYS/$2"; then mv -f "$SYS/$2" "$SYS/$2.wine"; fi
    mv -f "$SYS/$2.reAL" "$SYS/$2"
}

# What reAL leaves to the system's dsound.dll (sound capture, the private interfaces Microsoft's DirectMusic asks for)
# goes to Wine's own kept beside it: realdsound= in the prefix's reAL.ini says where.  One set by hand is left alone.
INI="$PREFIX/drive_c/windows/reAL.ini"
REALDS='realdsound=C:\windows\system32\dsound.dll.wine'     # (a 32-bit program's system32 is syswow64)
# the ini written anew as $INI.reAL (a copy, so with its rights) and put in its place whole: cut short, it is as it was.
# (One that is a link stays one)
ini_put() { if [ -L "$INI" ]; then cat "$INI.reAL" > "$INI"; rm -f "$INI.reAL"; else mv -f "$INI.reAL" "$INI"; fi; }
ini_drop() {    # the line this script wrote, out again
    [ -f "$INI" ] && tr -d '\r' < "$INI" | grep -qxF "$REALDS" || return 0
    cp -p "$INI" "$INI.reAL"
    L="$REALDS" awk '{ l = $0; sub(/\r$/, "", l) } l != ENVIRON["L"]' "$INI" > "$INI.reAL"
    ini_put
}
ini_add() {     # the line, first in [default] (or first of all)
    # (one that holds for every game: outside sections or in [default].  A game's own is read after it, and wins)
    LC_ALL=C awk 'BEGIN { on = 1 }
        { l = tolower($0) }
        FNR == 1 { sub(/^\357\273\277/, "", l) }
        l ~ /^[ \t]*\[/ { on = l ~ /^[ \t]*\[default\]/; next }
        on && l ~ /^[ \t]*realdsound[ \t]*=/ { found = 1 }
        END { exit !found }' "$INI" && return 0
    # (an old Wine keeps only a placeholder there, which can't be loaded under another name)
    grep -q "Wine builtin DLL" "$SYS/dsound.dll.wine" 2>/dev/null || return 0
    cp -p "$INI" "$INI.reAL"
    # (an editor's UTF-8 mark goes: it counts only on the first line, which may not be the first any more)
    L="$REALDS" LC_ALL=C awk '
        FNR == 1 { sub(/^\357\273\277/, "") }
        NR == FNR { if (!at && tolower($0) ~ /^[ \t]*\[default\]/) at = FNR; next }
        FNR == 1 && !at { print ENVIRON["L"] }
        { print }
        FNR == at { print ENVIRON["L"] }' "$INI" "$INI" > "$INI.reAL"
    [ -s "$INI" ] || printf '%s\n' "$REALDS" > "$INI.reAL"
    ini_put
    echo "sound capture: Wine's own ($SYS/dsound.dll.wine)"
}

command -v wine >/dev/null 2>&1 || { echo "no wine in PATH"; exit 1; }

# Wine's overrides: reAL needs native,builtin
OURS=native,builtin
GLOBAL='HKCU\Software\Wine\DllOverrides'
override() {    # key, dll: what it is ("" for none)
    wine reg query "$1" /v "$2" 2>/dev/null | tr -d '\r' | awk -v d="$2" 'tolower($1) == d && $2 == "REG_SZ" { print $3 }'
}
override_set() {    # key, dll
    was=$(override "$1" "$2")
    [ -z "$was" ] || [ "$was" = "$OURS" ] || echo "(the override $2=$was that was there is replaced)"
    wine reg add "$1" /v "$2" /d $OURS /f >/dev/null
}
override_drop() {   # dll: the one for every program, if it is as this script sets it
    if [ "$(override "$GLOBAL" "$1")" = "$OURS" ]; then wine reg delete "$GLOBAL" /v "$1" /f >/dev/null 2>&1 || true; fi
}

# (reAL's winmm.dll for the whole prefix, from an earlier --winmm: looked after by every run from then on.  Wine's
# kept beside it says so too, should reAL's have gone missing)
WINMM_SYS=0
NO_WINMM=0
if is_real "$SYS/winmm.dll" || there "$SYS/winmm.dll.wine"; then WINMM_SYS=1; fi

if [ "$1" = "--uninstall" ]; then
    wine_back dsound.dll winmm.dll
    ini_drop
    override_drop dsound
    [ $WINMM_SYS = 0 ] || override_drop winmm
    echo "reAL removed from $SYS (per-app overrides under AppDefaults are left; they now fall back to builtin)"
    exit 0
fi

WINMM="build/winmm.dll"
if [ -f winmm.dll ]; then WINMM="winmm.dll"; fi

[ -f "$DLL" ] || ./build.sh
if [ "$1" = "--winmm" ] && [ $# = 1 ]; then WINMM_SYS=1; fi
if [ "$1" = "--winmm" ] && [ $# -gt 1 ]; then       # (all of it looked at before anything is touched)
    [ -f "$WINMM" ] || { echo "no $WINMM"; exit 1; }
    shift
    for exe in "$@"; do
        exe=$(from_here "$exe")
        [ -f "$exe" ] || { echo "no $exe"; exit 1; }
        own="$(dirname "$exe")/winmm.dll"
        if there "$own" && ! is_real "$own" && there "$own.reAL-backup"; then
            echo "$own and $own.reAL-backup are both the game's own: remove one"; exit 1
        fi
    done
    set -- --winmm "$@"
fi
if [ $WINMM_SYS = 1 ]; then
    [ -f "$WINMM" ] || { echo "no $WINMM"; exit 1; }
    wine_back dsound.dll winmm.dll
    # (reAL's winmm.dll needs Wine's real one beside it: an old Wine keeps only a placeholder there)
    # (reAL's dsound.dll is installed all the same)
    if ! grep -q "Wine builtin DLL" "$SYS/winmm.dll" 2>/dev/null; then
        echo "this Wine keeps no winmm.dll of its own in $SYS (only a placeholder, or none): reAL's is not put"
        echo "there.  Use --winmm /path/to/game.exe, which puts it next to the game"
        WINMM_SYS=0; NO_WINMM=1
    fi
else
    wine_back dsound.dll
fi
put "$DLL" dsound.dll
echo "installed $DLL -> $SYS/dsound.dll"
if [ $WINMM_SYS = 1 ]; then
    put "$WINMM" winmm.dll
    echo "installed $WINMM -> $SYS/winmm.dll (Wine's: winmm.dll.wine)"
fi

if [ ! -f "$INI" ]; then
    cp reAL.ini.example "$INI"
    echo "config: $INI"
fi
ini_drop
ini_add

if [ "$1" = "--winmm" ] && [ $# = 1 ]; then
    if [ $NO_WINMM = 1 ]; then      # (dsound.dll alone, as without --winmm)
        override_set "$GLOBAL" dsound
        echo "override: global dsound=native,builtin"
        exit 1
    fi
    for dll in winmm dsound; do
        override_set "$GLOBAL" $dll
    done
    echo "override: global winmm, dsound=native,builtin"
    exit 0
fi

if [ "$1" = "--winmm" ]; then
    shift
    for exe in "$@"; do
        exe=$(from_here "$exe")
        own="$(dirname "$exe")/winmm.dll"
        # (the game's own, a mod's loader say, is kept.  reAL's is written anew, never through a link)
        if there "$own" && ! is_real "$own"; then
            mv "$own" "$own.reAL-backup"
            echo "the game's own winmm.dll is kept as $own.reAL-backup"
        fi
        rm -f "$own"
        cp "$WINMM" "$own"
        name=$(basename "$exe")
        for dll in winmm dsound; do
            override_set "HKCU\\Software\\Wine\\AppDefaults\\$name\\DllOverrides" $dll
        done
        echo "installed winmm.dll next to $exe; override: $name -> winmm, dsound=native,builtin"
    done
    exit 0
fi

if [ "$1" = "--app" ]; then
    shift
    for exe in "$@"; do
        exe=${exe##*[/\\]}      # (Wine goes by the name alone)
        override_set "HKCU\\Software\\Wine\\AppDefaults\\$exe\\DllOverrides" dsound
        echo "override: $exe -> dsound=native,builtin"
    done
else
    override_set "$GLOBAL" dsound
    echo "override: global dsound=native,builtin"
fi
