#!/bin/sh
# Build and run reAL's platform-independent core tests under AddressSanitizer + UndefinedBehaviorSanitizer.
#   tests/san.sh                 # host compiler (cc), native arch (add M32=1 for 32-bit if multilib is installed)
#   HOST_CC=clang tests/san.sh   # with clang
set -e
cd "$(dirname "$0")/.."

HOST_CC="${HOST_CC:-cc}"
ARCH=""
[ "${M32:-0}" = "1" ] && ARCH="-m32"
SAN="$ARCH -O1 -g -fno-omit-frame-pointer -std=gnu11 -Wall -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all"
SAN_WRAP="$SAN -fwrapv"
OUT="${SAN_OUT:-build/san}"
rm -rf "$OUT"
mkdir -p "$OUT/obj" "$OUT/tmp"

export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0:abort_on_error=1:check_initialization_order=1:strict_init_order=1}"
export UBSAN_OPTIONS="${UBSAN_OPTIONS:-print_stacktrace=1:halt_on_error=1}"

echo "HOST_CC = $HOST_CC ($(command -v "$HOST_CC" || true)) ${ARCH:-native}"

# 1. Core mixer, HRTF, SOFA deflate, limiter, output conversion, waveOut, speakers, CMSS-3D, virtualization, Doppler
$HOST_CC $SAN -o "$OUT/test_mixcore" tests/test_mixcore.c src/mixcore.c src/speakers.c src/cmss3.c src/virt.c \
    src/spatial.c src/reverb.c src/alrv.c src/alrv_params.c src/eax.c src/eax4fx.c src/hrtf.c -lm
"$OUT/test_mixcore"

$HOST_CC $SAN -o "$OUT/test_idle" tests/test_idle.c src/mixcore.c src/speakers.c src/cmss3.c src/virt.c src/hrtf.c -lm
"$OUT/test_idle"

$HOST_CC $SAN -o "$OUT/test_hrtf" tests/test_hrtf.c src/hrtf.c src/hrtf_builtin.c -lm
"$OUT/test_hrtf"

$HOST_CC $SAN -o "$OUT/test_echo" tests/test_echo.c src/echo.c src/hrtf.c src/hrtf_builtin.c src/spatial.c src/speakers.c \
    src/mixcore.c src/cmss3.c src/virt.c -lm
"$OUT/test_echo"

$HOST_CC $SAN_WRAP -o "$OUT/test_inflate" tests/test_inflate.c src/sofa/inflate.c
"$OUT/test_inflate"

$HOST_CC $SAN_WRAP -ffp-contract=off -o "$OUT/test_limiter" tests/test_limiter.c src/limiter.c -lm
"$OUT/test_limiter"

$HOST_CC $SAN_WRAP -ffp-contract=off -o "$OUT/test_outconv" tests/test_outconv.c src/outconv.c -lm
"$OUT/test_outconv"

$HOST_CC $SAN -o "$OUT/test_wavecore" tests/test_wavecore.c src/wavecore.c -lm
"$OUT/test_wavecore"

$HOST_CC $SAN_WRAP -o "$OUT/test_speakers" tests/test_speakers.c src/speakers.c -lm
"$OUT/test_speakers" tests/gt/speakers_gt.txt

$HOST_CC $SAN_WRAP -o "$OUT/test_cmss3" tests/test_cmss3.c src/cmss3.c -lm
"$OUT/test_cmss3" tests/gt/cmss3_gt.bin

$HOST_CC $SAN -o "$OUT/test_virt" tests/test_virt.c src/virt.c -lm
"$OUT/test_virt" tests/gt/virt_gt.bin

$HOST_CC $SAN -o "$OUT/test_doppler" tests/test_doppler.c src/spatial.c src/speakers.c src/cmss3.c src/virt.c \
    src/mixcore.c src/hrtf.c -lm
"$OUT/test_doppler" tests/gt/doppler.txt

$HOST_CC $SAN -o "$OUT/test_a3dlaw" tests/test_a3dlaw.c src/a3dlaw.c src/spatial.c src/mixcore.c src/speakers.c src/cmss3.c \
    src/virt.c src/hrtf.c -lm
"$OUT/test_a3dlaw"

