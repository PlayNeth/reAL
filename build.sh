#!/bin/sh
# Build reAL's 32-bit dsound.dll.
#   ./build.sh                            # llvm-mingw's i686-w64-mingw32-clang, from $LLVM_MINGW or PATH;
#                                         # else a MinGW gcc from PATH; else zig cc (pip install ziglang),
#                                         # as 2.2.0 and before were built
#   CC=... ./build.sh                     # any other MinGW-w64 compiler
#   UBSAN=1 ./build.sh                    # instrument DLLs with UndefinedBehaviorSanitizer (llvm-mingw)
#   JOBS=1 ./build.sh                     # one compiler at a time (as many as there are processors otherwise)
#   ./build.sh clean                      # everything again: a build makes only what has changed since the last one,
#                                         # so the compiler's warnings for the rest are not shown again
set -e
cd "$(dirname "$0")"
[ "$1" = clean ] && rm -rf build
mkdir -p build/obj build/steps build/tracer build/dmtrace build/dmgt

# (llvm-mingw from $LLVM_MINGW goes in PATH, so its path may hold spaces: $CC is used unquoted)
if [ -n "$LLVM_MINGW" ]; then
    if [ -x "$LLVM_MINGW/bin/i686-w64-mingw32-clang" ]; then PATH="$LLVM_MINGW/bin:$PATH"
    else echo "build.sh: no bin/i686-w64-mingw32-clang in LLVM_MINGW ($LLVM_MINGW)" >&2; exit 1; fi
fi
if [ -z "$CC" ]; then
    if command -v i686-w64-mingw32-clang >/dev/null 2>&1; then
        CC=i686-w64-mingw32-clang
    elif command -v i686-w64-mingw32-gcc >/dev/null 2>&1; then
        CC=i686-w64-mingw32-gcc
    elif command -v zig >/dev/null 2>&1; then
        CC="zig cc -target x86-windows-gnu"
    else
        CC="python3 -m ziglang cc -target x86-windows-gnu"
    fi
fi

SRCS="src/dllmain.c src/midihook.c src/midistream.c src/midimci.c src/waveout.c src/wavecore.c src/log.c src/refused.c src/dsound.c src/buffer.c src/fx.c src/device.c src/mixcore.c src/echo.c src/spatial.c src/reverb.c src/virt.c src/alrv.c src/hrtf.c src/hrtf_builtin.c"
# ported parameter code that reproduces ALchemy's float rounding, and A3D's, which is given a game's floats as they are
# (NaN too): no -ffast-math
EXACT_SRCS="src/speakers.c src/cmss3.c src/alrv_params.c src/eax.c src/eax4fx.c src/eax4dsp.c src/a3d.c src/a3dwalk.c src/a3d1.c src/a3dlaw.c src/sofa/inflate.c src/hrtf_sofa.c"
# reDM: the performance engine (dmperf.c includes dmtrack.c and dmstate.c), DLS, synth, reverb, COM layer
MUSIC_SRCS="src/music/dmtheory.c src/music/dmstyload.c src/music/dmcomp.c src/music/dmcompose.c src/music/dmport.c src/music/dmapcfg.c src/music/dmperf.c src/music/dmseg.c src/music/dmwave.c src/music/dmsmf.c src/music/dmdls.c src/music/dmacm.c src/music/sf2dls.c src/music/msynth.c src/music/wavesrev.c src/music/dmhost.c src/music/dmcom.c src/music/dmgraph.c src/music/dmldr.c src/music/dmavs.c src/music/dmscript.c"
# bit for bit what the original gives, so no fused multiply-adds either: dsdmo.dll's effects, ALchemy's output limiter,
# the conversion to the device's integer formats (rounded as ALchemy rounds), and XP's I3DL2 reverb, translated (its
# set-up x87 arithmetic in long double, its process kernels SSE2 doubles)
BIT_SRCS="src/dsfx.c src/limiter.c src/outconv.c src/i3dl2.c"
# SOFA files (hrtf=path.sofa): libmysofa's reader as it is (third-party: its own warnings off)
SOFA_SRCS="src/sofa/hdf/btree.c src/sofa/hdf/dataobject.c src/sofa/hdf/fractalhead.c src/sofa/hdf/gcol.c src/sofa/hdf/superblock.c src/sofa/hrtf/reader.c src/sofa/hrtf/tools.c"
# the test programs: tests/<name>.c
PROGRAMS="dstest movetest surround hrtfprobe eaxtest streamtest wotest a3dtest a3d1test voltest wocomp dmplay waveloop segtest playtest
    rmidtest edgetest clocktest notiftest aptest dopptest comtest tooltest fxtest cfgtest porttest acttest dx6test primtest dsfuzz
    alprobe applyprobe levelprobe spkprobe eaxprobe dsprobe kitrun cfgui dmcheck banktest speedtest vertest dx7test theorytest styletest stylecom cmapcom comptest trktest scrtest ldfuzz
    lockstress lockorder multiperf miditest dsreload alblock unloadtest mc2sim cfgcheck realstress wineexit"
