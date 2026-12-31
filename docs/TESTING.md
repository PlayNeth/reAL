# Testing reAL

How to run each test and what it needs. What the tests found is in [HISTORY.md](HISTORY.md), the current state in
[STATUS.md](STATUS.md).

- [Everything at once](#everything-at-once)
- [What the tests need](#what-the-tests-need)
- [Native unit tests](#native-unit-tests)
- [DirectMusic against Microsoft's](#directmusic-against-microsofts)
- [DirectSound against Windows](#directsound-against-windows)
- [DirectSound and EAX against ALchemy](#directsound-and-eax-against-alchemy)
- [Effects sample by sample](#effects-sample-by-sample)
- [waveOut, MIDI and A3D under Wine](#waveout-midi-and-a3d-under-wine)
- [Locks and reloads](#locks-and-reloads)
- [Everything at once: realstress](#everything-at-once-realstress)
- [Mutated files](#mutated-files)
- [Benchmarks](#benchmarks)
- [Known reference races](#known-reference-races)

## Everything at once

`tests/suite.sh` runs all that one Linux machine can on a copy of `build/` and ends with `suite: all passed`, or says what
failed and where its output is. It takes a little over an hour, or 25 minutes with `quick`, which leaves out the comparisons
with Microsoft's DLLs. Its parts can be run by themselves:

| Script | What it runs | Against |
|---|---|---|
| `tests/san.sh` | the platform independent parts, under AddressSanitizer and UBSan | ALchemy's captures (`REAL_GT`), Microsoft's rules |
| `tests/a3d.sh` | A3D 1.x and 2.0 | Aureal's answers (`tests/a3dtest_*.txt`, `tests/a3d1test_aureal.txt`) |
| `tests/dlsacm.sh` | compressed waves in DLS collections | Microsoft's dmusic.dll |
| `tests/dsreg.sh` | DirectSound, DirectMusic, waveOut, MIDI and threads, under Wine | what a good run prints (`tests/expected/dsreg.txt`) |
| `tests/stress.sh` | everything at once for 3 minutes (`realstress.exe`), under Wine | leaks, hangs, crashes, calls that fail, the mixer's clock |
| `tests/stress.sh 4 soak` | the same for 4 minutes, with sounds, music and streams that play from the beginning to the end, and reAL's clocks running over (a PC on for 49.7 days) | as above; does it all still play, and where the clock says |
| `tests/long.sh 0.5` | half an hour of sound through each effect, the reverbs, the resamplers, CMSS-3D, the synthesizer, waveOut's timeline and the limiter, hundreds of times as fast as it plays | its own first minute |
| `tests/cfgui.sh` | the configurator's Games page, used through its buttons, under Wine | the files it leaves |
| `tests/cfgcheck.sh` | the configurator's texts, settings and pages: each page in each language for eight screens and fonts, every field saved and read again | reAL's own keys, limits and defaults; what fits |
| `tests/move.sh` | the output following the default device, under Wine with PulseAudio | the moves in reAL's log |
| `tests/regress.sh` | every line of `comcmp.sh` below | Microsoft's DLLs (`tests/expected/regress.txt`: what has to match, and why the others don't) |

`dsreg.sh` also runs `speedtest.exe`: SetFrequency's ends, the write cursor there and a duplicate's pan, with the fixes and as ALchemy.
`dsreg.sh` and `regress.sh` take words of a line to run only the lines that have them: `tests/regress.sh dx7test`. When a
line of `regress.txt` marked DIFF starts to match, mark it MATCH. A new test goes into one of the two lists.

Wine 9's PulseAudio driver sometimes ends a program with exit code 1 as it closes while it plays: about one in 240, without
reAL too (`build/wineexit.exe` shows it). `dsreg.sh` and `stress.sh` know it by glibc's message and say so; `dsreg.sh` then
runs that line again.

`tests/mkprefix.sh <folder with Microsoft's DLLs>` makes the two Wine prefixes they need; its top says which DLLs.
What has to be run on Windows: `wotest`, `voltest`, `vertest`, `test_i3dl2` and `a3dtest`, and `tools/alchemy-kit` for
ALchemy itself.

For ears: `build/listen.exe` (`tools/listen/listen.c`) plays one sound through several HRTF sets, builds or settings of reAL
and switches between them, by name or as a blind test. It takes every folder beside it that has a `dsound.dll` and, for
settings, a `dsound.ini`; the `.sofa` files beside it and those added in its window; and with no such folder the
`dsound.dll` beside or above it, with `hrtf=builtin` and `hrtf=off`. Its CMSS-3D mode (or `/cmss`) plays stereo sound
through the newest of those with `cmss=off`, `cmss=on` and `cmssintensity=-100`.

## What the tests need

- `comcmp.sh` uses `/tmp/real/sp/com` (`COMCMP_DIR`), the Microsoft prefix `/tmp/real/sp/msprefix` and
  the reAL prefix `/tmp/real/sp/realprefix` (`REAL_PREFIX`).
- The Microsoft DLLs (XP dm*, dswave, dsdmo; Windows 7 dsound), the Ghidra project and the reference
  captures lived outside this repository and are not part of the zip. Keep your own copies of the Microsoft
  DLLs you supplied.
- Setup used since 2026-12: Wine 9.0 (Ubuntu's, with 32-bit libraries), PulseAudio with a null sink, the prefixes as
  `tests/mkprefix.sh` makes them. `fxtest` then needs XP's dsdmo and the probe DMO as well (see below).
- Before that (2026-10-12): Zig 0.17, Wine 9.22 in WoW64 mode (the cloud container has no 32-bit libraries), a
  null ALSA device (`pcm.!default { type null }` in `~/.asoundrc`, `Audio=alsa` in each prefix). The Microsoft
  prefix has the XP dm* DLLs and Windows 7 dsound in `syswow64`, and Windows 11's dsdmo (`re/dm/dsdmo.dll`,
  10.0.26100.5074, not XP's), patched by `tools/dsdmo/patch_dsdmo.py` to import `msvcrx.dll` (a proxy supplying
  msvcrt's `_libm_sse2_pow_precise` and relatives, which Wine lacks). The I3DL2 class is registered (32-bit view)
  to XP's dsdmo copied as `syswow64/dsdmoxp.dll` (`re/dmxp/dsdmo.dll`, 5.3.2600.5512).
- With the null ALSA device, reAL's clock (which follows its output buffer) runs about 2.5 times too fast, so
  timing tests such as notiftest don't compare in that setup. The COM tests and dmgt are unaffected.
- `comcmp.sh` takes the test program and `dsound.dll` from `build/` (`BUILD`), runs reAL with `REDM_NOFIXES=1` and
  `REDM_TIME`, the time its rand() starts from, and leaves `ms.txt`, `real.txt` and `diff.txt` in `COMCMP_DIR`. Its top
  lists every variable.

## Native unit tests

- `./build.sh` builds the DLLs and the test programs, then builds and runs the native tests with the host's `cc`.
  `test_sofa` reads SOFA files it makes itself; `SOFA_TESTS=<libmysofa>/tests ./build.sh` also loads libmysofa's.
- The tests against ALchemy's captures (`test_alrv`, `test_alrv_params`, `test_eax`, `test_eax4`, `test_fx`) run when
  the captures are in `REAL_GT` (default `../re/gt`). `tools/re/gen_all.sh` makes them from your own copy of
  ALchemy's DLL, see [tools/re/README.md](../tools/re/README.md).
- `tests/san.sh` builds the native tests under AddressSanitizer and UndefinedBehaviorSanitizer and runs them with the
  fuzzers `fuzz_eax4`, `fuzz_dsfx` and `fuzz_hrtf` (`FUZZ_SEED` picks other seeds; `HOST_CC`, `M32=1`).
- `tests/test_install.sh` runs `install.sh` on made-up prefixes with a stand-in for Wine (`build.sh` runs it too).
- `UBSAN=1 ./build.sh` makes DLLs with UBSan for the suites under Wine. An AddressSanitizer DLL doesn't run there
  ([why](HISTORY.md#after-223-the-sanitizers-gaps)).

## DirectMusic against Microsoft's

- `tests/comcmp.sh comtest.exe` runs `comtest` under Microsoft's DirectMusic and under reDM, then diffs
  the output. It currently gives 776 identical lines.
- `tests/comcmp.sh tooltest.exe` does the same for graphs and tools (the graph object, every owner's graph,
  GetObjectInPath stages, the messages tools receive while bells1 and fe_hard_04 play, Flush, loading).
  It gives 255 identical lines.
- `tests/comcmp.sh dx6test.exe [port|buffer|play|clock]` compares the DirectX 6/7 calls (CreatePort and its
  parameters, AddPort / AssignPChannelBlock / RemovePort with several ports, CreateMusicBuffer and the buffer's
  methods, PlayBuffer, the clocks' Advise calls): all match. `multiperf`'s `dx6` thread (MP_THREADS bit 0x40) runs
  that way of playing against the other threads.
- `tests/comcmp.sh dx7test.exe [6|7|8|qi|noport|stopall|closed|notify|initplay|stdpath]` compares what changes with the interface asked for
  (each section as DirectX 6, 7 and 8 where it differs): all match. `dx7test.exe trackplay [files]` (with
  `REDM_TIME=1234567`, run where the files are, `COMCMP_DIR`) plays each track of the files on Segment::InitPlay's
  state; `TP_INITAUDIO=1` sets the performance up with InitAudio instead of Init and AddPort.

These run through `comcmp.sh` too:

| Program | What it compares |
|---|---|
| `segtest.exe` (its top lists the modes), `playtest.exe`, `clocktest.exe`, `edgetest.exe`, `rmidtest.exe` | the [2.2.0 audit](HISTORY.md#the-segment-object-220-audit): the segment object, playing and stopping, clock time, unusual orders, RMID files (`rmidtest`: a prefix without gm.dls) |
| `waveloop.exe` | [repeats and clock-time segments](HISTORY.md#loops-repeats-and-clock-time-segments-found-with-mutated-files-162-to-220) |
| `porttest.exe` | [port objects](HISTORY.md#port-objects), the sink, downloads and instruments |
| `trktest.exe` | [lyrics, triggers](HISTORY.md#lyrics-and-segment-trigger-tracks), parameter control, containers, the loader, [tracks on their own](HISTORY.md#track-objects-on-their-own) |
| `scrtest.exe <dir>` | scripts: [`lang`, `files`, `ref`](HISTORY.md#scripts-stages-1-and-2-audiovbscript), [`auto`](HISTORY.md#scripts-stage-3-automation-objects), [`ole`, `track`](HISTORY.md#scripts-stage-4-vbscript-jscript-the-script-track); `cycle` and [`lockup`](HISTORY.md#scripts-and-the-loaders-lock-initaudio-wave-files-described-322) are reAL's own |
| `styletest.exe`, `stylecom.exe` | [styles](HISTORY.md#styles) |
| `comptest.exe`, `cmapcom.exe`, `theorytest.exe` | [chord maps and the composer](HISTORY.md#chord-maps-and-the-composer) |
| `vertest.exe` | [a DirectX 6 segment stays one](HISTORY.md#fixes-for-250-and-251-for-300) |

`acttest.exe [port|dm|ctl|perf6|own|early|added|perf8|wave]` [deactivates a port](HISTORY.md#a-directmusic-port-deactivated-321)
while it plays and activates it again. What is to be compared is heard: record the output (`parec -d <sink>.monitor
--format=s16le --rate=44100 --channels=2`) under each side's DLLs, as `comcmp.sh` sets them, and `tests/acttest.py
<recording>` lists the notes sounding over time. `REDM_NOFIXES=1` for Microsoft's late events (`port`, `ctl`).

`tests/stall.sh <ms|real> [stall|stall2|stall3|stall4|stall5|same] [seconds]`
[stops the output](HISTORY.md#a-ports-clock-kept-to-the-master-clock-321) while notes are played on a port, and prints how
long after its click each is heard. `stall5` (reAL's only) instead holds DirectMusic's threads up; `same` plays notes that
end when the next begin, sent apart, and prints the gaps heard. `acttest.exe storm` (reAL's only) switches ports off and on
from two threads while performances come and go.

`tests/cfgcmp.sh` runs `cfgtest.exe`'s [audiopath configurations](HISTORY.md#audiopath-configurations) one by one.
Many of them read files that `python3 tools/sty/cases.py <dir> [case...]` writes; the history names the cases.

### Offline

- `tools/dmgt` drives Microsoft's dmime/dmsynth offline and logs what reaches the port.
  `tests/test_perf.c` does the same for reAL's engine.
  - Switches: `DMGT_SMF`/`TP_SMF`, `DMGT_CLONE`/`TP_CLONE`, `DMGT_WAVE`, `DMGT_APATH`, `DMGT_BUSES` and others.
  - Run both and compare the logs event by event.
- `tools/sty/cap.sh <case> [ms]` compares the two on a case of `tools/sty/cases.py`, in `/tmp/real/sty`.

## DirectSound against Windows

- `tests/fuzzcmp.py <first seed> <seeds> [ops]` runs `dsfuzz.exe` under both DirectSounds (through comcmp.sh, in
  chunks of 25 seeds) and lists each seed's first difference by risk; `dsfuzz.exe formats` sweeps CreateSoundBuffer
  over a grid of formats. Windows 7's DirectSound divides by zero on some CTRLFX formats (24-bit, more than two
  channels, WAVE_FORMAT_EXTENSIBLE), which the sweep leaves out.
- `tests/comcmp.sh fxtest.exe <section>` with `FXPROBE_LOG=fxlog.txt FXPROBE_DATA=fxdata.raw FXPROBE_VERBOSE=1`
  compares SetFX against Windows 7 (`FXTEST_ONLY` / `FXTEST_SIZES` narrow the data section to one run). Register
  XP's dsdmo (5.3.2600.5512) in the Microsoft prefix for it: Windows 11's, patched (`tools/dsdmo`) with `msvcrx`,
  hangs building a chain under Wine 9.21 (`api`, `seq` and `data` never finish), and is needed only for bit-exact
  effect output (`tools/dsfx`).
- `tests/comcmp.sh primtest.exe [levels|api|secondary|more|object|refs]` compares the primary buffer and
  DSSCL_WRITEPRIMARY; [the differences](HISTORY.md#primary-buffer) are the ones kept on purpose.

## DirectSound and EAX against ALchemy

- **Against ALchemy:** `dsfuzz.exe <first> <seeds> [ops] eax` adds IKsPropertySet calls: QuerySupport, Get and Set
  of the EAX 1-5 sets and the voice manager's, with edge sizes, ids and values. Half the Sets start from what the
  property holds, with one value changed, and every Set is read back. Windows has no EAX, so this mode is for
  ALchemy only.
  - `tools/alchemy-kit` (run.bat, README.txt, reAL.ini with `fixes=false`; add `dsfuzz.exe` and reAL's
    `dsound.dll`) runs dsfuzz on a Windows PC, under ALchemy's dsound.dll and under reAL's: 600 seeds of plain
    calls, 600 of EAX calls, and the format sweep. `run2.bat` runs ALchemy alone, one seed per process (a crash
    loses one seed); `run3.bat` runs `alprobe.exe` (tests/alprobe.c, DirectSound and EAX case by case) under ALchemy.
  - `run10.bat` needs no surround speakers: `spkprobe.exe <stereo|quad|51|71> [eax]` gives the dsound.dll next to it an
    output of its own and measures what each speaker is sent (`tools/spkcmp.py` compares two of its outputs). It also runs
    the comparison tests under the PC's own DirectMusic and DirectSound; `kitrun.exe` goes through `run10.txt`, the list.
  - `run11.bat` is the same for EAX as it is heard: `eaxprobe.exe <part> [stereo|quad|51|71]` measures a sound's direct path
    and its reverb for every source property of EAX 2, 3 and 4, with distance and cones, every environment, EAX 4's effects
    and slots, Doppler, volumes, many sounds at once and how long a change takes (the parts are listed in the source).
    reAL's half runs under Wine, with `fixes=false` and `resampler=alchemy` (`linear` up to 3.2.2), and `tools/spkcmp.py` compares.
  - `run12.bat` is the rest of DirectSound: `dsprobe.exe <part> [speakers] [the output's rate]` (sample rates and formats, pitch,
    how sounds begin, end and loop, distances, cones and the listener, sounds in motion, overload, writing into a playing
    sound, the cursors, hardware buffers, focus, the primary buffer), and what `run11.bat` left of EAX: `eaxprobe.exe`'s `more2`,
    `more3`, `kinds` and `glide`, and its other parts on more speakers and at other rates. Speakers: `stereo`, `phones`, `mono`,
    `surround`, `quad`, `51`, `51side`, `71`, `71wide`.
  - `run13.bat` is six minutes: which banks Windows' MIDI synthesizer plays programs from (`banktest.exe`, recorded; `banks.py`
    in the kit's folder reads it), and `dsprobe.exe`'s loudness and output rates again.
  - `run14.bat` is a minute: what is left of a song's settings in that synthesizer after midiOutReset, and after the device was
    closed and opened (`banktest.exe again`).
  - `runxp.bat` is for Windows XP, without ALchemy: the comparison tests on XP's own DLLs, and its synthesizer and DirectMusic
    recorded from "Stereo Mix". `forxp.py` marks the programs for XP and lists what they call that XP lacks; `dmcheck.exe` says
    which of Microsoft's DirectMusic a Windows has.
  - `tests/fuzzcmp.py --files ALchemy_ds.txt reAL_ds.txt` compares what comes back.
  - A crash or hang (`DSFUZZ_TIMEOUT`) is printed and ends the batch without a dialog.

## Effects sample by sample

- `tools/dsfx/cmp.sh <effect> <rate> <ch> <bits> <chunk> [params]` runs a dsdmo effect (dmgt dmo) and reAL's
  port (build/test_dsfx) on the same signal and compares samples and parameters. `DMDIR='Z:\home\user\re\dmxp'`
  picks XP's dsdmo (needed for i3dl2); `DMO_I3DL2_QUALITY` / `DMO_I3DL2_PRESET` set those first. dmgt's
  `DMO_DUMP`, `DMO_FRAME` and `DMO_PROBE` (a hook that saves the stack at an address) with test_dsfx's `DSFX_DUMP`
  are how the I3DL2 translation was checked against the original.

## waveOut, MIDI and A3D under Wine

- `wotest.exe` and `wocomp.exe` (compressed formats), with reAL's `winmm.dll` and `dsound.dll` beside them and
  `WINEDLLOVERRIDES="winmm,dsound=n,b"`: what they check is under [waveOut tests](HISTORY.md#waveout-tests) and
  [compressed formats](HISTORY.md#compressed-formats). `wotest.exe exit` (with `exitclose.dll` too) leaves closing its stream
  to a DLL as the process ends.
- `streamtest.exe` (`midi=on`): a midiStream's events, tempo, positions and callbacks; `close` closes it from a callback,
  `stopped` from one that a Stop or a Reset sends, `threads` while another thread is at it.
- `voltest.exe`: the primary's status, the MIDI volume's sides and the mixer calls, with `cmss=on`, `midi=on`,
  `midireverb=on` and `waveout=on` in `reAL.ini`.
- `WINEPREFIX=... sh tests/a3d.sh`: A3D. What it sounds like was measured with Aureal's own driver in 86Box (`tools/a3d-kit`). It needs a sound output and a display; the echoes as recorded are checked
  only with PulseAudio.

## Locks and reloads

- `build/lockstress.exe <seconds> <segments...> [script.spt]` (Wine) runs four threads on one loader and one
  performance: loads, plays, garbage collection and cache clears, and script calls. A watchdog reports a
  deadlock. `build/lockorder.exe` forces two of those meetings: a Load paused inside the loader's lock against
  a play, or against a segment's last release (`release`); and a VBScript routine against a script's teardown
  (`vbs`).
- `TP_RELOAD=<ms>` makes `test_perf` load every track of the playing segment again from its own chunk.
  Build it with `-fsanitize=address` to check the reload path.

## Everything at once: realstress

`realstress.exe [minutes] [soak] [seed=N] [voices=N] [threads=N] [only=ds,eax,music,a3d,wave,midi] [cycle=SECONDS] [log:file]` runs
DirectSound, EAX, DirectMusic, A3D, waveOut and MIDI together from about 18 threads. On Windows put it in a folder with reAL's
`dsound.dll` and `winmm.dll` and a `reAL.ini` with `a3d=true`, `redm=true` and `midi=true`; it needs no other file, and says
which parts reAL serves. The sounds are soft tones, many of them.

- It goes round by round (12 s): all made, used, let go of, and then what the process still holds is counted. Growth is the
  middle slope between rounds, from the ninth on: 16 rounds are needed. The limits and where they come from are in the source,
  at `leaks`.
- Exit code 0: `realstress: ok`; 1: `realstress: FAILED (why)`; 3: a hang; 4: a crash. The last two say where every thread was.
- The same `seed=` makes the same choices again, though not at the same moments. `voices=600 threads=12` loads it more,
  `only=` tells the parts apart, `cycle=3` finds small leaks sooner.
- Under Wine GDI and USER objects are not counted.
- `soak` is for long runs (`realstress.exe 480 soak log:realstress.txt`, a night): beside the rounds, four loops, streams, a song
  that repeats for ever, A3D sources, waveOut and a MIDI stream play from the beginning to the end, and the clocks reAL reads run over a
  minute after the start. What is kept is told every ten minutes by the hour, and over more than 64 rounds the limits shrink: the
  process may grow by 13 MB in all, its heap by 2 MB, however long the run.
- `tests/long.sh 26` does what a night cannot: a day of sound through each part, in a little over an hour. At 4.0.0 none was more than
  0.04 dB from its first minute.
- 4.0.0's night on Windows (8 hours, 334 million calls, 1.5 million sounds made): `realstress: ok`, no wrong
  answers. The heap ended where it began (21.5 MB; its blocks 11590 to 11666, none more in the last 100 minutes), handles and
  threads did not move. The process kept 0.7 MB an hour more, less and less: not in the heap's blocks, so nothing reAL holds.

## Mutated files

- **Mutated files** (`tools/fuzz`): `native.py` runs reDM's file parsers and performance natively under
  AddressSanitizer (segments, the styles and collections they name, DLS; the fixes on; with notifications half the time,
  and a limit on memory); `wine.sh` runs
  `tests/ldfuzz.c`, the same through the COM layer under Wine (loader, scripts and their routines, containers,
  audiopath configurations, chord maps and the composer, playing). At 1.6.2: 350,000 native runs and about a million
  inputs under Wine without a memory error.

What they found is in
[the history](HISTORY.md#loops-repeats-and-clock-time-segments-found-with-mutated-files-162-to-220).

## Benchmarks

- `wine build/bench_mix.exe [seconds] [reAL_hrtf.bin | builtin]` times the mixer's stages (voices of each kind and format, the
  reverb, a heavy scene) per 10 ms block, built as the DLL is.

## Known reference races

- Known reference races (Microsoft varies from run to run):
  - ALMOSTEND notification times.
  - First-chunk tempo note-offs in a few segments, including t_temple.
  - One wave-voice allocation interleave in a cloned wave segment.
  - GetSegmentState right after a segment is played: whether the transport thread has started the state yet
    (comtest sleeps before stopping to keep clear of it).
  - Whether a segment's first Play happens in PlaySegmentEx or on the transport thread (which rand() a
    recompose at the start uses); comptest's recomp mode starts its segments a second ahead to keep clear of it.
