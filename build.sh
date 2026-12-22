#!/bin/sh
# Build reAL's 32-bit dsound.dll.
#   ./build.sh                            # llvm-mingw's i686-w64-mingw32-clang, from $LLVM_MINGW or PATH;
#                                         # else a MinGW gcc from PATH; else zig cc (pip install ziglang),
#                                         # as 2.2.0 and before were built
#   CC=... ./build.sh                     # any other MinGW-w64 compiler
#   UBSAN=1 ./build.sh                    # instrument DLLs with UndefinedBehaviorSanitizer (llvm-mingw)
set -e
cd "$(dirname "$0")"
mkdir -p build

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

SRCS="src/dllmain.c src/midihook.c src/waveout.c src/wavecore.c src/config.c src/log.c src/refused.c src/dsound.c src/buffer.c src/fx.c src/device.c src/mixcore.c src/echo.c src/spatial.c src/reverb.c src/virt.c src/alrv.c src/hrtf.c src/hrtf_builtin.c"
# ported parameter code that reproduces ALchemy's float rounding, and A3D's, which is given a game's floats as they are
# (NaN too): no -ffast-math
EXACT_SRCS="src/speakers.c src/cmss3.c src/alrv_params.c src/eax.c src/eax4fx.c src/eax4dsp.c src/a3d.c"
# reDM: the performance engine (dmperf.c includes dmtrack.c and dmstate.c), DLS, synth, reverb, COM layer
MUSIC_SRCS="src/music/dmtheory.c src/music/dmstyload.c src/music/dmcomp.c src/music/dmcompose.c src/music/dmport.c src/music/dmapcfg.c src/music/dmperf.c src/music/dmseg.c src/music/dmwave.c src/music/dmsmf.c src/music/dmdls.c src/music/sf2dls.c src/music/msynth.c src/music/wavesrev.c src/music/dmhost.c src/music/dmcom.c src/music/dmgraph.c src/music/dmldr.c src/music/dmavs.c src/music/dmscript.c"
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
# the commit built, in the log's first line (so a report's log says which build it came from)
REAL_BUILD=$(git rev-parse --short HEAD 2>/dev/null || echo unknown)
git diff --quiet HEAD 2>/dev/null || REAL_BUILD="$REAL_BUILD+"
CFLAGS="$CFLAGS -DREAL_BUILD=\"$REAL_BUILD\""
mkdir -p build/obj
OBJS=""
for f in $EXACT_SRCS; do
    o=build/obj/$(basename "$f" .c).o
    $CC $CFLAGS_EXACT -c -o "$o" "$f"
    OBJS="$OBJS $o"
done
# dsdmo.dll's effects, bit for bit: no fused multiply-adds either
o=build/obj/dsfx.o
$CC $CFLAGS_EXACT -ffp-contract=off -Isrc -c -o "$o" src/dsfx.c
OBJS="$OBJS $o"
# ALchemy's output limiter, bit for bit likewise
o=build/obj/limiter.o
$CC $CFLAGS_EXACT -ffp-contract=off -Isrc -c -o "$o" src/limiter.c
OBJS="$OBJS $o"
# the conversion to the device's integer formats, rounded as ALchemy rounds
o=build/obj/outconv.o
$CC $CFLAGS_EXACT -ffp-contract=off -Isrc -c -o "$o" src/outconv.c
OBJS="$OBJS $o"
# XP's I3DL2 reverb, translated (its set-up x87 arithmetic in long double, its process kernels SSE2 doubles)
o=build/obj/i3dl2.o
$CC $CFLAGS_EXACT -ffp-contract=off -Isrc -c -o "$o" src/i3dl2.c
OBJS="$OBJS $o"
# SOFA files (hrtf=path.sofa): libmysofa's reader as it is (third-party: its own warnings off), and reAL's inflate
for f in src/sofa/hdf/btree.c src/sofa/hdf/dataobject.c src/sofa/hdf/fractalhead.c src/sofa/hdf/gcol.c \
         src/sofa/hdf/superblock.c src/sofa/hrtf/reader.c src/sofa/hrtf/tools.c; do
    o=build/obj/sofa_$(basename "$f" .c).o
    $CC -O2 -std=gnu11 -w -fwrapv -msse2 -mfpmath=sse -c -o "$o" "$f"
    OBJS="$OBJS $o"