CFLAGS_BASE="-O2 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -msse2 -mfpmath=sse"
UBSAN_FLAGS=""
if [ "${UBSAN:-0}" = "1" ]; then
    UBSAN_FLAGS="-g -fno-omit-frame-pointer -fsanitize=undefined -fno-sanitize=function -fno-sanitize-recover=all"
    CFLAGS_BASE="$CFLAGS_BASE $UBSAN_FLAGS"
fi
# -fwrapv: the ported code (reDM's time arithmetic above all) wraps as the x86 original does; without it a signed
# overflow, which a file's values can reach, is undefined and the compiler may assume it away
CFLAGS_EXACT="$CFLAGS_BASE -fwrapv"
CFLAGS="$CFLAGS_BASE -ffast-math"

echo "CC = $CC ($(command -v "${CC%% *}" || true))"
# (zig by its command, not by "zig" anywhere in a path)
case "$CC" in "zig cc"*|*" zig cc"*|*"/zig cc"*|*"ziglang cc"*) ZIG=1 ;; *) ZIG= ;; esac
if [ -n "$ZIG" ]; then
    LDFLAGS=""                          # lld honours the .def names as-is
elif [ "${UBSAN:-0}" = "1" ]; then
    LDFLAGS="-Wl,--kill-at -static"
else
    LDFLAGS="-Wl,--kill-at -static -s"
fi
# what is given out: without symbols, and with the checksum Windows' own files have in their header (lld's option)
SHIP=
# (--gc-sections: without what nothing refers to, most of the GUIDs in the import libraries, 76 KB of dsound.dll)
# (lld honours the .def names as-is: dsound.dll's _A3dCreate@12 is to keep its number.  A MinGW gcc's ld, which needs the option, cuts it off there)
case "$CC" in *clang) LDFLAGS="$(echo "$LDFLAGS" | sed 's/-Wl,--kill-at //') -Wl,-Xlink=-release -Wl,--gc-sections"; [ "${UBSAN:-0}" = 1 ] || SHIP="-s -Wl,-Xlink=-release" ;; esac
# the commit built, in the log's first line (so a report's log says which build it came from):
# only config.c has it, or each commit would build everything again
REAL_BUILD=$(git rev-parse --short HEAD 2>/dev/null || echo unknown)
git diff --quiet HEAD 2>/dev/null || REAL_BUILD="$REAL_BUILD+"
CONF="-DREAL_BUILD='\"$REAL_BUILD\"'"

# --- what makes a build step -------------------------------------------------------------------------------------
# A step is a command that makes one file.  It is left out when that file is there, was made by the very same command
# and is newer than all it was made from; the others wait in $QUEUE for `flush`, which runs them, $JOBS at a time.
JOBS=${JOBS:-$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}
QUEUE=build/steps/queue
MORE=
# (another compiler, or another version of it, makes everything again)
for t in "$CC" "${WINDRES:-}" "${CC%clang}windres" cc; do
    # shellcheck disable=SC2086
    if command -v "${t%% *}" >/dev/null 2>&1; then command -v "${t%% *}"; $t --version 2>&1 | head -4; fi