# 2. SOFA reader (third-party libmysofa + inflate + hrtf_sofa)
for f in src/sofa/hdf/btree.c src/sofa/hdf/dataobject.c src/sofa/hdf/fractalhead.c src/sofa/hdf/gcol.c \
         src/sofa/hdf/superblock.c src/sofa/hrtf/reader.c src/sofa/hrtf/tools.c; do
    $HOST_CC $SAN_WRAP -w -c -o "$OUT/obj/sofa_$(basename "$f" .c).o" "$f"
done
$HOST_CC $SAN_WRAP -o "$OUT/test_sofa" tests/test_sofa.c src/hrtf.c src/hrtf_sofa.c src/sofa/inflate.c \
    "$OUT/obj"/sofa_*.o -lm
if [ -n "${SOFA_TESTS:-}" ]; then
    "$OUT/test_sofa" $(ls "$SOFA_TESTS"/*.sofa | grep -v /tester) | tail -1
else SOFA_SAID=" (no SOFA files read: no SOFA_TESTS)"
fi

# 3. DirectMusic / DLS / SF2 / synth / Waves reverb / DSFX (with synthetic generated inputs)
$HOST_CC $SAN_WRAP -o "$OUT/test_dls" tests/test_dls.c src/music/dmdls.c
$HOST_CC $SAN_WRAP -o "$OUT/test_sf2" tests/test_sf2.c src/music/sf2dls.c src/music/dmdls.c src/music/msynth.c -lm
$HOST_CC $SAN_WRAP -o "$OUT/test_perf" tests/test_perf.c src/music/dmperf.c src/music/dmseg.c src/music/dmstyload.c \
    src/music/dmcomp.c src/music/dmcompose.c src/music/dmtheory.c src/music/dmwave.c src/music/dmsmf.c src/music/dmdls.c -lm
$HOST_CC $SAN_WRAP -ffp-contract=off -o "$OUT/test_wavesrev" tests/test_wavesrev.c src/music/wavesrev.c -lm
$HOST_CC $SAN_WRAP -ffp-contract=off -Isrc -o "$OUT/test_dsfx" tests/test_dsfx.c src/dsfx.c src/i3dl2.c src/music/wavesrev.c -lm
# (the reference kernels take minutes to build under UBSan: AddressSanitizer alone)
$HOST_CC -O1 -g -fsanitize=address -std=gnu11 -fwrapv -ffp-contract=off -DI3DL2_REFERENCE -Isrc -o "$OUT/test_i3dl2" tests/test_i3dl2.c -lm
$HOST_CC $SAN_WRAP -o "$OUT/test_msynth" tests/test_msynth.c tests/msynth_ref.c src/music/msynth.c -lm

if command -v python3 >/dev/null 2>&1; then
    python3 tools/mkdls.py "$OUT/tmp/test.dls"
    "$OUT/test_dls" "$OUT/tmp/test.dls" "$OUT/tmp/dls.bin" >/dev/null
    cat > "$OUT/tmp/script.txt" <<'EOF'
0 0xc0 0 0
10 0x90 60 100
100 0x90 64 90
200 0x80 60 0
300 0x80 64 0
400 0x99 36 110
500 0x89 36 0
EOF
    "$OUT/test_sf2" "$OUT/tmp/test.dls" "$OUT/tmp/script.txt" "$OUT/tmp/sf2.wav" 44100 >/dev/null
    echo "test_dls + test_sf2 (synth): ok"

    mkdir -p "$OUT/tmp/sty"
    python3 tools/sty/cases.py "$OUT/tmp/sty" >/dev/null
    sgt_n=0
    for s in "$OUT/tmp/sty"/*.sgt; do
        [ -f "$s" ] || continue
        TP_GM="$OUT/tmp/test.dls" TP_FIX=0x7f "$OUT/test_perf" "$s" /dev/null 500 0 >/dev/null
        sgt_n=$((sgt_n + 1))
    done
    echo "test_perf ($sgt_n generated style cases): ok"

    # Generate 0.25s stereo 16-bit PCM sine wave for Waves reverb & DSFX tests
    python3 -c "
import math, struct, sys
n = 11025
buf = bytearray()
for i in range(n):
    v = int(12000 * math.sin(2 * math.pi * 440 * i / 44100))
    buf += struct.pack('<hh', v, -v)
open(sys.argv[1], 'wb').write(buf)
" "$OUT/tmp/in.raw"
    run_san_only() {
        # (reference mismatches return 1; any sanitizer error or signal fails)
        rc=0
        "$@" >/dev/null 2>"$OUT/tmp/san.err" || rc=$?
        if [ "$rc" -ge 128 ] || grep -q -E 'AddressSanitizer|UndefinedBehaviorSanitizer|runtime error:' "$OUT/tmp/san.err"; then
            cat "$OUT/tmp/san.err" >&2
            exit 1
        fi
    }
    run_san_only "$OUT/test_wavesrev" "$OUT/tmp/in.raw" "$OUT/tmp/in.raw" 44100 2
    for fx in chorus compressor distortion echo flanger gargle i3dl2 parameq wavesreverb; do
        run_san_only "$OUT/test_dsfx" "$fx" "$OUT/tmp/in.raw" "$OUT/tmp/in.raw" 44100 2 16 512
    done
    "$OUT/test_wavesrev" --self
    "$OUT/test_dsfx" --self
    "$OUT/test_i3dl2"
    "$OUT/test_msynth" --self
    "$OUT/test_sf2" --self
    "$OUT/test_perf" --self
    echo "test_wavesrev + test_dsfx (all 9 effects) + test_msynth + test_perf: ok"
fi

# 4. Fuzzing with fixed seeds: EAX 4 effects at every device rate up to 768 kHz, the DirectSound effects at every
#    format, and mutated reAL_hrtf.bin files (FUZZ_SEED picks other seeds)
$HOST_CC $SAN_WRAP -Isrc -o "$OUT/fuzz_eax4" tests/fuzz_eax4.c src/eax4dsp.c src/eax.c src/eax4fx.c src/alrv_params.c -lm
$HOST_CC $SAN_WRAP -ffp-contract=off -Isrc -o "$OUT/fuzz_dsfx" tests/fuzz_dsfx.c src/dsfx.c src/i3dl2.c src/music/wavesrev.c -lm
$HOST_CC $SAN -Isrc -o "$OUT/fuzz_hrtf" tests/fuzz_hrtf.c src/hrtf.c -lm
for seed in ${FUZZ_SEED:-1 2}; do
    "$OUT/fuzz_eax4" "$seed" 300
    "$OUT/fuzz_eax4" "$seed" 60 nofixes    # (ALchemy's effects as they are: memory only)
    "$OUT/fuzz_dsfx" "$seed" 60
    "$OUT/fuzz_hrtf" "$seed" 150
done

# 5. Ground-truth DSP tests when REAL_GT is available
$HOST_CC $SAN_WRAP -o "$OUT/test_alrv" tests/test_alrv.c src/alrv.c src/alrv_params.c -lm
$HOST_CC $SAN_WRAP -o "$OUT/test_alrv_params" tests/test_alrv_params.c src/alrv_params.c -lm
$HOST_CC $SAN_WRAP -o "$OUT/test_eax" tests/test_eax.c src/eax.c src/eax4fx.c src/alrv_params.c -lm
$HOST_CC $SAN_WRAP -o "$OUT/test_eax4" tests/test_eax4.c src/eax.c src/eax4fx.c src/alrv_params.c -lm
$HOST_CC $SAN_WRAP -o "$OUT/test_fx" tests/test_fx.c src/eax4dsp.c -lm
"$OUT/test_fx" --self

GT="${REAL_GT:-../re/gt}"
if [ -f "$GT/params.bin" ]; then
    "$OUT/test_alrv_params" "$GT/params.bin"
    [ -f "$GT/params_pan.bin" ] && "$OUT/test_alrv_params" "$GT/params_pan.bin"
    [ -f "$GT/eax.bin" ] && "$OUT/test_eax" "$GT/eax.bin"
    [ -f "$GT/eax4.bin" ] && "$OUT/test_eax4" "$GT/eax4.bin" "$GT/eax4fx.bin"
    for fx in distortion ringmod fshift agc eq autowah echo chorus flanger pshift vmorph; do
        [ -f "$GT/fx_$fx.bin" ] && "$OUT/test_fx" "$fx" "$GT/fx_$fx.bin"
        [ -f "$GT/fxs_$fx.bin" ] && "$OUT/test_fx" --slot "$fx" "$GT/fxs_$fx.bin"
    done
    "$OUT/test_alrv" -p "$GT" env00 env01 env02 env07 env12 env19 env22 env25 pan_mix pan_mix2 pan_r30 pan_l60 | tail -1
    GT_SAID=
else GT_SAID=" (but not against ALchemy's captures: no REAL_GT)"
fi

echo "reAL native ASan + UBSan suite: all passed$GT_SAID$SOFA_SAID"