done
for f in src/sofa/inflate.c src/hrtf_sofa.c; do
    o=build/obj/$(basename "$f" .c).o
    $CC $CFLAGS_EXACT -c -o "$o" "$f"
    OBJS="$OBJS $o"
done
for f in $MUSIC_SRCS; do
    o=build/obj/music_$(basename "$f" .c).o
    $CC $CFLAGS_EXACT -ffp-contract=off -DDM_FPU_NATIVE -Isrc -c -o "$o" "$f"
    OBJS="$OBJS $o"
done
# the version, as the DLLs and the configurator carry it in a version resource (reALcfg shows which reAL a game has)
VER=$(sed -n 's/^#define[ \t]*REAL_VERSION[ \t]*"\(.*\)"/\1/p' src/real.h)
[ -n "$VER" ] || { echo "build.sh: no REAL_VERSION in src/real.h" >&2; exit 1; }
# (its numbers alone, four of them: "2.0.0-rc1" is 2,0,0,0 there)
VERNUM=$(echo "$VER" | sed 's/[^0-9.].*//' | awk -F. '{ printf "%d,%d,%d,%d", $1, $2, $3, $4 }')
version_rc() {      # file name, description, type (1: a program; 2: a DLL), a line to go before
    cat > "build/obj/$1.rc" <<EOF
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
      VALUE "FileDescription", "$2"
      VALUE "FileVersion", "$VER"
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
    $WINDRES --include-dir build/obj -i "build/obj/$1.rc" -o "build/obj/$1.res.o" && echo "build/obj/$1.res.o"
}
# (each on a line of its own: a failure inside a command's arguments would not stop the build)
RES_DSOUND=$(res dsound.dll)
RES_WINMM=$(res winmm.dll)
RES_CFG=$(res reALcfg.exe)

# shellcheck disable=SC2086
$CC $CFLAGS -shared -o build/dsound.dll $SRCS $OBJS $RES_DSOUND src/dsound.def $LDFLAGS -lole32 -luuid -lwinmm -ladvapi32 -ldxguid -lmsacm32 -loleaut32
rm -f build/dsound.lib build/dsound.pdb build/dllmain.lib
echo "built build/dsound.dll"

# winmm.dll: reAL's proxy for games that play waveOut (and MIDI) without DirectSound (winmm/gen.py makes its tables)
# shellcheck disable=SC2086
$CC -O2 -std=gnu11 -Wall -Wextra $UBSAN_FLAGS -shared -o build/winmm.dll winmm/proxy.c winmm/stubs.S $RES_WINMM winmm/winmm.def $LDFLAGS
rm -f build/winmm.lib build/winmm.pdb
echo "built build/winmm.dll"

# the configurator: installs the DLLs beside it into a game's folder, keeps reAL's settings
# shellcheck disable=SC2086
$CC -O2 -std=gnu11 -Wall -Wextra $UBSAN_FLAGS -municode -Wl,--subsystem,windows -o build/reALcfg.exe config/reALcfg.c $RES_CFG \
    $LDFLAGS -lcomctl32 -lcomdlg32 -lshell32 -ladvapi32 -lgdi32 -luxtheme -lversion
rm -f build/reALcfg.pdb
echo "built build/reALcfg.exe"

# dstrace: API tracer that sits in front of another dsound.dll (e.g. ALchemy's)
mkdir -p build/tracer
# (DirectSound's interface IDs are in libdxguid: zig's libuuid has them too, mingw-w64's doesn't)
$CC $CFLAGS -shared -o build/tracer/dsound.dll tracer/trace.c tracer/dsound.def $LDFLAGS -lole32 -luuid -ldxguid
rm -f build/tracer/dsound.lib build/tracer/dsound.pdb build/tracer/trace.lib
echo "built build/tracer/dsound.dll"