done > build/steps/tools.new
if cmp -s build/steps/tools.new build/steps/tools; then rm build/steps/tools.new; else mv build/steps/tools.new build/steps/tools; fi
: > $QUEUE
cat > build/steps/run.sh <<'EOS'
# (a step's command, kept beside it as <step>.cmd only once it has worked)
if sh -e "$1.new"; then mv "$1.new" "$1.cmd"; else exit 255; fi
EOS
# <file made> <command>: what it is made from is in $DEPS, and in the list the compiler left at the last build
step() {
    DEPS="$DEPS build/steps/tools"
    st=build/steps/$(echo "$1" | tr '/ ' '__')
    # (a compiler's step without its list: the headers are not known)
    case "$2" in *" -MF "*) [ -f "$st.d" ] || rm -f "$st.cmd" ;; esac
    if [ -f "$1" ] && [ -f "$st.cmd" ] && [ "$(cat "$st.cmd")" = "$2" ]; then
        old=
        # shellcheck disable=SC2046
        for dep in $DEPS $([ -f "$st.d" ] && sed -e 's/^[^ ]*: *//' -e 's/\\$//' "$st.d"); do
            # (as old as the file counts as newer: a clock of whole seconds)
            [ -e "$dep" ] && [ "$1" -nt "$dep" ] || { old=1; break; }
        done
        [ -n "$old" ] || return 0
    fi
    rm -f "$1" "$st.cmd"
    echo "$2" > "$st.new"
    echo "$st" >> $QUEUE
}
flush() {
    # (once each: native tests share objects)
    sort -u $QUEUE > $QUEUE.once; : > $QUEUE
    [ -s $QUEUE.once ] || return 0
    xargs -n 1 -P "$JOBS" sh build/steps/run.sh < $QUEUE.once || { echo "build.sh: failed" >&2; exit 1; }
}
# <where> <compiler> <flags> <sources>: an object for each, their names in $O
objects() {
    dir=$1 cc=$2 fl=$3; shift 3; O=
    mkdir -p "$dir"
    for f; do
        o=$dir/$(echo "${f%.*}" | sed 's|^src/||; s|/|_|g').o
        DEPS=$f
        step "$o" "$cc $fl -MMD -MF build/steps/$(echo "$o" | tr / _).d -c -o $o $f"
        O="$O $o"
    done
}
# <file made> <command with @OBJECTS@> <those>; $MORE: what else it is made from
link() { out=$1 cmd=$2; shift 2; DEPS="$* $MORE"; step "$out" "$(echo "$cmd" | sed "s|@OBJECTS@|$*|")"; }

# --- the DLLs and the configurator -------------------------------------------------------------------------------
OBJ=build/obj
# shellcheck disable=SC2086
{
objects $OBJ "$CC" "$CFLAGS" $SRCS;                                 OBJS=$O
objects $OBJ "$CC" "$CFLAGS $CONF" src/config.c;                    OBJS="$OBJS $O"
objects $OBJ "$CC" "$CFLAGS_EXACT" $EXACT_SRCS;                     OBJS="$OBJS $O"
objects $OBJ "$CC" "$CFLAGS_EXACT -ffp-contract=off -Isrc" $BIT_SRCS; OBJS="$OBJS $O"
objects $OBJ "$CC" "-O2 -std=gnu11 -w -fwrapv -msse2 -mfpmath=sse" $SOFA_SRCS; OBJS="$OBJS $O"
objects $OBJ "$CC" "$CFLAGS_EXACT -ffp-contract=off -DDM_FPU_NATIVE -Isrc" $MUSIC_SRCS; OBJS="$OBJS $O"
objects $OBJ "$CC" "-O2 -std=gnu11 -Wall -Wextra $UBSAN_FLAGS" winmm/proxy.c winmm/stubs.S; WINMM_OBJS=$O
# API tracers: dstrace sits in front of another dsound.dll (e.g. ALchemy's); dmtrace is a COM server for DirectMusic
# (dmtrace/gen.py regenerates dmtrace_gen.c from the MinGW headers)
objects $OBJ "$CC" "$CFLAGS" tracer/trace.c;                        DSTRACE_OBJS=$O
objects $OBJ "$CC" "-O2 -std=gnu11 -Wall -Wno-unused-parameter" dmtrace/dmtrace.c dmtrace/dmtrace_gen.c; DMTRACE_OBJS=$O
objects $OBJ "$CC" "-O2 -std=gnu11 -Wall -Wextra $UBSAN_FLAGS -municode" config/reALcfg.c; CFG_OBJS=$O
# what the mixer's stages cost (wine build/bench_mix.exe [seconds] [reAL_hrtf.bin | builtin])
objects $OBJ "$CC" "$CFLAGS" tests/bench_mix.c;                     BENCH_OBJS=$O
for f in mixcore reverb alrv hrtf hrtf_builtin virt speakers cmss3 alrv_params; do BENCH_OBJS="$BENCH_OBJS $OBJ/$f.o"; done
}

