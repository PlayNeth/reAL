#!/bin/sh
# mkprefix.sh <folder with Microsoft's DLLs>: the two Wine prefixes the comparisons run in (tests/comcmp.sh).
#
#   MS_PREFIX    Microsoft's DirectMusic and DirectSound (/tmp/real/sp/msprefix)
#   REAL_PREFIX  plain Wine, for reAL's dsound.dll next to the program (/tmp/real/sp/realprefix)
#
# The DLLs are 32-bit ones and yours to supply: they are not in this repository and must not be.  From Windows XP
# (SP3): dmusic, dmime, dmloader, dmsynth, dmband, dswave, dmstyle, dmcompos, dmscript; from Windows 7: dsound.
# dsdmo: XP's, or Windows 11's patched by tools/dsdmo/patch_dsdmo.py, with the msvcrx.dll it then needs.
# A prefix that is there already is left alone.
[ -d "$1" ] || { sed -n '2,/^\[/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 2; }
D=$(cd "$1" && pwd)
MS=${MS_PREFIX:-/tmp/real/sp/msprefix}; RE=${REAL_PREFIX:-/tmp/real/sp/realprefix}
export WINEDEBUG=-all
for f in dsound dmusic dmime dmloader dmsynth dmband dswave dmstyle dmcompos dmscript dsdmo; do
    [ -f "$D/$f.dll" ] || { echo "$f.dll is not in $D"; exit 1; }
done
for p in "$MS" "$RE"; do
    [ -e "$p/.made" ] && { echo "$p: there already"; continue; }
    [ -d "$p/drive_c" ] && { echo "$p: there, but not finished (or not made by this script): remove it first"; exit 1; }
    mkdir -p "$p"
    WINEPREFIX=$p WINEDLLOVERRIDES="mscoree,mshtml=" wineboot -i || exit 1
    WINEPREFIX=$p wineserver -w
    [ "$p" = "$MS" ] || { : > "$p/.made"; echo "$p: made"; continue; }
    sys=$p/drive_c/windows/syswow64; [ -d "$sys" ] || sys=$p/drive_c/windows/system32
    for f in dsound dmusic dmime dmloader dmsynth dmband dswave dmstyle dmcompos dmscript dsdmo msvcrx; do
        [ ! -f "$D/$f.dll" ] || { rm -f "$sys/$f.dll"; cp "$D/$f.dll" "$sys/"; } || exit 1
    done
    # (their classes are where Wine has its own; AudioVBScript is dmscript's alone)
    WINEPREFIX=$p WINEDLLOVERRIDES="dmscript=n" wine "$sys/regsvr32.exe" /s 'C:\windows\'"$(basename "$sys")"'\dmscript.dll' || { echo "dmscript.dll would not register"; exit 1; }
    WINEPREFIX=$p wineserver -w
    : > "$p/.made"; echo "$p: made"
done