# dmtrace: DirectMusic API tracer (COM server; dmtrace/gen.py regenerates dmtrace_gen.c from the MinGW headers)
mkdir -p build/dmtrace
$CC -O2 -std=gnu11 -Wall -Wno-unused-parameter -shared -o build/dmtrace/dmtrace.dll dmtrace/dmtrace.c dmtrace/dmtrace_gen.c \
    dmtrace/dmtrace.def $LDFLAGS -lole32 -luuid -ladvapi32 -ldxguid -loleaut32
$CC -O1 -o build/dmtrace/dmtest.exe dmtrace/dmtest.c -lole32 -luuid -ldxguid
cp dmtrace/test.mid build/dmtrace/
rm -f build/dmtrace/*.lib build/dmtrace/*.pdb
echo "built build/dmtrace/dmtrace.dll"

# dmgt: reference renders from Microsoft's DirectMusic (run under Wine, see tools/dmgt/dmgt.c)
mkdir -p build/dmgt
$CC -O1 -o build/dmgt/dmgt.exe tools/dmgt/dmgt.c -lole32 -luuid -ldxguid -ldsound
rm -f build/dmgt/*.lib build/dmgt/*.pdb

# runtime smoke test (run it with: cd build && WINEDLLOVERRIDES=dsound=n wine dstest.exe)
$CC -O1 -o build/dstest.exe tests/dstest.c -lole32 -luuid
# speaker check (run it while recording the device: tests/surround.c, tools/surround_check.py)
$CC -O1 -o build/surround.exe tests/surround.c -lole32 -luuid
rm -f build/dstest.lib build/dstest.pdb
$CC -O1 -o build/hrtfprobe.exe tests/hrtfprobe.c -lole32 -luuid
rm -f build/hrtfprobe.lib build/hrtfprobe.pdb
$CC -O1 -o build/eaxtest.exe tests/eaxtest.c -lole32 -luuid
rm -f build/eaxtest.lib build/eaxtest.pdb
$CC -O1 -o build/streamtest.exe tests/streamtest.c -lwinmm -ldsound
# waveOut through reAL's winmm.dll (put winmm.dll and dsound.dll next to it)
$CC -O1 -o build/wotest.exe tests/wotest.c -lwinmm
# A3D (tests/a3d.sh)
$CC -O1 -Wno-format -o build/a3dtest.exe tests/a3dtest.c -lole32 -luuid -luser32 -lwinmm
# the primary's status, the MIDI volume's sides, the mixer calls with a waveOut handle
$CC -O1 -o build/voltest.exe tests/voltest.c -ldsound -lwinmm -lm
# compressed formats through waveOut (the same; `split` cuts the buffers anywhere)
$CC -O1 -o build/wocomp.exe tests/wocomp.c -lwinmm
$CC -O1 -o build/dmplay.exe tests/dmplay.c -ldsound -lole32 -luuid -ldxguid -ladvapi32
$CC -O1 -DNO_DSOUND -o build/dmplay_nods.exe tests/dmplay.c -lole32 -luuid -ldxguid -ladvapi32
$CC -O1 -o build/waveloop.exe tests/waveloop.c -ldsound -lole32 -luuid -ldxguid -ladvapi32
$CC -O1 -Wno-format -o build/segtest.exe tests/segtest.c -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/playtest.exe tests/playtest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/rmidtest.exe tests/rmidtest.c -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/edgetest.exe tests/edgetest.c -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/clocktest.exe tests/clocktest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -o build/notiftest.exe tests/notiftest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -o build/aptest.exe tests/aptest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -o build/dopptest.exe tests/dopptest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -o build/comtest.exe tests/comtest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -o build/tooltest.exe tests/tooltest.c -ldsound -lole32 -luuid -ldxguid -ladvapi32
# a tool class of its own for tooltest's file tool graph (put it next to tooltest.exe)
$CC -O1 -shared -o build/testtool.dll tests/testtool.c tests/testtool.def -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/fxtest.exe tests/fxtest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/cfgtest.exe tests/cfgtest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/porttest.exe tests/porttest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/dx6test.exe tests/dx6test.c -ldsound -lole32 -luuid -ldxguid
# the primary buffer and DSSCL_WRITEPRIMARY against Windows' DirectSound (tests/comcmp.sh primtest.exe)
$CC -O1 -Wno-format -o build/primtest.exe tests/primtest.c -ldsound -lole32 -luuid -ldxguid
# what the mixer's stages cost (wine build/bench_mix.exe [seconds] [reAL_hrtf.bin | builtin])
$CC $CFLAGS -o build/bench_mix.exe tests/bench_mix.c src/mixcore.c src/reverb.c src/alrv.c src/hrtf.c src/hrtf_builtin.c src/virt.c build/obj/speakers.o build/obj/cmss3.o build/obj/alrv_params.o
# random DirectSound calls, the same on any DLL (tests/fuzzcmp.py compares reAL with Windows' DirectSound)
$CC -O1 -Wno-format -o build/dsfuzz.exe tests/dsfuzz.c -ldsound -lole32 -luuid -ldxguid
# DirectSound and EAX case by case, to compare with ALchemy (tools/alchemy-kit)
$CC -O1 -Wno-format -o build/alprobe.exe tests/alprobe.c -ldsound -lole32 -luuid -ldxguid
# each dwApply value's effect, measured from the output (WASAPI loopback): tools/alchemy-kit run4.bat
$CC -O1 -Wno-format -o build/applyprobe.exe tests/applyprobe.c -ldsound -lole32 -luuid -ldxguid
# each channel's level for 2D and 3D buffers in the usual placements (WASAPI loopback): tools/alchemy-kit run5.bat
$CC -O1 -Wno-format -o build/levelprobe.exe tests/levelprobe.c -ldsound -lole32 -luuid -ldxguid
# a DirectX 6 segment stays one when reDM looks it up (tests/comcmp.sh vertest.exe)
$CC -O1 -Wno-format -o build/vertest.exe tests/vertest.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/dx7test.exe tests/dx7test.c -ldsound -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/theorytest.exe tests/theorytest.c -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/styletest.exe tests/styletest.c -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/stylecom.exe tests/stylecom.c -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/cmapcom.exe tests/cmapcom.c -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/comptest.exe tests/comptest.c -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/trktest.exe tests/trktest.c -lole32 -luuid -ldxguid
$CC -O1 -Wno-format -o build/scrtest.exe tests/scrtest.c -lole32 -loleaut32 -luuid -ldxguid
# mutated files through the COM layer (tools/fuzz/wine.sh)
$CC -O1 -Wno-format -o build/ldfuzz.exe tests/ldfuzz.c -lole32 -loleaut32 -luuid -ldxguid
# reDM's locks from several threads (tests/lockstress.c) and two of their meetings forced (tests/lockorder.c)
$CC -O1 -o build/lockstress.exe tests/lockstress.c -ldsound -lole32 -luuid -ldxguid -lshlwapi
$CC -O1 -o build/lockorder.exe tests/lockorder.c -ldsound -lole32 -luuid -ldxguid
# several performances at once, and ports, clocks and track states that outlive theirs (tests/multiperf.c)
$CC -O1 -o build/multiperf.exe tests/multiperf.c -ldsound -lole32 -luuid -ldxguid -lshlwapi
$CC -O1 -shared -o build/fxprobe.dll tests/fxprobe.c tests/fxprobe.def -lole32 -luuid -ladvapi32
rm -f build/fxprobe.lib build/fxprobe.pdb
$CC -O1 -o build/miditest.exe tests/miditest.c -lwinmm -ldsound
$CC -O1 -o build/dsreload.exe tests/dsreload.c -lole32 -luuid -ldxguid
$CC -O1 -o build/alblock.exe tests/alblock.c -lole32 -luuid
# a game freeing and loading dsound.dll per sound setting, an exception after each unload (Need for Speed III)
$CC -O1 -o build/unloadtest.exe tests/unloadtest.c -ldxguid
$CC -O1 -o build/mc2sim.exe tests/mc2sim.c -lole32 -luuid -ldxguid -ldsound
rm -f build/mc2sim.lib build/mc2sim.pdb

# native unit tests for the platform independent core
if command -v cc >/dev/null 2>&1; then
    cc -O1 -g -std=gnu11 -Wall -o build/test_mixcore tests/test_mixcore.c src/mixcore.c src/speakers.c src/cmss3.c src/virt.c src/spatial.c src/reverb.c src/alrv.c src/alrv_params.c src/eax.c src/eax4fx.c src/hrtf.c -lm
    ./build/test_mixcore
    # inaudible voices skipped against the same voices mixed in full
    cc -O1 -g -std=gnu11 -Wall -o build/test_idle tests/test_idle.c src/mixcore.c src/speakers.c src/cmss3.c src/virt.c src/hrtf.c -lm
    ./build/test_idle
    # the built-in HRTF set (hrtf=builtin)
    cc -O1 -g -std=gnu11 -Wall -o build/test_hrtf tests/test_hrtf.c src/hrtf.c src/hrtf_builtin.c -lm
    ./build/test_hrtf
    # A3D's reflections (the HRTF set and the speakers they go to are compiled in)
    cc -O1 -g -std=gnu11 -Wall -o build/test_echo tests/test_echo.c src/echo.c src/hrtf.c src/hrtf_builtin.c src/spatial.c src/speakers.c src/mixcore.c src/cmss3.c src/virt.c -lm
    ./build/test_echo
    # SOFA files as HRTF sets: SOFA_TESTS=<libmysofa>/tests ./build.sh loads the SOFA files there
    mkdir -p build/native
    for f in src/sofa/hdf/btree.c src/sofa/hdf/dataobject.c src/sofa/hdf/fractalhead.c src/sofa/hdf/gcol.c \
             src/sofa/hdf/superblock.c src/sofa/hrtf/reader.c src/sofa/hrtf/tools.c; do
        cc -O1 -g -std=gnu11 -w -fwrapv -c -o build/native/sofa_$(basename "$f" .c).o "$f"
    done
    cc -O1 -g -std=gnu11 -Wall -o build/test_sofa tests/test_sofa.c src/hrtf.c src/hrtf_sofa.c src/sofa/inflate.c \
        build/native/sofa_*.o -lm
    # (its tester*.sofa hold made-up responses, not a head's)
    if [ -n "$SOFA_TESTS" ]; then ./build/test_sofa $(ls "$SOFA_TESTS"/*.sofa | grep -v /tester) | tail -1; fi
    # the SOFA reader's deflate filter
    cc -O1 -g -std=gnu11 -Wall -o build/test_inflate tests/test_inflate.c src/sofa/inflate.c
    ./build/test_inflate
    # ALchemy's output limiter: the port against the DLL's own output
    cc -O1 -g -std=gnu11 -Wall -ffp-contract=off -o build/test_limiter tests/test_limiter.c src/limiter.c -lm
    ./build/test_limiter
    # the conversion to the device's integer formats: ALchemy's rounding, and the dither
    cc -O1 -g -std=gnu11 -Wall -ffp-contract=off -o build/test_outconv tests/test_outconv.c src/outconv.c -lm
    ./build/test_outconv
    # a waveOut stream's timeline (reAL's winmm.dll)
    cc -O1 -g -std=gnu11 -Wall -o build/test_wavecore tests/test_wavecore.c src/wavecore.c -lm
    ./build/test_wavecore
    cc -O1 -g -std=gnu11 -Wall -o build/test_speakers tests/test_speakers.c src/speakers.c -lm
    ./build/test_speakers tests/gt/speakers_gt.txt
    cc -O1 -g -std=gnu11 -Wall -o build/test_cmss3 tests/test_cmss3.c src/cmss3.c -lm
    ./build/test_cmss3 tests/gt/cmss3_gt.bin
    cc -O1 -g -std=gnu11 -Wall -o build/test_virt tests/test_virt.c src/virt.c -lm
    ./build/test_virt tests/gt/virt_gt.bin
    cc -O1 -g -std=gnu11 -Wall -o build/test_doppler tests/test_doppler.c src/spatial.c src/speakers.c src/cmss3.c src/virt.c src/mixcore.c src/hrtf.c -lm
    # comparison with ALchemy's own reverb (ground truth from the emulator, see docs; optional)
    cc -O2 -std=gnu11 -Wall -o build/test_alrv tests/test_alrv.c src/alrv.c src/alrv_params.c -lm
    cc -O2 -std=gnu11 -Wall -o build/test_alrv_params tests/test_alrv_params.c src/alrv_params.c -lm
    cc -O2 -std=gnu11 -Wall -o build/test_eax tests/test_eax.c src/eax.c src/eax4fx.c src/alrv_params.c -lm
    cc -O2 -std=gnu11 -Wall -o build/test_eax4 tests/test_eax4.c src/eax.c src/eax4fx.c src/alrv_params.c -lm
    cc -O2 -std=gnu11 -Wall -o build/test_fx tests/test_fx.c src/eax4dsp.c -lm
    # reDM performance engine against dmime captures (tools/dmgt perf, DMGT_VTIME=1)
    cc -O1 -std=gnu11 -fwrapv -Wall -o build/test_perf tests/test_perf.c src/music/dmperf.c src/music/dmseg.c src/music/dmstyload.c src/music/dmcomp.c src/music/dmcompose.c src/music/dmtheory.c src/music/dmwave.c src/music/dmsmf.c src/music/dmdls.c -lm
    cc -O1 -std=gnu11 -fwrapv -Wall -o build/test_dls tests/test_dls.c src/music/dmdls.c
    cc -O1 -std=gnu11 -fwrapv -Wall -o build/test_sf2 tests/test_sf2.c src/music/sf2dls.c src/music/dmdls.c src/music/msynth.c -lm
    cc -O2 -std=gnu11 -fwrapv -Wall -ffp-contract=off -o build/test_wavesrev tests/test_wavesrev.c src/music/wavesrev.c -lm
    # dsdmo's effects against dsdmo.dll itself: tools/dsfx/cmp.sh
    cc -O1 -std=gnu11 -fwrapv -Wall -ffp-contract=off -DI3DL2_REFERENCE -Isrc -o build/test_dsfx tests/test_dsfx.c src/dsfx.c src/i3dl2.c src/music/wavesrev.c -lm
    cc -O2 -std=gnu11 -fwrapv -Wall -ffp-contract=off -DI3DL2_REFERENCE -Isrc -o build/test_i3dl2 tests/test_i3dl2.c -lm
    ./build/test_dsfx --self
    cc -O2 -std=gnu11 -fwrapv -Wall -o build/test_msynth tests/test_msynth.c src/music/msynth.c -lm
    ./build/test_msynth --self
    ./build/test_perf --self
    GT=${REAL_GT:-../re/gt}
    if [ -f "$GT/params.bin" ]; then
        ./build/test_alrv_params "$GT/params.bin"
        [ -f "$GT/params_pan.bin" ] && ./build/test_alrv_params "$GT/params_pan.bin"
        [ -f "$GT/eax.bin" ] && ./build/test_eax "$GT/eax.bin"
        [ -f "$GT/eax4.bin" ] && ./build/test_eax4 "$GT/eax4.bin" "$GT/eax4fx.bin"
        for fx in distortion ringmod fshift agc eq autowah echo chorus flanger pshift vmorph; do
            [ -f "$GT/fx_$fx.bin" ] && ./build/test_fx $fx "$GT/fx_$fx.bin"
        done
        ./build/test_alrv -p "$GT" env00 env01 env02 env07 env12 env19 env22 env25 pan_mix pan_mix2 pan_r30 pan_l60 | tail -1
    fi
fi