# the version, as the DLLs and the configurator carry it in a version resource (reALcfg shows which reAL a game has)
VER=$(sed -n 's/^#define[ \t]*REAL_VERSION[ \t]*"\(.*\)"/\1/p' src/real.h)
[ -n "$VER" ] || { echo "build.sh: no REAL_VERSION in src/real.h" >&2; exit 1; }
# (its numbers alone, four of them: "2.0.0-rc1" is 2,0,0,0 there)
VERNUM=$(echo "$VER" | sed 's/[^0-9.].*//' | awk -F. '{ printf "%d,%d,%d,%d", $1, $2, $3, $4 }')
version_rc() {      # file name, description, type (1: a program; 2: a DLL), a line to go before
    cat > "build/obj/$1.rc.new" <<EOF
$4
1 VERSIONINFO
FILEVERSION $VERNUM
PRODUCTVERSION $VERNUM
FILEOS 0x4
FILETYPE $3
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904B0"
    BEGIN
      VALUE "CompanyName", "PlayNeth"
      VALUE "FileDescription", "$2"
      VALUE "FileVersion", "$VER"
      VALUE "InternalName", "${1%.*}"
      VALUE "LegalCopyright", "Copyright (c) 2026 Neth. MIT License, https://github.com/PlayNeth/reAL"
      VALUE "ProductName", "reAL"
      VALUE "ProductVersion", "$VER"
      VALUE "OriginalFilename", "$1"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
EOF
    # (left as it is where nothing changed, so that it is not built again)
    if cmp -s "build/obj/$1.rc.new" "build/obj/$1.rc"; then rm "build/obj/$1.rc.new"; else mv "build/obj/$1.rc.new" "build/obj/$1.rc"; fi
}
version_rc dsound.dll "reAL: DirectSound, EAX and DirectMusic" 2
version_rc winmm.dll "reAL: waveOut and MIDI through reAL" 2
version_rc reALcfg.exe "reAL Configurator" 1 '1 24 "../../config/reALcfg.manifest"
1 ICON "../../config/reALcfg.ico"'
# (zig cc takes an .rc as it is; llvm-mingw and a MinGW gcc need windres to make an object of it: the one named as
# the compiler is, or $WINDRES)
res() {
    if [ -n "$ZIG" ]; then echo "build/obj/$1.rc"; return; fi
    if [ -z "$WINDRES" ]; then
        case "$CC" in
        *gcc) WINDRES=$(echo "$CC" | awk '{ print $NF }' | sed 's/gcc$/windres/') ;;
        *clang) WINDRES=$(echo "$CC" | awk '{ print $NF }' | sed 's/clang$/windres/') ;;
        *) echo "build.sh: set WINDRES to the resource compiler that goes with $CC" >&2; return 1 ;;
        esac
    fi
    DEPS="build/obj/$1.rc config/reALcfg.ico config/reALcfg.manifest"
    step "build/obj/$1.res.o" "$WINDRES --include-dir build/obj -i build/obj/$1.rc -o build/obj/$1.res.o"
    echo "build/obj/$1.res.o"
}
version_rc listen.exe "reAL: listen and compare HRTF sets" 1
version_rc hrtfprobe.exe "reAL: measure a DirectSound implementation's HRTF" 1
RES_DSOUND=$(res dsound.dll)
RES_LISTEN=$(res listen.exe)
RES_PROBE=$(res hrtfprobe.exe)
RES_WINMM=$(res winmm.dll)
RES_CFG=$(res reALcfg.exe)
flush

# (DirectSound's interface IDs are in libdxguid: zig's libuuid has them too, mingw-w64's doesn't)
# shellcheck disable=SC2086
{
link build/dsound.dll "$CC $CFLAGS -shared -o build/dsound.dll @OBJECTS@ $LDFLAGS -lole32 -luuid -lwinmm -ladvapi32 -ldxguid -lmsacm32 -loleaut32" \
    $OBJS $RES_DSOUND src/dsound.def
# reAL's proxy for games that play waveOut (and MIDI) without DirectSound (winmm/gen.py makes its tables)
link build/winmm.dll "$CC $UBSAN_FLAGS -shared -o build/winmm.dll @OBJECTS@ $LDFLAGS" $WINMM_OBJS $RES_WINMM winmm/winmm.def
# the configurator: installs the DLLs beside it into a game's folder, keeps reAL's settings
MORE="config/reALcfg.ico config/reALcfg.manifest"         # (zig takes them in here)
link build/reALcfg.exe "$CC $UBSAN_FLAGS -municode -Wl,--subsystem,windows -o build/reALcfg.exe @OBJECTS@ $LDFLAGS -lcomctl32 -lcomdlg32 -lshell32 -ladvapi32 -lgdi32 -luxtheme -lversion" \
    $CFG_OBJS $RES_CFG
MORE=
link build/tracer/dsound.dll "$CC $CFLAGS -shared -o build/tracer/dsound.dll @OBJECTS@ $LDFLAGS -lole32 -luuid -ldxguid" \
    $DSTRACE_OBJS tracer/dsound.def
link build/dmtrace/dmtrace.dll "$CC -shared -o build/dmtrace/dmtrace.dll @OBJECTS@ $LDFLAGS -lole32 -luuid -ladvapi32 -ldxguid -loleaut32" \
    $DMTRACE_OBJS dmtrace/dmtrace.def
link build/bench_mix.exe "$CC $CFLAGS -o build/bench_mix.exe @OBJECTS@" $BENCH_OBJS
}
cp dmtrace/test.mid build/dmtrace/

# --- the test programs (what each is for is at its top, and in docs/TESTING.md) ----------------------------------
LIBS="-ldsound -lole32 -loleaut32 -luuid -ldxguid -lwinmm -ladvapi32 -luser32 -lshlwapi -lmsacm32 -lversion -lm"
# <file made> <source> [more flags] [what else it is made from]
program() { DEPS="$2 $4"; step "$1" "$CC -O1 -Wno-format $3 -MMD -MF build/steps/$(echo "$1" | tr / _).d -o $1 $2 $LIBS"; }
for t in $PROGRAMS; do
    case $t in
    hrtfprobe) program build/$t.exe "tests/$t.c $RES_PROBE" "$SHIP" "" ;;    # (in the release, as listen.exe is)
    cfgcheck) program build/$t.exe tests/$t.c "-lcomctl32 -lcomdlg32 -lshell32 -lgdi32 -luxtheme" "" ;;     # (reALcfg.c itself, in a test)
    *) program build/$t.exe tests/$t.c ;;
    esac
done
program build/dmplay_nods.exe tests/dmplay.c -DNO_DSOUND
# to hear HRTF sets, builds or settings against each other (a window; it finds the DLLs in the folders beside it)
program build/listen.exe "tools/listen/listen.c $RES_LISTEN" "$SHIP -mwindows -lcomdlg32 -lshell32"
# reference renders from Microsoft's DirectMusic (run under Wine, see tools/dmgt/dmgt.c)
program build/dmgt/dmgt.exe tools/dmgt/dmgt.c
program build/dlsacm.exe "tests/test_dls.c src/music/dmdls.c src/music/dmacm.c" "" "src/music/dmdls.h src/music/dmi.h"      # (tests/dlsacm.sh)
program build/acmtest.exe "tests/acmtest.c src/music/dmacm.c" "" src/music/dmdls.h
program build/dmtrace/dmtest.exe dmtrace/dmtest.c
# a tool class of its own for tooltest's file tool graph (put it next to tooltest.exe), fxtest's effect, and what closes
# wotest's stream as it ends
# (a3dstub: an a3d.dll as games come with, for tests/a3d.sh)
for t in testtool fxprobe exitclose a3dstub; do program build/$t.dll tests/$t.c "-shared tests/$t.def" tests/$t.def; done
flush
rm -f build/*.lib build/*.pdb build/*/*.lib build/*/*.pdb       # (zig's)
echo "built build/dsound.dll, winmm.dll and reALcfg.exe, the tracers and the test programs"

# --- native unit tests for the platform independent core ---------------------------------------------------------
command -v cc >/dev/null 2>&1 || exit 0
N1="-O1 -g -std=gnu11 -Wall" N2="-O2 -std=gnu11 -Wall" NW1="-O1 -std=gnu11 -fwrapv -Wall" NW2="-O2 -std=gnu11 -fwrapv -Wall"
EXACT="-ffp-contract=off" REF="-DI3DL2_REFERENCE -Isrc"
LINKS= MORE=
# <name> <flags> <sources>: build/<name> from them (linked below), with objects of its own for each set of flags
native() {
    name=$1 fl=$2; shift 2
    objects "build/native/$(echo "$fl" | cksum | cut -d' ' -f1)" cc "$fl" "$@"
    LINKS="$LINKS$name $O $MORE
"
}
native test_mixcore "$N1" tests/test_mixcore.c src/mixcore.c src/speakers.c src/cmss3.c src/virt.c src/spatial.c \
    src/reverb.c src/alrv.c src/alrv_params.c src/eax.c src/eax4fx.c src/hrtf.c
# inaudible voices skipped against the same voices mixed in full
native test_idle "$N1" tests/test_idle.c src/mixcore.c src/speakers.c src/cmss3.c src/virt.c src/hrtf.c
# the built-in HRTF set (hrtf=builtin)
native test_hrtf "$N1" tests/test_hrtf.c src/hrtf.c src/hrtf_builtin.c
# A3D's reflections (the HRTF set and the speakers they go to are compiled in)
native test_echo "$N1" tests/test_echo.c src/echo.c src/hrtf.c src/hrtf_builtin.c src/spatial.c src/speakers.c \
    src/mixcore.c src/cmss3.c src/virt.c
# SOFA files as HRTF sets, and the SOFA reader's deflate filter
# shellcheck disable=SC2086
objects build/native/sofa cc "-O1 -g -std=gnu11 -w -fwrapv" $SOFA_SRCS; MORE=$O
native test_sofa "$N1" tests/test_sofa.c src/hrtf.c src/hrtf_sofa.c src/sofa/inflate.c; MORE=
native test_inflate "$N1" tests/test_inflate.c src/sofa/inflate.c
# ALchemy's output limiter: the port against the DLL's own output
native test_limiter "$N1 $EXACT" tests/test_limiter.c src/limiter.c
# the conversion to the device's integer formats: ALchemy's rounding, and the dither
native test_outconv "$N1 $EXACT" tests/test_outconv.c src/outconv.c
# a waveOut stream's timeline (reAL's winmm.dll)
native test_wavecore "$N1" tests/test_wavecore.c src/wavecore.c
native test_speakers "$N1" tests/test_speakers.c src/speakers.c
native test_cmss3 "$N1" tests/test_cmss3.c src/cmss3.c
native test_virt "$N1" tests/test_virt.c src/virt.c
# A3D 1.x: levels, treble and Doppler as recorded from Aureal's driver
native test_a3dlaw "$N1" tests/test_a3dlaw.c src/a3dlaw.c src/spatial.c src/mixcore.c src/speakers.c src/cmss3.c src/virt.c src/hrtf.c
native test_doppler "$N1" tests/test_doppler.c src/spatial.c src/speakers.c src/cmss3.c src/virt.c src/mixcore.c src/hrtf.c
# comparison with ALchemy's own reverb, EAX and effects (ground truth from the emulator, tools/re; optional)
native test_alrv "$N2" tests/test_alrv.c src/alrv.c src/alrv_params.c
native test_alrv_params "$N2" tests/test_alrv_params.c src/alrv_params.c
native test_eax "$N2" tests/test_eax.c src/eax.c src/eax4fx.c src/alrv_params.c
native test_eax4 "$N2" tests/test_eax4.c src/eax.c src/eax4fx.c src/alrv_params.c
native test_fx "$N2" tests/test_fx.c src/eax4dsp.c
# reDM performance engine against dmime captures (tools/dmgt perf, DMGT_VTIME=1)
native test_perf "$NW1" tests/test_perf.c src/music/dmperf.c src/music/dmseg.c src/music/dmstyload.c src/music/dmcomp.c \
    src/music/dmcompose.c src/music/dmtheory.c src/music/dmwave.c src/music/dmsmf.c src/music/dmdls.c
native test_dls "$NW1" tests/test_dls.c src/music/dmdls.c
native test_sf2 "$NW1" tests/test_sf2.c src/music/sf2dls.c src/music/dmdls.c src/music/msynth.c
native test_wavesrev "$NW2 $EXACT" tests/test_wavesrev.c src/music/wavesrev.c
# dsdmo's effects against dsdmo.dll itself: tools/dsfx/cmp.sh
native test_dsfx "$NW1 $EXACT $REF" tests/test_dsfx.c src/dsfx.c src/i3dl2.c src/music/wavesrev.c
native test_i3dl2 "$NW2 $EXACT $REF" tests/test_i3dl2.c
native test_msynth "$NW2" tests/test_msynth.c tests/msynth_ref.c src/music/msynth.c
flush
while read -r name objs; do
    # shellcheck disable=SC2086
    [ -z "$name" ] || link "build/$name" "cc -o build/$name @OBJECTS@ -lm" $objs
done <<EOF
$LINKS
EOF
flush

# run them, several at a time, and show what they said in this order
RUNS=0
run() { RUNS=$((RUNS + 1)); echo "$1" > build/steps/run$RUNS.sh; }
run "./build/test_mixcore"
run "./build/test_idle"
run "./build/test_hrtf"
run "./build/test_echo"
run "./build/test_a3dlaw"
run "./build/test_doppler tests/gt/doppler.txt"
run "./build/test_sofa"
# SOFA_TESTS=<libmysofa>/tests loads the SOFA files there (its tester*.sofa hold made-up responses, not a head's)
[ -z "$SOFA_TESTS" ] || run "./build/test_sofa \$(ls '$SOFA_TESTS'/*.sofa | grep -v /tester) | tail -1"
run "./build/test_inflate"
run "./build/test_limiter"
run "./build/test_outconv"
run "./build/test_wavecore"
run "sh tests/test_install.sh"
run "./build/test_speakers tests/gt/speakers_gt.txt"
run "./build/test_cmss3 tests/gt/cmss3_gt.bin"
run "./build/test_virt tests/gt/virt_gt.bin"
run "./build/test_dsfx --self"
run "./build/test_fx --self"
run "./build/test_msynth --self"
run "./build/test_sf2 --self"
run "./build/test_wavesrev --self"
run "./build/test_perf --self"
GT=${REAL_GT:-../re/gt}
if [ -f "$GT/params.bin" ]; then
    run "./build/test_alrv_params '$GT/params.bin'"
    [ -f "$GT/params_pan.bin" ] && run "./build/test_alrv_params '$GT/params_pan.bin'"
    [ -f "$GT/eax.bin" ] && run "./build/test_eax '$GT/eax.bin'"
    [ -f "$GT/eax4.bin" ] && run "./build/test_eax4 '$GT/eax4.bin' '$GT/eax4fx.bin'"
    for fx in distortion ringmod fshift agc eq autowah echo chorus flanger pshift vmorph; do
        [ -f "$GT/fx_$fx.bin" ] && run "./build/test_fx $fx '$GT/fx_$fx.bin'"
        [ -f "$GT/fxs_$fx.bin" ] && run "./build/test_fx --slot $fx '$GT/fxs_$fx.bin'"
    done
    run "./build/test_alrv -p '$GT' env00 env01 env02 env07 env12 env19 env22 env25 pan_mix pan_mix2 pan_r30 pan_l60 | tail -1"
fi
bad=0 i=0
while [ $i -lt $RUNS ]; do i=$((i + 1)); echo $i; done | xargs -n 1 -P "$JOBS" \
    sh -c 'sh build/steps/run$0.sh > build/steps/run$0.txt 2>&1; echo $? > build/steps/run$0.rc'
i=0
while [ $i -lt $RUNS ]; do
    i=$((i + 1))
    cat build/steps/run$i.txt
    [ "$(cat build/steps/run$i.rc)" = 0 ] || { echo "FAILED: $(cat build/steps/run$i.sh)"; bad=1; }
done
exit $bad
