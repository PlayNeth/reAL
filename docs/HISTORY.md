# reAL history

How each part of reAL came to be as it is: what was found, measured and changed, with addresses and numbers. It is
arranged by area, with the toolchain, the audits and the fixes of single releases at the end. An entry says what held
when it was written, and a later one can overtake it: [STATUS.md](STATUS.md) has the current state, and
[TESTING.md](TESTING.md) how the tests are run.

## Contents

- [Output, mixer and resamplers](#output-mixer-and-resamplers)
  - [The DirectSound side in one line](#the-directsound-side-in-one-line)
  - [Output rate (`outrate=`)](#output-rate-outrate)
  - [Inaudible voices](#inaudible-voices)
  - [Output limiter](#output-limiter)
  - [Output conversion and dither (`outbits=16`)](#output-conversion-and-dither-outbits16)
  - [Resampler kernels and the play cursor](#resampler-kernels-and-the-play-cursor)
  - [Costs cut, the output the same](#costs-cut-the-output-the-same)
  - [`resampler=bright` (3.0.0)](#resamplerbright-300)
  - [`resampler=alchemy` (3.3.0)](#resampleralchemy-330)
- [3D panning and HRTF](#3d-panning-and-hrtf)
  - [3D on stereo speakers without HRTF](#3d-on-stereo-speakers-without-hrtf)
  - [SOFA files](#sofa-files)
  - [Built-in HRTF (MIT KEMAR, to 3.0.0)](#built-in-hrtf-mit-kemar-to-300)
  - [SADIE II's KU100 in place of KEMAR, and the bass (3.1.0)](#sadie-iis-ku100-in-place-of-kemar-and-the-bass-310)
- [DirectSound API: primary buffer, Windows, ALchemy](#directsound-api-primary-buffer-windows-alchemy)
  - [Primary buffer](#primary-buffer)
  - [Reference counts](#reference-counts)
  - [Deferred 3D settings](#deferred-3d-settings)
  - [Listener orientation](#listener-orientation)
  - [Buffer sizes](#buffer-sizes)
  - [Refused calls in the log](#refused-calls-in-the-log)
  - [Compared with Windows by random calls](#compared-with-windows-by-random-calls)
    - [Known differences from Windows, kept on purpose](#known-differences-from-windows-kept-on-purpose)
  - [Measured against ALchemy](#measured-against-alchemy)
    - [What of ALchemy's is not copied, on purpose](#what-of-alchemys-is-not-copied-on-purpose)
- [DirectSound effects (SetFX)](#directsound-effects-setfx)
- [Aureal A3D](#aureal-a3d)
  - [Against the A3D SDK (4.0.0)](#against-the-a3d-sdk-400)
  - [Measured with Aureal's own driver (4.0.0)](#measured-with-aureals-own-driver-400)
  - [A3D 1.x (4.0.0)](#a3d-1x-400)
- [Configurator and ini files](#configurator-and-ini-files)
  - [reALcfg.exe](#realcfgexe)
    - [Games page](#games-page)
    - [Where a game's settings are kept, and known games (3.3.0)](#where-a-games-settings-are-kept-and-known-games-330)
    - [Sound, reDM and reAL pages](#sound-redm-and-real-pages)
    - [COM registrations and the manifest](#com-registrations-and-the-manifest)
    - [Looks, resources, scaling and tests](#looks-resources-scaling-and-tests)
    - [Languages, and a window that fits them (4.0.0)](#languages-and-a-window-that-fits-them-400)
    - [Not in the configurator yet](#not-in-the-configurator-yet)
  - [The user's own ini](#the-users-own-ini)
- [winmm.dll, waveOut and install.sh](#winmmdll-waveout-and-installsh)
  - [The proxy (`winmm.dll`)](#the-proxy-winmmdll)
    - [A whole Wine prefix](#a-whole-wine-prefix)
    - [Other wrappers loaded through the proxy](#other-wrappers-loaded-through-the-proxy)
    - [Two proxies in one process, and names in the loader](#two-proxies-in-one-process-and-names-in-the-loader)
  - [install.sh: `realdsound=` and Wine's own DLLs](#installsh-realdsound-and-wines-own-dlls)
  - [waveOut streams](#waveout-streams)
    - [Compressed formats](#compressed-formats)
    - [The stream's timeline](#the-streams-timeline)
    - [Loops](#loops)
    - [Pause, restart and reset](#pause-restart-and-reset)
    - [Callbacks](#callbacks)
    - [waveOut tests](#waveout-tests)
- [DirectMusic (reDM) and MIDI](#directmusic-redm-and-midi)
  - [Playback](#playback)
  - [MIDI through winmm and the GM synth](#midi-through-winmm-and-the-gm-synth)
    - [`midisynth=xp` without the limiter](#midisynthxp-without-the-limiter)
    - [`midisynth=xp` and Microsoft's `gm.dls` (2.3.0)](#midisynthxp-and-microsofts-gmdls-230)
    - [`midisynth=xp`: where swmidi.sys differs](#midisynthxp-where-swmidisys-differs)
    - [Waves reverb](#waves-reverb)
    - [3.2.0: the synth and SoundFonts](#320-the-synth-and-soundfonts)
  - [Notifications and audiopaths](#notifications-and-audiopaths)
  - [Audiopath configurations](#audiopath-configurations)
  - [Port objects](#port-objects)
    - [The sink stage and IDirectSoundConnect](#the-sink-stage-and-idirectsoundconnect)
    - [Downloads and instruments](#downloads-and-instruments)
    - [CreatePort, AddPort and music buffers](#createport-addport-and-music-buffers)
    - [The DirectX version of a performance, before Init and after CloseDown](#the-directx-version-of-a-performance-before-init-and-after-closedown)
  - [COM methods](#com-methods)
  - [Lyrics and segment trigger tracks](#lyrics-and-segment-trigger-tracks)
  - [Parameter control track](#parameter-control-track)
  - [The loader and containers](#the-loader-and-containers)
    - [Locks](#locks)
  - [Scripts, stages 1 and 2 (AudioVBScript)](#scripts-stages-1-and-2-audiovbscript)
  - [Scripts, stage 3 (automation objects)](#scripts-stage-3-automation-objects)
  - [Scripts, stage 4 (VBScript, JScript, the script track)](#scripts-stage-4-vbscript-jscript-the-script-track)
  - [Track objects on their own](#track-objects-on-their-own)
  - [Tool graphs and application tools](#tool-graphs-and-application-tools)
    - [CloseDown, then Init again](#closedown-then-init-again)
    - [The order of messages to tools](#the-order-of-messages-to-tools)
  - [Styles](#styles)
  - [Chord maps and the composer](#chord-maps-and-the-composer)
  - [The segment object (2.2.0 audit)](#the-segment-object-220-audit)
  - [Playing and stopping (2.2.0 audit)](#playing-and-stopping-220-audit)
  - [Tracks in clock time and the rest of the 2.2.0 audit](#tracks-in-clock-time-and-the-rest-of-the-220-audit)
  - [Loops, repeats and clock-time segments (found with mutated files, 1.6.2 to 2.2.0)](#loops-repeats-and-clock-time-segments-found-with-mutated-files-162-to-220)
    - [Loops with no end, and very short ones](#loops-with-no-end-and-very-short-ones)
    - [Wave files with repeats](#wave-files-with-repeats)
    - [Segments in clock time](#segments-in-clock-time)
    - [Queued and replaced states](#queued-and-replaced-states)
    - [A crash at exit](#a-crash-at-exit)
- [Toolchain, audits and releases](#toolchain-audits-and-releases)
  - [The toolchain: llvm-mingw (after 2.2.0)](#the-toolchain-llvm-mingw-after-220)
  - [2.2.1 gone through in full](#221-gone-through-in-full)
    - [2.2.1: reDM's performance](#221-redms-performance)
    - [2.2.1: styles and the composer](#221-styles-and-the-composer)
    - [2.2.1: the COM layer, loader and scripts](#221-the-com-layer-loader-and-scripts)
    - [2.2.1: the synth and DLS](#221-the-synth-and-dls)
    - [2.2.1: DirectSound, the mixer and the effects](#221-directsound-the-mixer-and-the-effects)
    - [2.2.1: winmm, the MIDI hook and the tools](#221-winmm-the-midi-hook-and-the-tools)
    - [2.2.1: tidy-ups, and what was left as it is](#221-tidy-ups-and-what-was-left-as-it-is)
  - [After 2.2.3: the sanitizers' gaps](#after-223-the-sanitizers-gaps)
    - [I3DL2's NaNs, settled in 2.3.0](#i3dl2s-nans-settled-in-230)
    - [The vocal morpher, HRTF coefficients and the file fuzzer](#the-vocal-morpher-hrtf-coefficients-and-the-file-fuzzer)
  - [2.4.0: the whole code gone through again](#240-the-whole-code-gone-through-again)
    - [2.4.0: what `fixes=false` gives](#240-what-fixesfalse-gives)
    - [2.4.0: memory and crashes](#240-memory-and-crashes)
    - [2.4.0: checked in Microsoft's DLLs](#240-checked-in-microsofts-dlls)
    - [2.4.0: application code out of the engine lock](#240-application-code-out-of-the-engine-lock)
    - [2.4.0: the reverb, smaller behaviour, costs](#240-the-reverb-smaller-behaviour-costs)
    - [Resolved since 2.4.0](#resolved-since-240)
  - [Fixes for 2.5.0 and 2.5.1 (for 3.0.0)](#fixes-for-250-and-251-for-300)
  - [The I3DL2 reverb on SSE2, and shared code (3.0.0)](#the-i3dl2-reverb-on-sse2-and-shared-code-300)
  - [The suite in the repository (3.1.0)](#the-suite-in-the-repository-310)
  - [Clicks in Condemned and F.E.A.R. (panned reverb)](#clicks-in-condemned-and-fear-panned-reverb)
  - [EAX and the effects in 3.2.0](#eax-and-the-effects-in-320)
  - [Ground truth rebuilt (tools/re)](#ground-truth-rebuilt-toolsre)
  - [3.2.0: the whole code gone through again](#320-the-whole-code-gone-through-again)
  - [A DirectMusic port deactivated (3.2.1)](#a-directmusic-port-deactivated-321)
  - [A port's clock kept to the master clock (3.2.1)](#a-ports-clock-kept-to-the-master-clock-321)
  - [Scripts and the loader's lock, InitAudio, wave files described (3.2.2)](#scripts-and-the-loaders-lock-initaudio-wave-files-described-322)
  - [ALchemy on four speakers and more, and its treble filter (3.2.2)](#alchemy-on-four-speakers-and-more-and-its-treble-filter-322)
  - [EAX as it is heard (3.2.2)](#eax-as-it-is-heard-322)
  - [DirectSound as it is heard under ALchemy (3.3.0)](#directsound-as-it-is-heard-under-alchemy-330)
  - [Microsoft's DLLs on real Windows XP and 11 (3.3.0)](#microsofts-dlls-on-real-windows-xp-and-11-330)
  - [The mixer in parts (3.3.0)](#the-mixer-in-parts-330)
- [What was agreed to remain](#what-was-agreed-to-remain)

## Output, mixer and resamplers

### The DirectSound side in one line

**DirectSound side:** 2D/3D output, HRTF, EAX 1–4 (including ALchemy's reverb and the 11 EAX4 effects),
Doppler, and WASAPI output.

### Output rate (`outrate=`)

**Output rate** (`src/device.c`, `outrate=`): reAL mixes at the rate it opens WASAPI at, and a buffer at that
rate plays as it is (the same-rate copy, no resampling).
- `device` (default): the device's mix format, as before.
- `game`: the primary buffer's format when it is 44100 or 48000 Hz; any other (22050, say) keeps the device's, as
  3D, HRTF and reverb at 22050 would sound worse than resampling. A SetFormat to another of those rates opens the
  output again at it (the mixer thread does; a short gap).
- A rate in Hz: that rate.
- The shared stream at another rate than the device's: through Wine, PipeWire switches the device to it when the
  rate is in its allowed rates and nothing else holds the device at another, and resamples otherwise; Windows
  converts (AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM). A rate the device refuses (with or without those flags) falls back
  to the device's and is not asked for again. Since 3.2.0 only once the device's own rate has opened where that one did
  not (another program holding the device for a moment used to end `outrate=` for the session), and a new default
  device is asked again.
- With `fixes`, while no device opens at all (it is unplugged) the sounds play on in time with nothing heard: they end,
  their notifications come and the cursors move (`reopen` in `src/device.c`; since 3.2.0). They stood still before, as
  they do with `fixes=false`. What Windows and ALchemy do then was not measured.
- With `fixes`, the output follows the default device (3.2.0). On Windows, DirectSound moves a playing game to a device that
  becomes the default, where ALchemy stays on its own until that is removed or disabled; both were tried in a game. reAL
  did as ALchemy, and does with `fixes=false`. The system's word (IMMNotificationClient) is acted on by the mixer thread a
  fifth of a second later (`watch_follow` in `src/device.c`): the old device is let go of only once the new one plays, and
  kept if that one does not open within five seconds. The mixer waits while a device opens, so one that takes longer than the
  output's buffer (50 ms) leaves a short gap. Rate, speakers and HRTF are taken from the new one, as at any
  opening. `tests/move.sh`: stereo to 5.1 and back.

### Inaudible voices

**Inaudible voices** (`src/mixcore.c`):
- A voice is idle when its gains and every effect send are exactly 0, current and target, and no crossfade is
  running. That covers DSBVOLUME_MIN, a 3D source muted at maximum distance, and an EAX path at -10000 mB.
- An idle voice only moves its position. Loop wraps, the end of a one-shot and notifications are the same as a
  full mix; no samples are read.
- HRTF: once its history is all silence it is skipped; its output is exactly zero then.
- CMSS-3D and its virtualizer stop after a second of silence. The upmixer keeps its block timing
  (`rl_cmss3_skip`).
- Sources whose LFE goes through the bass limiter are never idle: the limiter follows the source at any level.
- On resume, the EAX direct-path HF filter, which a full mix runs at any gain, is replayed over the frames it
  missed.
- `tests/test_idle.c` mixes random voices both ways. The output is bit-identical except:
  - the HF filter replay (within 1e-6), unless the position jumped while the voice was idle;
  - CMSS after a second of silence (its analysis state is held).
- Cost: 64 sinc voices with 32 muted went from about 9% to 5.5% of one core; a muted voice now costs almost
  nothing.

### Output limiter

**Output limiter** (`src/limiter.c`, the end of `mix()` in `src/device.c`): ALchemy's engine ends mixer -> `CLimiter`
-> `CClipper` (the conversion to the device's format, which saturates). reAL had the clipper alone, so a mix above
full scale was cut off flat: with many sounds at once that is harsh noise (12 voices at 0.35 of full scale each
through the sinc resampler: peaks of 4.2, 32% of the samples cut, the error 8 dB below the sound).
- The limiter is ALchemy's, translated from the DLL: each channel on its own, the output 3 ms late (144 frames at
  48 kHz), the gain going down towards 0.98 / peak by 1 / (5 ms) a sample at most while a peak above full scale is
  within those 3 ms, and back up by 1 / (50 ms) a sample. Below full scale it is the delay alone. A mixing call is
  taken in blocks of ALchemy's size (128 frames at 44.1 and 48 kHz), since what the limiter does depends on them.
- `tests/test_limiter.c` runs it against the DLL's own output (hashes of 270 runs made in an emulator by
  `tools/limvec.py`: nine rates, five kinds of signal, levels up to a million times full scale): the same, bit for
  bit. With the DLL at hand, `tools/limcmp.py` compares the C code with it on random blocks (infinities and NaNs
  among them), and `tools/limref.py` a model of it in Python.
- What is ALchemy's exactly is the block function. ALchemy's renderer hands it one 128-frame block after the other;
  reAL's mixer takes what the device asks for (480 frames, say), so a block starts at every mixing call and the
  last one is short. The gain comes back up in slightly different steps for it.
- With `fixes` (the default), reAL's own in its place, for three things ALchemy's lets through. It makes one line
  per block, never steeper than 1 / (5 ms), so a sudden peak of more than about 2.5 times full scale still comes
  out above it and is clipped (the test's mix of up to 4 times full scale: peaks of 1.64 out, 0.06% of the samples
  clipped). Each channel has its own gain, so a sound loud on the left moves to the right while it is held down
  (left against right down to a third of what it was). And how it comes back depends on the block size. Fixed:
  every frame above full scale has its own 3 ms line down to where it comes out at 0.98, the gain is the lowest of
  them, the same for every channel, and comes back by 1 / (50 ms) a sample. Nothing comes out above full scale;
  an infinity or a NaN in the mix is left out, and a peak beyond what a float gain can bring to 0.98 (some
  340,000 times full scale and up) is silence.
- With `speakers=` set to a layout the device does not have, the mix is folded to the device's speakers after the
  limiter, which can add channels up above full scale again. Fixed, the limiter goes by what the device's
  speakers get. ALchemy's goes by the layout's channels.
- The same 12 voices: ALchemy's 0.03% of the samples clipped, fixed none (the gain down to 0.23).
- The sinc resampler itself was measured for this and is clean (mirror images 82 dB or more below a tone up to
  0.9 of the source's Nyquist frequency). What it does do is rebuild the peaks between two samples, which linear
  interpolation never does: 2.7 dB above the samples on a clipped tone, 6 dB on clipped noise. So a loud sound
  goes above full scale sooner with it, which the limiter now takes care of.
- The delay adds 3 ms to the output's latency, as in ALchemy; positions and cursors are as before.
- `reAL.log` says every five seconds for how long the limiter held the mix down, and by how much at most.
- Cost at 48 kHz, per 10 ms block: 3 to 13 microseconds (stereo to 7.1) while the mix is below full scale, 30 to
  40 while it is held down (ALchemy's: 6 to 27 either way). At 192 kHz, 23 to 53 and about 360.
- Since 3.2.0 the quiet stretches (the delay alone) and the highest need in sight are worked out several samples at a time,
  bit for bit the same (`tests/test_limiter.c` compares them with a frame at a time). On another machine than the line
  above, 32-bit, 10 ms at 48 kHz: 2.8 to 0.3 microseconds in stereo and 6.0 to 2.8 in 7.1 below full scale, 17 to 13
  held down; held down at 192 kHz, 2.5 ms: about 140 to 43.

- 3.2.0: a float buffer's NaN, infinity or value of 2^20 and above, once resampled, plays as silence
  (`rl_mix_fixes`; `fixes=false` lets it through). One went round in the EAX reverb for good, the mix was no number, and
  the limiter silenced every sound until the game changed rooms; the damping filter and CMSS-3D kept it until the voice
  started again. Whether ALchemy guards against it is not known.

### Output conversion and dither (`outbits=16`)

**Output conversion** (`src/outconv.c`): when the device's format is 16- or 32-bit integers, the mix is converted as
ALchemy's `CClipper` does it (kernels 0x100789f0 and 0x10078dc0 of `CStaticHspSystem`): times 32768 or 2^31, rounded
to the nearest step, a half upwards, held within the format. reAL cut off towards zero, with 32767: a step twice as
wide around zero, where a quiet sound's crossings were flattened. `tools/convref.py` compares the code with the
DLL's kernels in an emulator: over 8 million samples, the same (a model of the kernels, compared with
the code on every float there is, is the same within 65536 times full scale; beyond that ALchemy's 16 bits wrap
around and reAL's hold, and a NaN is 0).
- ALchemy's 32-bit kernel lets a sample of exactly 1.0 through its upper test, and it wraps to the lowest value.
  Kept with `fixes=false`; fixed, it is the highest.
- `outbits=16` opens the output stream in 16 bits whatever the device's mix format (float, as a rule), so that the
  conversion is reAL's. If the stream is refused, the mix format is used.
- A device whose mix format reAL does not write (24 bits packed) is opened in 16 bits too; it was refused.
- Dither (with `fixes`, `dither=true`: the default for any 16-bit output, the device's own format included; 16 bits
  only): triangular noise two steps wide before the rounding. A 16-bit sound played at full volume therefore no
  longer comes out bit for bit: a quarter of its samples are a step off. The
  error is then a steady hiss of half a step (96 dB below full scale) and no longer follows the signal; a sample
  of exactly 0 gets none. It is made four samples at a time (3.2.0: twice as fast, the same samples).
  `tests/test_outconv.c`: a tone of 0.4 of a step comes out as nothing rounded and at 0.40
  with dither; a tone of 1.3 steps has a third harmonic of 0.16 rounded and 0.002 with dither.
- Recorded under Wine on a 16-bit PulseAudio sink, a tone of 0.4 of a step: all zeros with the float stream (the
  server rounds), and with `outbits=16` without dither; 0.40 of a step with it.
- On Windows the shared mixer is float and does its own conversion for the card: `outbits=16` gains nothing there.

### Resampler kernels and the play cursor

**Resampler kernels** (`src/mixcore.c`): the sinc resampler reads float, unsigned 8-bit, 24- and 32-bit sources (mono
and stereo) four taps at a time with SSE, as it did 16-bit ones; before, they went through the per-sample path.
`tests/bench_mix.c` (32 voices, 48 kHz, 10 ms blocks, under Wine; one core): float stereo 12.6% -> 3.9%, 24-bit
stereo 18.4% -> 7.1%, 32-bit mono 9.7% -> 2.6%, 8-bit stereo 6.2% -> 3.8%, 8-bit mono 3.2% -> 2.8%; 16-bit
unchanged (bit for bit). The output differs from the per-sample path by rounding only (at most 8.3e-7).
- The play cursor is the first frame the next mix still reads: with sinc, the kernel's half
  width less one behind the position (15 frames for a source at or below the output rate, 63 at 4x faster; none
  for the same-rate copy), since its taps reach back there. DirectSound lets an application write anywhere before
  the play cursor, and Unreal's Galaxy clears what was just played: the taps read its zeros, a scratch every 20 ms
  in the music (linear interpolation and Wine's dsound read nothing behind). Position notifications fire as that
  cursor passes their offsets, as on Windows. Stopped, the play and write cursors are both that cursor, and Play
  goes on from it (it never goes back, and no notification is skipped); the write cursor while playing is
  unchanged. The DirectMusic sink lines its new buffers up
  with the dry buffer's position, not its play cursor.
- 3.2.0: a loop of less than a mix, let run out just after it wrapped, fires its last pass's notifications (only
  those between the cursor, still before the wrap, and the buffer's end fired).

What the rest costs, from the same benchmark: a heavy scene (64 3D voices with EAX sends, 8 2D streams, the
reverb) about 10% of one core, 15% with HRTF; the reverb 0.5%; CMSS-3D about 1.4% per voice (off by default). The
HRTF convolution is already vectorised by the compiler.

### Costs cut, the output the same

**Costs cut, the output the same** (a hash of every sample over each format, mono and stereo, 2D, 3D and one-shot,
linear and sinc, stereo and 5.1 output, HRTF and CMSS-3D, and of the 11 EAX 4 effects, is unchanged; ALchemy's
effects are compared by `tests/test_fx.c`):
- the EAX 4 effects' delay taps rounded with one SSE2 instruction instead of a call to `nearbyint` per sample: chorus,
  flanger, echo and pitch shifter 10-14 times cheaper (EAX 4 loads a chorus into slot 1, run every block).
- the mixer (`bench_mix`, best of three, before -> after): the sinc kernel of each format called from a loop of its
  own instead of through the per-sample dispatch (16-bit stereo 431 -> 316 us a block, 8-bit mono 325 -> 192, 32-bit
  mono 308 -> 165); 24-bit samples loaded 32 bits at a time from the byte before each (817 -> 359 us, now as cheap as
  16-bit; a window at the buffer's first frame keeps the bytewise loads, so nothing before the buffer is read); gains
  and speaker-routing weights stepped only when they move (5.1 3D 463 -> 304 us); CMSS-3D's virtualizer skips the
  side filters while they read only zeros; an HRTF voice given the filter it already has doesn't crossfade. The heavy
  scene: 8.9% -> 6.8% of a core, 14.2% -> 12.3% with HRTF. (Signed zeros and NaN gains can come out differently,
  never a finite sample.)
- a listener change recomputes the playing 3D buffers (and DirectMusic's sink buffers, whose Doppler pitch the
  synth reads while they are stopped), not every 3D buffer loaded: Play works a stopped one's gains out again.
  At 300 loaded buffers an immediate listener Set went from 98 to 11 us, under the lock the mixer takes.

- Since 3.2.0, the output the same again (`tests/test_mixcore.c` and `tests/test_cmss3.c` compare the scalar loops, bit
  for bit; 32-bit build, per 10 ms): the direct path's HF filter and up to two sends' in one loop (32 voices with EAX
  damping: 241 -> 210 us with one send, 277 -> 214 with two); the speaker weights of a 3D voice that moves, four at a time
  (32 voices: 5.1 286 -> 211 us, 7.1 321 -> 212); CMSS-3D's half-band filters, left and right at once, and its table
  lookups rounded without calling `nearbyint` (a voice: 5.1 83 -> 30 us, stereo speakers 71 -> 30, headphones 55 -> 21).
- Measured and left alone: the virtualizer's biquads and early reflections on SSE2 are a fifth faster, but not bit for bit
  what the build with -ffast-math gives.

### `resampler=bright` (3.0.0)

**`resampler=bright`** (`RL_INTERP_BRIGHT`): the sinc kernel plus what it takes out of linear interpolation's. A sound of
11 kHz keeps its own tones as with sinc or better (-1.7 dB at 5 kHz, sinc's -3.6), and has linear's images above 5.5 kHz (-14 dB for a 4 kHz tone), which its
players may miss (Nerf Arena Blast). Sounds above 12 kHz use sinc. `tests/test_mixcore.c` checks both halves.

### `resampler=alchemy` (3.3.0)

`resampler=linear` was called ALchemy's since the sinc resampler came, which had never been measured. ALchemy mixes at rates of its
own: a sound goes to the next of 22050, 44100, 48000, 96000 and 192000 Hz up from its own (0x100316b0), as it is if it has that
rate and isn't pitched, else by a cubic through four samples (0x1007a5a0), and what is mixed at one rate is brought up to the next
by a steep filter (0x10076c80: flat to 0.49 of the rate, 54 dB down at 0.51), which loses 0.5 dB (a gain of 0.9441) each time.
So sounds of 22050 and 44100 Hz come out without images, those of 11025 Hz with a cubic's up to 11 kHz and none above.

`RL_INTERP_ALCHEMY` (`bus_plan`, `bus_render` in `src/mixcore.c`) does that for each voice, all the filters as one of 96 taps. What
differs: their phase, and the last hundredths before the sound's own Nyquist frequency. `tests/test_mixcore.c` holds 16 levels
measured from ALchemy, within 0.15 dB; of dsprobe's 2D cases of rates and pitch none is 1 dB off now (16 of 23 were). Sources of
more than two channels take the sinc resampler, unless they are placed in 3D (one channel is played then: their mean, or the first without the fixes). Nerf Arena Blast keeps `linear`, which was found to suit it, in the
configurator's list.

It costs about 1.7 times `sinc` for a stereo sound at 44100 Hz on a 48000 Hz output and twice for a pitched mono one at 22050 Hz
(32 of them: 4.3% and 3.4% of a core here), nearly all of it the 96 taps. The frames are read in runs and the cubic worked out four
at a time (`bus_frames`, `cubic4`): 17% and 25% less than frame by frame, the output the same to the bit in 20,000 random voices.

## 3D panning and HRTF

### 3D on stereo speakers without HRTF

**3D on stereo speakers without HRTF** (`src/spatial.c` rl_spatial_stereo_pan): a positioned source plays at
ALchemy's levels for its direction.
- They come from ALchemy 2.4.2.1's output, measured on stereo speakers (DSSPEAKER_STEREO, Windows 11):
  `tests/levelprobe.c noise` (pink noise, WASAPI loopback) every 15 degrees around and at five elevations.
- Each speaker's level against the same buffer in 2D: ahead -5.5 dB each, to the side -0.7 near / -6.8 far, the
  widest split around 30-60 degrees (about -10.5 / -2), behind -7.7 each; up and down play about as ahead.
- reAL used an equal-power pan with the centre at full level: 3D sounds came out about 6 dB louder than ALchemy's
  and Windows' (both measured), and hard to one side at 90 degrees.
- reAL's output recorded the same way is within 1.1 dB of ALchemy's at every measured direction.
- DirectMusic's sink buffers (Microsoft's DirectSound under ALchemy too) take Windows 11's levels from the same
  run: a mild pan, -7.8 dB each ahead, -6.4 / -10.1 at the side.
- Headphones take the same levels: ALchemy renders them with the filters it uses on stereo speakers (its
  responses to a click have the same levels, 11-sample ear delay and constant offset under either speaker
  configuration; SetSpeakerConfig(DSSPEAKER_HEADPHONE) on the object changes nothing either). Before 1.6.2 reAL
  kept the equal-power pan there, 6 dB louder.
- On four or more speakers the front pair and the rear one have these levels too
  [since 3.2.2](#alchemy-on-four-speakers-and-more-and-its-treble-filter-322).
- Not changed: HRTF files and `hrtf=builtin`, and 2D buffers. ALchemy's 2D is about 1 dB below Windows' and reAL's; that is not copied.
- At the listener's own position (head-relative at 0,0,0, how games play a sound "nowhere" through a 3D buffer)
  and inside the minimum distance ALchemy plays as reAL does: a source at the listener as one straight ahead, a
  thousandth of the minimum distance to the right as one to the right (`levelprobe near`, the kit's run7.bat; all
  within 1 dB). A stereo 3D buffer plays its mono sum in both. With 3D disabled ALchemy plays a stereo 3D buffer's
  mono sum too, the same on both speakers; reAL does without the fixes and keeps it stereo with them.
- The tone colour without HRTF data is not ALchemy's, only the level: ALchemy's 3D sound on two channels is its
  HRTF (ahead 8 dB down below 500 Hz and 4 dB down above; to the side the near ear gains 2 dB above 4 kHz and the far
  one loses 11). A `reAL_hrtf.bin` measured from ALchemy gives the filters themselves: `tests/levelprobe.c clicks`
  (the kit's run9.bat) records ALchemy's response to one sample from 97 directions, `tools/clicks_to_npz.py` and
  `tools/hrtf_build.py` make the file. reAL with that file, recorded the same way under Wine: a median difference
  from ALchemy of -36 dB over the directions, each ear's level within 0.05 dB (the directions ALchemy itself
  rendered with the previous position aside; the build repairs those from their mirror image).
  overall level is fitted.

### SOFA files

**SOFA files** (`hrtf=<path>.sofa`, or `reAL_hrtf.sofa` where `reAL_hrtf.bin` is looked for; `src/hrtf_sofa.c`):
- Read with libmysofa 1.3.5's HDF5 and SOFA reader (`src/sofa`, BSD licence; `src/sofa/README.md` lists reAL's
  changes): reAL's own inflate (`src/sofa/inflate.c`, table-driven for codes up to 9 bits) in place of zlib, a
  chunk size that overflowed `int` checked, and a chunk's bytes copied a row at a time (half the reading time).
- Impulse responses (DataType FIR), two ears; positions spherical or cartesian (SOFA's azimuth turned to reAL's
  clockwise one). A set measured at several distances: the distance most directions have, the farthest of a tie.
- (To 3.0.0; [minimum phase](#sadie-iis-ku100-in-place-of-kemar-and-the-bass-310) since.) Each ear's onset becomes a
  whole-sample delay: the louder ear's first sample above 10% of its peak, less 2; the
  other ear's that and the lag (within 1 ms) where the two responses correlate best below 1.5 kHz. The quieter ear's
  own threshold onset was too early on SADIE's sets (low ripple before the sound, a weak far ear: the far ear came
  out 17 samples sooner). Data.Delay is added; delays count from the set's earliest onset. 64 taps at 48 kHz (as
  long at the file's rate) from the onset, the last eighth faded; the level as the built-in set's (horizontal
  ring's mean energy 0.82).
- Directions: a set measured on rings (elevations to half a degree; most directions on rings of four or more,
  at most 64 rings) keeps them, its measured azimuths laid out evenly, mixed linearly between two measured ones;
  any other layout (CIPIC's interaural-polar grid converted) goes onto rings 10 degrees apart, 72 directions at the
  horizon and fewer towards the poles, each from its three nearest measurements (inverse angular distance). Then
  it is a reAL_hrtf.bin in memory, loaded and resampled to the output by the same code. RL_HRTF_MAX_RINGS went from
  16 to 64.
- Since 3.2.0 a file with deflate but no shuffle is read (it was unshuffled all the same, and refused as "no usable
  responses"), and arrays of more than 64 chunks; a datatype nested without end and an attribute of 10^12 elements, which
  overflowed the stack and hung the loader, are refused. `tests/test_sofa.c` makes such files itself.
- `tests/test_sofa.c` with libmysofa's test files (`SOFA_TESTS=<libmysofa>/tests ./build.sh`): CIPIC, FHK, SADIE
  (H20), LISTEN, MIT KEMAR (both pinnae), Mesh2HRTF, TU Berlin (one ring, four distances), ARI (two subjects),
  and NetCDF-written files load, the near ear louder (11-25 dB) and sooner (32-44 samples at 48 kHz) on either
  side. The D1 set and testfile (DataType not FIR) are refused, and the 23 damaged files from libmysofa's bug
  reports are refused cleanly under AddressSanitizer and UBSan (one, issue 130, overflowed `int` in the reader:
  fixed).
- Fuzzed (`test_sofa -fuzz`, AddressSanitizer, UBSan and LeakSanitizer): 4,000 damaged copies of ten of those sets
  (bits flipped, bytes and 32/64-bit values replaced, ranges copied, the file cut short), 2,346 of which still
  loaded. No memory error; one leak, of the attributes of a file refused after reading them, fixed in the reader.
  1,000 more after the reader and inflate were made faster: clean too.
- `tests/test_inflate.c` makes its streams bit by bit, one for each place in the decoder: codes of 1 to 15 bits
  (the long ones read a bit at a time, the last with fewer bits left than the nine looked up at once), a stored
  block after the bytes the decoder had read ahead, at every place in a byte, the longest match and the farthest
  distance, code lengths by runs, an output that fills before the stream ends, every error a damaged stream can
  hold, and 100,000 damaged copies. Every line of inflate.c is reached (gcov). It found one fault: a block whose
  code-length code has no codes was read through a table left unset, so what came out depended on what the memory
  held (a damaged chunk could pass as data); the table is cleared now.
- A match is copied at once where it can be (a run of one byte, or a piece that does not reach itself), not a
  byte at a time: libmysofa's 43 test files load in 1.9 s where they took 5.8 (a 32-bit -O2 build), the same
  sets out of them.

### Built-in HRTF (MIT KEMAR, to 3.0.0)

**Built-in HRTF** (`hrtf=builtin`; `src/hrtf_builtin.c`, `src/hrtf_kemar_data.h`, `tools/hrtf_kemar.py`): off by
default; `hrtf=auto` stays a `reAL_hrtf.bin` if there is one, otherwise panning, as before.
- The data: the MIT KEMAR compact set, diffuse-field equalised, at 48 kHz (mit-hrtf-lib's tables). It has 14 rings
  from -40 to +90 degrees and 710 directions; the right half is stored and the left half mirrored, ears swapped.
- Each ear's response is split into a whole-sample onset delay and 64 taps, as `hrtf_build.py` does for a measured
  set; 64 taps keep 98.7% of the energy on average.
- The level is one factor for the whole set: the horizontal ring's mean energy, both ears, is 0.82, as in the
  ALchemy measurement. A source on the right then plays as loud as panned hard right (within 0.4 dB).
- It is unfolded into the `reAL_hrtf.bin` format at load and goes through the same loader, resampling and renderer.
  The DLL grows by about 95 KB.
- `tests/test_hrtf.c` (native) checks that:
  - it loads at 44.1, 48, 88.2, 96 and 192 kHz, with the response at 1 kHz within 0.5 dB of 48 kHz's;
  - the left half mirrors the right through the interpolation;
  - 90 degrees is on the right (ear levels 15 dB apart, the far ear 30 samples later);
  - the level is as above, and a voice renders from its first direction.
- Under Wine through reAL (`hrtf=builtin`, headphones, 44.1 kHz device), white noise was recorded from four positions:
  - on the right: 13 dB between the ears, the left ear 31 samples (0.7 ms) late;
  - in front and behind: centred, and behind is 6.5 dB darker at 8-16 kHz than in front;
  - the cost is the same as a measured set (`bench_mix ... builtin`).
- A fix found on the way (`src/hrtf.c`): a voice's first direction was stored unreversed, so a voice given its
  first direction while already playing was silent on HRTF until its next change of direction. That happens when
  HRTF is loaded after the sound started, or when a playing sound becomes 3D. The bug came with the vectorised
  convolution, and Play's restart hid it in other cases. The first direction is now stored as every later one is.
- Filters for a device at another rate than the set's are resampled band-limited (a Kaiser-windowed sinc with the
  lower Nyquist frequency as cutoff, its weights worked out once per load: 3 ms at 44.1 kHz, 8 ms at 192 kHz). Linear
  interpolation used to alias below the set's rate and dull its top octave above it: the built-in 48 kHz set on a
  44.1 kHz device was up to 4 dB off at the top (95th percentile, notches aside), now 0.03 dB; 0.4 dB at 22.05 kHz,
  0.2 dB at 32 kHz, 0.06 dB or less above 48 kHz (`tests/test_hrtf.c` checks every one). This applies to measured
  sets too.

### SADIE II's KU100 in place of KEMAR, and the bass (3.1.0)

**The bass.** A set's responses were cut to the 64 taps after each ear's onset. What a response has before its onset, and
what the cut leaves unbalanced, is mostly bass: SADIE II's files, flat to 50 Hz, came out 5 dB (D1) and 7 dB (H20) down at
100 Hz, the built-in KEMAR set 8 dB down against 1 kHz where its tables are 6. Each response is now made minimum phase
(from the folded cepstrum of its levels) before it is cut, which keeps the same levels in the same 64 taps:

| D1 through `hrtf_sofa.c`, against the file at 1,761 directions | cut at the onset | minimum phase |
|---|---|---|
| level, 50-200 Hz, mean | -2.3 dB | 0.0 dB |
| level in third octaves, rms: 50-200 Hz / 0.2-1 / 1-4 / 4-8 / 8-14 kHz | 3.0 / 1.9 / 2.1 / 2.2 / 2.1 dB | 0.2 / 0.4 / 0.2 / 0.1 / 0.2 dB |
| time between the ears below 1.5 kHz, rms | 9 us | 9 us |

- The delays go with it: the louder ear's is where its taps fit the response best below 1.5 kHz, the other's such that the
  time between the ears stays the measured one. (Each ear fitted alone gave 35 us rms, not 9.) Some databases are
  recorded upside down (LISTEN), which minimum phase never is: the whole file votes on it, or neighbouring directions'
  delays jump by up to 0.8 ms.
- The delays are steadier from one direction to the next: between neighbours on a ring, both ears' together stepped by more
  than 0.15 ms (a lurch in pitch as a sound passes) at 437 places in D1 and 34 in H20, at none now.
- A file whose own bass falls steeply (the MIT files, TU Berlin's KEMAR) still ends 3 to 4 dB below itself at 90-250 Hz, 5
  to 8 before: 64 taps cannot follow it.
- Of a long response only 2.7 ms before the onset and 4 ms after it count, faded where it is cut.
- A ring keeps up to 144 azimuths (2.5 degrees), not 1,024: SADIE's D1 has 400 a ring, 17 MB of filters; now 6.5.
  Only the responses used are worked out: D1 loads in 0.45 s here (0.15 before).
- `reAL_hrtf.bin` files are used as they are: the one measured from ALchemy gives ALchemy's levels within 0.05 dB.
- Resampled filters begin four samples early (`RS_AHEAD` in `src/hrtf.c`): a minimum phase response starts at its peak, and
  at 88.2 to 192 kHz the resampler cut off what comes before it, 2.5 to 4.6 dB off in the top octaves; now within 0.2 dB.

**The set.** `hrtf=builtin` is the Neumann KU100 dummy head of the SADIE II database (subject D1, version 2-2, University of
York, Apache License 2.0; `src/hrtf_ku100_data.h`, made by `tools/hrtf_sadie.py`), in place of the MIT KEMAR set:
- 17 rings from -90 to +90 degrees and 752 directions (KEMAR: 14 from -40, 710), the right half stored, 101 KB; both
  sides' measurements averaged (they differ by 0.3 dB in the bass and 3 dB rms at 8-14 kHz). Against the file at the
  1,761 directions: 0.6 / 0.4 / 0.5 / 0.7 / 1.6 dB rms in the bands above, 13 us between the ears.
- Averaged over the directions it is flat within 0.3 dB from 50 Hz to 4 kHz; KEMAR was 8 dB down at 100 Hz.
- York's listening test (Armstrong and others, Applied Sciences 8(11), 2018; 16 listeners) had the KU100 liked best, their
  own KEMAR measurement close behind.
- As loud as before (the horizontal ring's mean energy 0.82), 64 taps, the same cost.

## DirectSound API: primary buffer, Windows, ALchemy

### Primary buffer

**Primary buffer** (`src/buffer.c`, `src/buffer8.c`, `tests/primtest.c`)
- DSSCL_WRITEPRIMARY, which ALchemy does not do (its primary buffer plays nothing), as Windows 7's DirectSound does
  it: the primary buffer holds 32768 bytes (GetCaps) in the primary format, Lock / Unlock / GetCurrentPosition work
  on it, Play wants DSBPLAY_LOOPING, Stop keeps the position, SetFormat may change the format while it plays (at
  most stereo). What it holds plays as a plain 2D voice: `primtest audio` recorded from Windows' and from reAL gives
  the same samples.
- With `fixes` on, its play cursor moves on between mixes with the time since the last one, through the frames that
  mix read, as a sound card's did (Windows 7's moves a period, 10 ms, at a time). Need for Speed II (`jnfsw.exe`)
  mixes as far as the cursor moved, and with the steps its sound and videos skipped ahead. The cursor never passes
  the frames mixed already, and the write cursor is unchanged; `primtest` answers the same either way.
- The device's secondary buffers are lost at that level (any DirectSound object's, see below): they stop, Lock /
  Play / Restore answer DSERR_BUFFERLOST,
  GetStatus DSBSTATUS_BUFFERLOST; after the owner leaves it, Restore finds them again. Buffers made at that level
  start lost. reAL's own buffers are not (3.2.0): the waveOut streams and the music, which no DirectSound object
  made. They stayed silent for good, as nothing restored them, and a game waiting for its waveOut buffers waited for ever.
- Below that level the primary buffer is as before (ALchemy's): it can be locked (what is written plays nowhere),
  GetCurrentPosition 0, GetCaps 4096 bytes, SetFormat at any level.
- The primary object as Windows keeps it: the DirectSound object holds no reference, CreateSoundBuffer hands out the
  same one while the game holds it and makes a new one, with the flags asked for, once the game has let go (it used
  to keep the first one's flags for good: a primary buffer made again with DSBCAPS_CTRLVOLUME after one made
  without it had no volume control). GetStatus has no location bits (ALchemy's and Windows'). Unlock with no
  pointer is DSERR_INVALIDPARAM (ALchemy's).
- `tests/comcmp.sh primtest.exe` differs from Windows 7 only where reAL keeps ALchemy's answers: LOCHARDWARE in
  GetCaps and in secondary buffers' GetStatus, 4096 bytes below DSSCL_WRITEPRIMARY, SetFormat and
  GetCurrentPosition below it, Play without DSBPLAY_LOOPING below it, the primary volume read back (Windows answers
  0), the listener without DSBCAPS_CTRL3D, Unlock not checked against the Lock, and the primary buffer once its
  DirectSound object is released (Windows answers E_INVALIDARG to everything then).

### Reference counts

**Reference counts** (`src/buffer8.c`, `src/buffer.c`): each interface of a buffer (IDirectSoundBuffer, IDirectSound3DBuffer,
IDirectSoundNotify, IKsPropertySet, the primary's listener) counts its own references and answers them from AddRef /
Release, as ALchemy and Windows do (`primtest refs` matches Windows 7); the buffer goes when all are released. With
one count for all, Fallout 3 and Fallout: New Vegas, which release a buffer until Release answers 0 while holding its
3D interface, freed the buffer under it and crashed at the intro. A buffer released through one interface more
often than referenced still goes (ALchemy's and Windows' count), but, as Windows', what goes keeps its interfaces:
every call on them is E_INVALIDARG and AddRef / Release answer 0xffffffff (`primtest overrelease` matches Windows 7).
Fallout's later calls on such a buffer used to land in freed memory and corrupt the heap.

### Deferred 3D settings

**Deferred 3D settings** (`src/buffer3d.c`, `src/buffer8.c`; `tests/applyprobe.c`, measured from the output under
ALchemy, Windows 11 and reAL): any apply value but 0 defers, for a buffer and the listener. Under ALchemy an
immediate set on either commits everything deferred, the other's too, and so do Play and Stop of a 3D buffer, any
3D buffer's (reAL: Play of one not playing, Stop of one playing, the cases measured); SetVolume and a 2D buffer's
Play do not. Windows
applies a deferred value only at CommitDeferredSettings, and so do DirectMusic's sink buffers here.

### Listener orientation

**Listener orientation** (`src/buffer3d.c`): SetOrientation refuses, as ALchemy (0x10043740), a front or top vector
that is all zero or has an infinite / NaN component (DSERR_INVALIDPARAM, the orientation kept). Fallout 3 sets
0,0,0 / 0,0,0 hundreds of times before the player has one; Windows refuses those too. reAL took them and its 3D
math went NaN. Microsoft's DLL also refuses parallel vectors and keeps them normalised; ALchemy doesn't, and nor
does reAL (`primtest orient`).

### Buffer sizes

**Buffer sizes** (`src/buffer.c`): a secondary buffer's size that isn't a whole number of blocks is rounded up, as
Windows (GetCaps answers the rounded size; `primtest sizes` matches Windows 7). ALchemy keeps the size as asked; both
let a Lock of the size asked for succeed. reAL used to round down, so Fallout 3's and New Vegas's Lock of a sample's
odd byte count failed; the game then took the sound as not loaded and its copy of it ran past the end of a buffer,
corrupting the heap a few seconds into the intro.

### Refused calls in the log

**Refused calls** (`src/refused.c`): with log >= 1, each HRESULT method of IDirectSound8, IDirectSoundBuffer8,
IDirectSoundNotify, IDirectSound3DBuffer, IDirectSound3DListener and IKsPropertySet goes through a wrapper put in
its vtable at load, which logs a failed call with its arguments and caller (module+offset); calls on a released
buffer's interfaces are logged too. The first 8 of each method, then every power of two, and a count at the end.
The effect interfaces (fx.c) log their own results.

### Compared with Windows by random calls

**Compared with Windows by random calls** (`tests/dsfuzz.c`, `tests/fuzzcmp.py`): seeded random DirectSound calls,
mostly at the edges, run under Windows 7's DirectSound and under reAL; each seed reports its first difference, sorted
by risk. What it found and what changed:
- A stereo CTRL3D buffer on an IDirectSound older than 8, or asked with the older DSBUFFERDESC1, was refused;
  Windows takes it. It plays as its mono sum while positioned. (ALchemy takes any 3D buffer: see below.)
- A buffer's format as Windows keeps it: nAvgBytesPerSec as given (reAL recomputed it), a float format's cbSize and
  the bytes after it (any length; GetFormat answers them), WAVE_FORMAT_EXTENSIBLE's valid bits filled in when 0.
  nBlockAlign is still settled by reAL (Windows refuses a wrong one).
- GetCaps keeps DSBCAPS_LOCDEFER (Windows and both of ALchemy's buffer classes do).
- DSSCL_WRITEPRIMARY loses every secondary buffer of the device, any DirectSound object's, and the ones made at that
  level; Stop, SetCurrentPosition and GetCurrentPosition answer DSERR_BUFFERLOST on a lost buffer too
  (`primtest lost` matches Windows 7 but for the LOCHARDWARE bit).
- 3D values as ALchemy checks them: an infinite or NaN position, velocity, cone orientation or listener factor, an all
  zero cone orientation and a negative distance are refused (they made the 3D maths NaN, or a gain negative).
  SetAllParameters takes each value as its own method does and leaves a refused one as it was (see below).
- `fixes` (reAL.ini, default on; `fixes=false` or REAL_NOFIXES turns it off, with reAL's fixes of dsdmo): a zero
  distance is refused as Windows does, and a non-finite gain or Doppler pitch never reaches the mixer. A primary
  buffer the game writes itself has a play cursor that moves between mixes (see Primary buffer).

#### Known differences from Windows, kept on purpose

Known differences it still shows, kept on purpose:
- reAL answers as ALchemy's hardware device: LOCHARDWARE in GetCaps (no location in GetStatus), DirectSound GetCaps (192000 Hz at most), DS_OK for an HRTF
  3D algorithm (Windows: DS_NO_VIRTUALIZATION), the primary buffer below DSSCL_WRITEPRIMARY.
- Read back as ALchemy: deferred 3D values read back new (Windows: the committed ones), a cone orientation as given
  (Windows normalises it), a duplicate's position 0 and the source's 3D values (Windows: the source's position,
  default 3D values).
- Non-finite 3D values are refused (Windows takes them, and its maths gives NaN).
- Lenient where Windows refuses, as ALchemy: Play's priority and TERMINATEBY / LOC flags without LOCDEFER, any dwApply
  other than 0 taken as deferred (buffer and listener, measured from ALchemy's output: tests/applyprobe.c), SetCooperativeLevel with no window, Compact below DSSCL_PRIORITY, SetSpeakerConfig
  values, GetCaps with a larger dwSize, a duplicate made through another DirectSound object, a Lock overlapping one
  not yet unlocked, Unlock lengths, notifications with no event or out of order, IDirectSoundBuffer8 from an older
  IDirectSound's buffer, formats Windows refuses (a wrong nBlockAlign, odd channel masks), a cone's inside angle wider
  than its outside one, and the ones measured against ALchemy below. None of these leaves a state the mixer cannot
  play.
- Both refuse with other error codes: mostly bad formats (reAL DSERR_BADFORMAT, Windows DSERR_INVALIDPARAM).

### Measured against ALchemy

**Measured against ALchemy** (`tests/alprobe.c`, `tests/dsfuzz.c`, run on Windows 11 under ALchemy 2.4.2.1's software
engine, Realtek output, through `tools/alchemy-kit`). reAL's API answers had come from Windows 7 wherever ALchemy's
code wasn't read; ALchemy itself, case by case (alprobe) and over 383 + 383 fuzz seeds, takes much more:
- CreateSoundBuffer:
  - a 3D buffer of any channel count from any object and descriptor (it plays as the mean of its channels while
    positioned);
  - an effects buffer of any format, object, size or flags. ALchemy has no effects (its SetFX and GetObjectInPath
    answer DSERR_CONTROLUNAVAIL); reAL's run on the buffers Windows 7 would make (`fx_ok`: IDirectSound8, PCM 8/16 or
    float, one or two channels, 100 to 200000 Hz, at least DSBSIZE_FX_MIN), the others answer as ALchemy. They
    count as hardware voices in GetCaps, as every buffer not LOCSOFTWARE;
  - any rate from 1 Hz, any dwSize (the DirectX 8 fields read only from a full DSBUFFERDESC), sizes below
    DSBSIZE_MIN and above DSBSIZE_MAX (rounded up to a block), a size and a format given for the primary buffer;
  - refused, as ALchemy and Windows: WAVE_FORMAT_PCM and IEEE_FLOAT of more than two channels (reAL took them);
  - GetCaps of an effects buffer reports LOCHARDWARE, as every other one.
- Volume, pan and frequency need no CTRL flag. Volume below DSBVOLUME_MIN is taken as the minimum; any frequency is
  taken (the mixer's loop wrap is now a division, so a step far longer than the buffer costs nothing).
- Play takes any reserved value; Lock of 0 bytes locks nothing at the offset; the primary buffer can be locked below
  DSSCL_WRITEPRIMARY (what is written plays nowhere); notification positions past the end are taken (they never
  fire), as are more than DSBNOTIFICATIONS_MAX positions (ALchemy takes 100001); IDirectSoundNotify and
  IDirectSoundBuffer8 are given for any buffer, the primary too, IDirectSound3DBuffer for any CTRL3D one and
  IDirectSound3DListener for any CTRL3D buffer and a primary made with CTRL3D (asked without, ALchemy and Windows
  refuse it; Windows also to the same object asked again with CTRL3D); AcquireResources on a buffer that isn't LOCDEFER is
  DS_OK; Initialize on an initialised object is DS_OK; an effects buffer can be duplicated (the copy plays without
  effects).
- GetStatus reports no location (reAL reported LOCHARDWARE / LOCSOFTWARE).
- SetMinDistance(0) is refused with or without the fixes (ALchemy refuses it; a maximum of 0 only with the fixes).
  SetAllParameters (buffer and listener) takes any values and applies the ones their own methods take. The buffer's
  dwSize must be exact; the listener's, not measured, at least its size, as before.
- EAX: EAX 2, 3 and 4 matched value for value (every property's default, the 27 environments, edge values of each
  property). Changed:
  - EAX 1: a NaN refused (the old NaN test folded away under fast math), decay time clamped to 0.1..20, damping to
    0..2, volume to 0..1, alone or in the all-parameters set (ALchemy reads back the all-parameters set clamped
    too: an infinite volume as 1, a tiny decay as 0.1; reAL took them as given, and an infinite or negative decay
    made the reverb blow up), the reverb mix above 1 taken as 1;
  - QuerySupport answers on any buffer, GET | SET for a known set's id, E_NOTIMPL for an id the set lacks (support
    untouched), S_OK with no support for a set it doesn't know; an EAX 4 slot's ids are its effect's 0..25 and
    0x10000..0x10005; Get and Set answer E_INVALIDARG for anything refused, and write *pcbReturned only on success.

#### What of ALchemy's is not copied, on purpose

- Not copied, on purpose:
  - formats with no channel or a rate of 0, and 0-byte buffers (ALchemy takes them, then divides by zero: most of
    its crashes in the fuzz runs);
  - a volume above 0 (ALchemy amplifies by it, +100 dB at 10000): taken as 0;
  - read-back quirks: GetPan answers pan x 65536 / 100, GetVolume and GetFrequency rounded, frequency 0 read back as
    0, a format's nBlockAlign / nAvgBytesPerSec / PCM cbSize read back as given, sizes not rounded to a block, the
    primary buffer's size as asked;
  - SetFormat on a secondary buffer (ALchemy changes its format); SetNotificationPositions(0) refused (Windows takes
    it); WAVE_FORMAT_EXTENSIBLE of 9 or more channels; EAX listener properties through a 2D buffer (ALchemy refuses
    them, reAL keeps taking them); EAX 5 (this ALchemy answers it, probably because its licence check was patched
    to grant every feature).
- ALchemy's own failures in these runs: 101 crashes (divide by zero at dsound+1e2a4 and +1f95c, access violations)
  and 61 hangs in 766 seeds; reAL none.

## DirectSound effects (SetFX)

**DirectSound effects (SetFX)**
- `src/fx.c`: the chain SetFX builds, with Windows 7's validation, placement (LOCDEFER, AcquireResources),
  GetObjectInPath, the 32-frame pre-roll and Discontinuity at Play / SetCurrentPosition. `tests/fxtest.c` (sections
  api, params, data, seq, none) matches Windows 7's dsound line for line, but for a NaN parameter in `params`:
  reAL refuses it (E_INVALIDARG), where the original's range checks let it through and Chorus' and Flanger's Phase
  would then index past their tables. Since 1.5.0, `api` also differs on the CTRLFX buffers Windows 7 refuses
  (100 and 149 ms, which it calls DSERR_BUFFERTOOSMALL; 24-bit; extensible quad; static; LOCHARDWARE; a DirectX 7
  object): reAL creates them, as ALchemy, SetFX on them answers DSERR_CONTROLUNAVAIL, and their caps show
  LOCHARDWARE where Windows 7's show LOCSOFTWARE (227 lines on 1.8.0).
- The effects' buffered DMO interface (IMediaObject::ProcessInput / ProcessOutput, dsdmo's CPCMDMO 10005480 /
  100055b0): the input buffer held (with a reference) while it has a whole frame, output in whole frames after what
  the output buffer already has, the input's time stamp moved on by the frames before, SYNCPOINT always and
  INCOMPLETE while frames are left, GetInputStatus refusing while a buffer is held, Flush letting it go (fxtest
  `process`: all match but I3DL2, which the test leaves out: reAL's is XP's, and the reference prefix's dsdmo keeps
  the input's time stamp on every part of an I3DL2 output and does not give the in-place output).
- `src/dsfx.c`: Gargle, Echo, ParamEq, Chorus, Flanger, Distortion, Compressor and Waves reverb, ported from
  Windows 11's dsdmo (10.0.26100.5074), bit-exact. XP's versions of these differ only in rounding, except XP's Waves
  (one frame earlier) and Distortion (about 2 dB quieter); Windows 11's are kept.
- `src/i3dl2.c`: the I3DL2 reverb, which Windows 11's dsdmo no longer has, from XP SP3's dsdmo (5.3.2600.5512).
  Its code is translated instruction for instruction by `tools/i3dl2/asm2c.py` (`tools/i3dl2/gen.sh` makes
  `src/i3dl2.inc`) and runs on a small emulated 32-bit machine; bit-exact for every format, quality and preset.
  Notes in `docs/i3dl2_notes.md`.
- Fixes (off with `REAL_NOFIXES` / `REDM_NOFIXES`): Echo keeps a PanDelay set before Play
  (`DSFX_FIX_ECHO_PANDELAY`); I3DL2 runs at the quality GetQuality reports (2) until SetQuality, where XP runs at
  half rate (`DSFX_FIX_I3DL2_QUALITY`); I3DL2 leaves the data unchanged at rates too low for its delay lines, where
  XP's code makes a line of length 0 and its wrap-around loops never end (up to about 200 Hz, and about 670 Hz at
  the odd qualities: `DSFX_FIX_I3DL2_RING`); I3DL2's HF filter takes the root of 0 where XP's rounding takes it below
  0 and fills the output with NaN, at an HF reference that is a multiple of the rate the reverb runs at (11025 at
  22050 Hz, half rate, with room HF at -1000 for one; also the 100-200 Hz NaNs: `DSFX_FIX_I3DL2_HFROOT`); the
  quality changed from even to odd through IMediaParams::SetParam goes on as SetQuality does, where XP runs the odd one
  on coefficients worked out for the even one, into NaN (`DSFX_FIX_I3DL2_SETQUALITY`).

## Aureal A3D

**A3D 2.0** (`src/a3d.c` its calls, `src/a3dwalk.c` what is worked out once a frame, `src/echo.c`; `a3d=true`, off by default): the COM object games ask for, its sources
played by reAL's own buffers. Unreal and Nerf Arena Blast (both through Galaxy) use it.
- What it is made from: the answers of Aureal's a3dapi.dll 3.02 on Windows 11 without its card (`tests/a3dtest_aureal.txt`
  and `a3dtest_aureal_lists.txt`, measured), which makes no source there; the rules for sources, occlusion and
  reflections are from the re-a3d-api reconstruction, those for distance, treble and echoes since measured (below).
  Aureal's faults are kept with `fixes=false`.
- Reflections: each polygon the sound is mirrored in, up to 16 a source, looked for every other 33 ms pass: delay lines
  with a low-pass each, crossfaded over 20 ms
  when anything changes, silent for the first 66 ms when new (A3D has its cards mute a new one until the next walk); with an HRTF, into 61 fixed directions that are convolved once for all sources.
  The low-passes of up to four that stay as they are run at once (SSE2, the same to the bit; those that change are
  worked out alone). One by one, 32 sources of 16 reflections took 8% of a core here, 14% with an HRTF; now less than
  half of the one and about three fifths of the other (`build/test_echo bench`).
- A source goes to its buffer by where it is from A3D's head (head-relative), and a Flush leaves DirectSound3D's
  listener alone: up to 3.1.0 it moved that of the game's own DirectSound3D and EAX sounds, and of two A3D objects the
  last to Flush had it. Nor does a
  source that starts or stops commit what the game has deferred. The metre for four or more speakers is A3D's
  (SetUnitsPerMeter). DSSCL_WRITEPRIMARY does not lose A3D's buffers, which have no Restore. A velocity that is not
  finite gives no Doppler shift (it gave 100 Hz).
- SetHFAbsorbFactor answers "unimplemented", as Aureal's own DLL does: the 2.0 manual leaves it out, the 3.0 one calls it unsupported.
- `a3dreflections=` scales their level. "Not to reflect" holds for the rest of a Begin block, with the fixes too: Nerf
  Arena Blast gives a wall as one block, small triangles not to reflect first, and with all walls reflecting its weapons
  had far too much echo. Unreal gives each triangle its own block.
- `tests/a3d.sh` under Wine: the answers, walls, reflections (read from the log at `log=3`, and a click's as recorded), Galaxy's order of calls,
  a game's own DirectSound next to it, and sources released on other threads. `tests/test_echo.c`: the echoes against each worked out one by one.

### Against the A3D SDK (4.0.0)

Aureal's own manuals, headers and sample programs for A3D 1.2, 2.0 and 3.0 (github.com/sigmaco/a3d-sdk; none of it is in this
repository). reAL's interfaces, identifiers and constants are those of the headers. All its 1.2 and 2.0 samples play. What the 2.0
manual says and reAL did not do, now does. `a3dtest.exe manual` tries each, and Aureal's own DLL was asked the same (the kit's
RUN4.BAT; `tests/a3dtest_manual.txt` has its answers). Where it does not do what its manual says, reAL does as the DLL:
- An outer cone angle of 0 is no cone. Such a source was as quiet as outside its cone wherever it was, silent with a gain of 0.
- A source goes from 3D to native and back while it plays: one loaded as native had no direction once made 3D. It gets another
  buffer at the next Flush, on the same data: a Lock held meanwhile and a copy of the source go on with it.
- SetWaveEvent: events at places in a sound, at its end and at Stop. It answered "unimplemented", and a game that waits for one hung.
- Eq is not for native sources, nor for mono ones. A mono source is 2 dB louder than one a metre ahead (it was 5.5).
- Not as the manual says: GetAudibility and GetOcclusionFactor of a sound that does not play are its last ones, 1 and 0 before the
  first (the manual: 0); the default distances are 1 and 5000 in whatever unit SetUnitsPerMeter sets (the manual: metres).
- Pan values are for native sources only, two at most; 12 fallback sources unless told otherwise, and 65 are refused; a sound that plays says it
  has the hardware (0x10000). SetHFAbsorbFactor, a material's presets and copies of it answer "unimplemented".
- Heard there and not copied: a source made 3D again after native has its distance but no direction.
- A3D 1.x's buffers are not lost to DSSCL_WRITEPRIMARY.
- A program that loads neither dsound.dll nor winmm.dll (the SDK's `simple.exe`) gets A3D from a copy of reAL's `dsound.dll`
  under the name `a3dapi.dll`, or `a3d.dll` for 1.x. The SDK's A3dInitialize has DLLs of those names register themselves:
  under them reAL does not register DirectMusic's classes.
- **A3D 3.0** (IA3d5: reverb, reflections given by hand, sources with a size, Dolby Digital) is not offered, and is written to the
  log where a game asks for it. The one game known to have been made with it is Messiah, for its Dolby Digital sound.

### Measured with Aureal's own driver (4.0.0)

Windows 98 in 86Box, whose Aureal Vortex 2 runs Aureal's own driver (3.2 of the driver, 3.02 and 3.3 of a3dapi.dll). `tools/a3d-kit` makes
the CD: the two test programs' answers go to a floppy, what they play is recorded on the host. `look.py` says whether a
recording is whole, `fit.py` takes the rules from it. In headphone mode, as the emulated card has it.
- **Treble.** The reconstruction's low-pass coefficient was used as it is, once; the card has one pole run twice, at
  `2.2741 a - 2.0736 a^2 + 0.7995 a^3` (28 distances and Eqs, to 0.002). Up to 3.3.1 distant and occluded sounds were too bright:
  14 dB at 4 kHz for one 32 away. Nothing is heard from an Eq of 0; with the fixes it stays, very dull.
- **Echoes by direction.** An echo from the side is softer than reAL had it, by 6 to 10 dB, and more so in the ear away from it
  (`rl_spatial_echo_pan`, 22 directions). Only the stereo output has it: surround and HRTF keep reAL's own levels, as
  they were not measured.
- **A new source faces ahead**, not away: it only shows in one with a cone and no orientation set.
- As they were already: the level by distance (1/r, to 0.05 dB), the echoes' delays, the half-second fade behind a wall, three
  walls with and without a Tag. The 0.5% steps of the card's gain are not copied.
- reAL recorded with the same programs afterwards: the same poles and levels, the echoes within about 1 dB.

### A3D 1.x (4.0.0)

`src/a3d1.c` and `src/a3dlaw.c`, `a3d=true` as for 2.0. An A3D 1.x object is an IDirectSound with IA3d and IA3d2 beside it, so
it is reAL's own, its 3D buffers placed by A3D's rules.
- **How a game gets it:** from COM (`CLSID_A3d`), or from `_A3dCreate@12` in an `a3d.dll`. The one in a game's folder looks for
  Aureal's driver and gives plain DirectSound when there is none, so reAL makes its A3dCreate jump to its own, as the DLL
  is loaded (`LdrRegisterDllNotification`). Where the game has none and wants one, reAL's `dsound.dll` copied as `a3d.dll` is one.
- **The rules**, as recorded (`tests/test_a3dlaw.c`): the level is distance to the power 0.5 + R/2 up to a rolloff R of 1 and
  1 + (R - 1) / 18 above, none at 0; the treble as above with 17 / SetHFAbsorbFactor, times the minimum distance for a
  game that has said its version (RegisterVersion, 10 or 12; to 0.003) and as it is for one that has not (to 0.001), which SetRolloffFactor and
  SetDopplerFactor set back to R; the cone in steps of 0.4 dB, each ear by its own angle (with an HRTF their mean); Doppler at 340.5 m/s, an octave
  at most; within 2.5 cm no direction.
- **The answers** are Aureal's (`tests/a3d1test_aureal.txt`) but for the caps. No EAX on its buffers, as there.
- With `fixes=false` a buffer whose 3D was turned off and on again has no direction until it is given a position, as Aureal's.
- With `fixes=false` too, and no version said: the minimum distance is taken by the distance factor there is as it is set, the
  position never, so that a minimum of 1 set with a factor of 2 is one of 2 from then on.
- DSBCAPS_MUTE3DATMAXDISTANCE, which came after A3D 1.x and which Aureal's ignores, is kept with the fixes.
- A buffer with its 3D off is 2 dB louder than one a metre ahead, as 2.0's mono. SetPan of a 3D buffer is refused while its 3D is on (off: not
  asked, and taken here). So is Play once the game writes the primary buffer (asked once, after the card had been filled).
- Heard with `fixes=false` against Aureal's driver (`tests/a3d1_manual.py`: 26 sounds by distance, rolloff and version): levels to 0.03 dB,
  the low-pass to 0.003.
- Not copied: the splash screen; that the card has 76 3D buffers and what is refused beyond them; that a buffer in software (DSBCAPS_LOCSOFTWARE) is
  only ever at the left or the right; that a buffer without 3D plays 1.7 dB louder than one with its 3D off (3.5 here, as reAL's 3D is softer).

## Configurator and ini files

### reALcfg.exe

**The configurator** (`config/reALcfg.c`, `build/reALcfg.exe`): what ALchemy's program is to ALchemy. Plain Win32 in
one C file, no runtime beside it, built by `build.sh` with everything else; it runs on Windows and under Wine.

#### Games page

- Games page: the list (kept in `%APPDATA%\reAL\reALcfg.ini`, UTF-16), install and uninstall into a game's folder,
  and per-game overrides in the game's `reAL.ini`, each "(all games)" unless set: 14 of them in 2.3.0 (Buffers,
  Duration and the output buffer added, typed, as the README and the example ask for per game), 16 with A3D's two, three
  columns of six, the save button in the last place (2.2.4 laid 11 out three to a column, and the fourth column, `fixes`
  and `enabled`, was off the window's edge). Under them, read-only, what reAL also takes for the game from
  elsewhere, read as reAL's config.c reads it: a `[game.exe]` section of `%WINDIR%\reAL.ini` or of the user's
  file, the keys of the game's own `reAL.ini` outside its `[default]`, and, with reAL installed there, the
  `dsound.ini` beside it (ALchemy's flat file; reAL reads it beside its own DLL). install.sh copies the example to
  `%WINDIR%\reAL.ini`, whose `[CLAW.EXE] midi=true` the page showed as "(all games)" before. One line, cut off
  with an ellipsis where it runs long. The list says when a game's reAL is another than the one beside the
  configurator ("(here: 2.3.0)"); each DLL is read once for its marks and version.
  - Install looks at everything before it touches anything. A DLL of the game's own is set aside as `.reAL-backup`
    (never over one set aside before) and put back at once if reAL's cannot be copied, and by uninstall. A
    `winmm.dll` of reAL's that the game has is brought up to date with `dsound.dll` whether the box is ticked or
    not. Read-only files (games off a CD) are handled. An exe that is not 32-bit x86 is refused.
  - Under Wine a per-application override is made only where there is none, noted in the configurator's file, and
    removed with reAL only if it was made here, is still as it was made, and no other listed game with the same
    exe name still needs it. One that was there and is not `native` is reported: reAL may not load. Keys left
    with nothing in them are removed; a key that holds anything else of the user's (winecfg's Windows version
    for the game) is not.
  - Which reAL a game has is told by a mark in the DLL (`reAL-version:`), not by its version resource, which the
    DLLs carry as well: Wine answers a version query for a file named `dsound.dll` with its own DLL's. A reAL from
    before 2.0 is known as reAL (by `reAL_winmm_bind`, or `reAL.ini` for one before 1.7.1) without its version.

#### Where a game's settings are kept, and known games (3.3.0)

- "Kept in": the `reAL.ini` of the game's folder, as before, or a `[game.exe]` section of the user's own file, for a folder
  that needs an administrator to write. The page shows what is in either (the folder's wins, as in reAL). Saving keeps
  them in one place: written there first, then taken out of the other. A game with none yet starts with its folder, or with
  the user's file where the folder can't be written. A section goes by the exe's name, so it holds for every game whose
  exe has that name; the page says so when the list has another. Keys in the section that the page has no field for stay, and
  are shown read-only. An exe whose name reAL couldn't find as a section (letters outside the code page, a `]`) has its folder only.
- "Fill in what it needs" shows for a game known to need something: `s_known` in `config/reALcfg.c`, what was found with
  the game itself. It fills in the fields and the `winmm.dll` box; nothing is written until Save and Install.
  - Midnight Club 2 (`mc2.exe`): `redm=true`. Its EAX plays with the defaults, and it loads `dsound.dll` itself.
    (its "Unsupported backbuffer format - please try 32bpp mode" at the intro, and the crash after it in `mc2.exe`, are the video
    mode saved in its `options.cfg`, not reAL's: deleting that file cured it.)
  - Nerf Arena Blast (`nerf.exe`): `a3d=true`, `resampler=linear`, `winmm.dll`.
  - Unreal (`Unreal.exe` with `Galaxy.dll` beside it): `a3d=true`, `winmm.dll`. Its A3D plays with `Use3dHardware=True`.
  - Unreal Tournament (`UnrealTournament.exe` with `Galaxy.dll`): the same, as it takes A3D 2.0 through Galaxy too.
  - Pajama Sam 2 (`PAJAMA2.HE0` beside it, whatever the exe): `winmm.dll`.
- `tests/cfgui.c` (`tests/cfgui.sh`, in the suite) uses the page through its buttons with made-up games.

#### Sound, reDM and reAL pages

- Sound, reDM and reAL pages: every key of `reAL.ini` (A3D's two since 3.2.0), kept in `%APPDATA%\reAL\reAL.ini`. What shows for a key the
  user's file has not is what holds without it (`%WINDIR%\reAL.ini`, else reAL's default); a key set to just that,
  or emptied, is taken out of the file. `music=`, reDM's switch before 2.0, is read and replaced by `redm=` when
  saved. Paths the system's code page cannot write are refused: reAL reads its ini files in it. Since 2.3.0 a
  number or rate typed (here or on the Games page) that reAL would clamp or read as 0 is refused too, naming the
  field and what it takes, with that field's page brought up; spaces round a value are trimmed, as reAL does, and
  a value a file has already is let be. Each column's labels are as wide as its own longest. Labels made
  accurate: `disabledirectmusic` refuses Microsoft's DirectMusic's private interfaces (it does not leave
  DirectMusic alone), the output buffer's range, the log levels, and the `winmm.dll` box (it also brings reAL into
  a MIDI game that never loads `dsound.dll`).

#### COM registrations and the manifest

- The two COM registrations, both of the DLLs beside the configurator: DirectSound's two classes under the user's
  `Software\Classes\CLSID` (undone only where they point, by a full path, at a reAL or at a file that is gone), and `reDM.dll`, a
  copy of `dsound.dll`, registered through `regsvr32` (elevated on Windows), whose exit code is reported. Since 4.0.0 it is not
  started hidden and silent: that is what virus scanners look for, and regsvr32 says itself how it went.
- The manifest asks to run as the user who starts it, which also keeps Windows from quietly redirecting writes
  into a protected folder.

#### Looks, resources, scaling and tests

- The colours and the font are the system's; on a dark scheme (Wine) the visual styles are left off, since they
  would draw light controls on it.
- Tested under Wine in a scratch prefix by driving the controls: install (with and without `winmm.dll`, over a
  read-only DLL of the game's own, twice in a row), uninstall with the backup put back, the overrides and their
  note, saving both kinds of settings (a key set, set back, emptied; `music=` replaced), the reDM registration
  and its undoing.
  Not run: on Windows itself; the COM redirect (Windows only); the file dialogs; switching pages by mouse (each
  page was opened by its command-line switch); a MinGW gcc build of the resources (binutils `windres`).
- Its resources as llvm-mingw's `windres` makes them are byte for byte zig's (2.2.0 and before).
- Its sizes are for 96 dots per inch and are scaled to the screen's as it starts (the manifest says it is
  DPI-aware, so Windows does not stretch it blurred); under Wine at 144 the window is half as large again, sharp.
  A second screen of another scale is Windows' to stretch. They are drawn for a font 11 dots high at 96 (Tahoma 8,
  Windows XP's and Wine's); since 2.3.1 a larger system font (Segoe UI 9, a larger text size, a Wine set up with
  another) makes the whole window larger with it, as 2.3.0's Games page cut "(all games)" short in one. The Games
  page's columns are as wide as their labels and widest choices need, what is left shared among the fields.
- Its icon (`config/reALcfg.ico`: the AL of the wordmark in white on the marine blue, the bar under it) is drawn
  at eight sizes by `tools/mkicon.py`. The README's wordmark (`docs/logo.png`, and `logo-dark.png` for a dark
  theme) is drawn by `tools/mklogo.py`, in the configurator's colours.
- Tested for 2.3.0 under Wine, screenshots of every page and a small program sending the controls' messages:
  typed values refused and saved on both kinds of page (out of range, not a number, spaces round, a field
  emptied), the page of a refused field brought up, the sections shown, the XP notes.

#### Languages, and a window that fits them (4.0.0)

- Twelve: English, Brazilian Portuguese, Spanish, French, German, Italian, Polish, Russian, Japanese, Simplified and Traditional
  Chinese, Arabic. Windows' own to begin with (Taiwan's, Hong Kong's and Macau's Chinese is the Traditional), another by the box at
  the top, kept as `language=` in `reALcfg.ini`. Picking one makes the window again at once, with what was changed and not saved.
- The texts are in `config/lang.h`, found by the English one. Whole sentences only: until then some were put together from
  pieces, which another language orders in another way. Values (`auto`, `true`) are reAL's words and stay.
- The layout was drawn for English. Now each column, button and the window itself take the width their texts need (800 to about
  890 at 96 dpi, by language), and a page's two columns share theirs by need.
- Arabic mirrors the window (WS_EX_LAYOUTRTL); the wordmark is not turned round. Paths and Latin words carry marks that keep them in
  order. Wine mirrors the window and still writes from left to right, so there the direction is told in the text itself.
- Japanese and Chinese take a font of their own where Windows is in another language, as the one Windows falls back on may draw
  some letters as the other language does. Wine falls back on none: a font that has the letters is looked for there.
- The box around the two COM registrations said "for this Windows user"; reDM's is the machine's. It says "Registered with Windows".
- `tests/cfgcheck.sh` looks for what went wrong before: "(all games)" cut short in a larger font (2.3.0), a column off the window's
  edge (2.2.4), a key or a limit of reAL's that the configurator had not or had otherwise, a value that did not come back. Its
  first run found `midirate=` missing from `reAL.ini.example`.

#### Not in the configurator yet

- Not yet: keys outside sections (the Games page shows those it finds, read-only).

### The user's own ini

**The user's own ini**: `%APPDATA%\reAL\reAL.ini` (opened by its wide name: a user's name may hold letters the
system's code page has not). `rl_config_load` reads what the machine's file (`%WINDIR%\reAL.ini`) has for every
game, then what the user's has, then the `[game.exe]` sections of both, then the files beside the DLL and the
game as before. So settings for every game need no administrator, and do not undo what either file holds for one
game. Under Wine: machine `[exe]` 15 and `[default]` 30 with the user's `[default]` 40 gives the game its 15;
the user's `[exe]` beats both; the game's own file beats all. `redm=` is the key that turns reDM on; `music=`,
its name before 2.0, is still understood.

## winmm.dll, waveOut and install.sh

Since 3.2.0 the game's `reAL.ini`, the `dsound.ini` and HRTF files beside the DLL, `REAL_INI` and the default `reAL.log` are
opened by their wide names too: in a folder with letters outside the code page none of them was found. A UTF-8 mark at
the start of a file no longer spoils its first line.

### The proxy (`winmm.dll`)

**waveOut (reAL's `winmm.dll`)**
- `winmm.dll` (`winmm/`): Windows 11's 193 exports, each a jump to the system's winmm (`winmm/gen.py` makes the
  tables from `winmm/exports.txt`; an export the system's lacks, as Wine's WOW thunks, answers
  MMSYSERR_NOTSUPPORTED). The first waveOut, midiOut, midiStream or mciSend* call, or
  mixer* call that takes a waveOut handle, loads reAL (`dsound.dll`, found the
  usual way) and takes its waveOut functions (`reAL_winmm_bind`); MIDI and MCI stay the system's, which reAL hooks in
  place as without the proxy (`rl_midi_hook` finds the system's winmm through `reAL_winmm_proxy`). `waveout=false`:
  waveOut stays the system's too.
- The proxy also has the eight driver exports Wine's winmm has and Windows 11's lacks (DrvOpen, DrvClose,
  OpenDriverA, GetDriverFlags and the like, 201 in all): a DLL or an old game that imports one loads with the proxy
  in the way, where its loading failed. On a winmm without them they answer MMSYSERR_NOTSUPPORTED.

#### A whole Wine prefix

- For a whole Wine prefix (`install.sh --winmm`, no game named): reAL's `winmm.dll` takes the place of Wine's in the
  system directory, Wine's stays beside it as `winmm.dll.wine`, and the proxy, finding that the system's winmm is
  itself, loads that one. Wine's winmm works under that name (wotest 13 of 13, MIDI through the hooks, MCI, the
  DirectSound tests, all with nothing next to the exe).

#### Other wrappers loaded through the proxy

- Other wrappers can come into a game through the proxy (`attach_beside`), for a game that would never load them
  (a DirectDraw or GDI layer in a game that draws with GDI, say): every `.dll` beside the proxy that exports
  `void WINAPI WinmmProxyAttach(void)`, under that plain name, and that the game hasn't loaded already, is loaded
  from the proxy's DllMain and that is called, in the order the directory lists them. The export is read from the
  file mapped as an image before anything is loaded, so a DLL without it never runs (under Wine, a builtin that the
  load order puts in its place is loaded and let go again); an EXE, a 64-bit DLL, or a name that only `*.dll`'s
  short-name match finds (`foo.dllx`), is passed over. Not from the system directory's copy (`install.sh --winmm`
  for a prefix), which every program has. `WinmmProxyAttach` runs inside the loader's lock, so it should do no more
  than a DllMain may; a waveOut, midiOut, midiStream or mciSend* call made there (or from any DllMain) goes to the
  system's winmm, since loading reAL needs that lock, as the proxy's comments always said it did. Under
  Wine: a DLL with the export is loaded and called (as `ddraw.dll` and under another name), one without it (another
  `ddraw.dll`) is not loaded, nothing happens with none, the prefix's copy loads nothing from the system directory or
  the game's, and wotest passes 13 of 13 with a DLL attached.

#### Two proxies in one process, and names in the loader

- Two of reAL's proxies in one process (a copy next to a game, in a prefix where reAL's is the system's): the real
  winmm is the one at the end. A proxy goes through another to it, and does not load if it finds only proxies.
  reAL does the same with the winmm it is handed and the one it hooks for MIDI (`rl_winmm_real`), since the proxy
  of 1.8.1 names what it found in the system directory; and the system's copy leaves reAL to another copy in the
  process (found among the loaded modules, not by name), passing on what it is sent. Without these, reAL was handed a proxy's exports as the
  system's functions and the first call it passed on came back to it until the stack ran out. Run under Wine with
  the copy next to the game from 1.8.2 and from 1.8.1, each with and without either version's `dsound.dll` beside
  it, and the system's copy loaded by its path at different moments (42 runs). The proxy holds no lock while
  reAL loads (a call from a DllMain on another thread waited for it with the loader's lock): other threads wait
  for the one that loads it, five seconds at most, and a thread that holds the loader's lock not at all.
- Next to a game, the proxy and the system's winmm are both called `winmm.dll`. Wine's loader gives a DLL that
  imports the name the module it looked up last, which every look at the system's exports made the system's: a
  DLL loaded while reAL was being bound got Wine's winmm and played past reAL (four runs of six; in 1.8.0 and
  1.8.1 too). Under Wine the proxy cuts the other module's name short in the loader's list (`winmm.dl`; path and
  file untouched), and the name is the proxy's alone (twelve of twelve; eight of eight with both copies loaded).
- The proxy may be called before its DllMain is through: the real winmm it is loading loads DLLs that import
  `winmm.dll`, which is the proxy, and Wine's msacm32 calls it from its DllMain when its driver cache is empty.
  In 1.8.0 and 1.8.1 that was a jump through an unset table: winmm failed to initialise and no program that
  imports it started (with the copy next to the game too) until one had run on Wine's own. Every entry now starts
  at a stub that asks `proxy_target` where the call goes: the real winmm's export meanwhile, found on the module
  as it loads.

### install.sh: `realdsound=` and Wine's own DLLs

- `install.sh` writes `realdsound=C:\windows\system32\dsound.dll.wine` into the prefix's `reAL.ini` (first in
  `[default]`; not when a realdsound= is there already, nor when Wine keeps only a placeholder), and `--uninstall`
  takes it out.  Without it reAL, being the system's `dsound.dll` itself, had nothing to pass capture to: no devices,
  and DirectSoundCaptureCreate failed (DSERR_NODRIVER).  The `native,builtin` override chooses a DLL, not calls.
  Checked with a small capture program: Wine alone, whole prefix, `--winmm`, `--app`, next to the game, uninstalled.
- `install.sh` keeps Wine's own DLL beside reAL's (`dsound.dll.wine`, `winmm.dll.wine`), and it has to be this
  Wine's: a Wine upgrade leaves reAL's DLLs in place (`wineboot -u` on Wine 9 does not touch them), so the copy
  kept the first time was the old Wine's from then on, put back by `--uninstall` and, for winmm, loaded into the
  new Wine. A run that finds reAL's in place (any version's: `dsound.dll` is known by `reAL.ini`) now removes it
  and has Wine put its own back (`wineboot -u` does that for a DLL that is missing) before keeping it;
  `--uninstall` does the same and leaves Wine's. Wine's DLL is moved aside and reAL's put in its place as a new
  file, so a prefix whose system DLLs are links into its Wine does not have reAL written through them, and gets
  its links back. Once reAL's winmm is the system's, every later run looks after it too. A Wine with only a
  placeholder `winmm.dll` there is refused for the whole-prefix install (`dsound.dll` is installed as usual).
- Since 3.2.0 (`tests/test_install.sh`, on a made-up prefix with a stand-in for Wine): `--winmm game.exe` keeps a
  `winmm.dll` the game has of its own (a mod's loader) as `winmm.dll.reAL-backup`, where it was written over; games are
  found from the folder the script is called from, and looked at before anything is touched; an option it does not know
  is an error, where it installed for every program; `--app` takes a path by its name; one game's `realdsound=` no longer
  leaves the others without capture; `--uninstall` takes out only overrides that are `native,builtin`; the ini is
  replaced whole.

### waveOut streams

- `src/waveout.c`: one device ("reAL", also the mapper). Each stream is a looping reAL buffer of a second in the
  game's format, filled every 5 ms by a thread of its own. A stream reAL cannot make opens on the system's winmm,
  and every call on that handle goes there.

#### Compressed formats

- Compressed formats (anything acmFormatSuggest finds a codec to PCM for, when reAL can play that PCM): the codec
  is opened with the stream, and waveOutWrite decodes each buffer into one of PCM that the stream plays in its
  place (freed when the buffer is done or reset). The decoding is done outside the proxy's lock, so a long buffer
  does not hold up the other streams; a buffer is decoded whole, so a whole file written at once is in memory as
  PCM while it plays. A buffer that does not end on a block of the codec's leaves the rest to go before the next
  one (`wc_carry` in wavecore.c, tested natively); a last piece of less than a block is never played. waveOutReset
  resets the codec, as does a write that fails. Positions are in the game's format, by its rates:
  bytes = frames * nAvgBytesPerSec / rate, as the mapper reckons. `waveout=pcm` leaves these streams to the
  system's winmm, as before 1.9.1.
  - `tests/wocomp.c` (under Wine): a rising tone as mu-law and as IMA ADPCM (the test's own encoders), two seconds
    in eight buffers. The same positions at the end as with Wine's mapper (IMA ADPCM: 22014 bytes, 43731 samples);
    recorded, the same tone with the same error (39.0 dB below it for ADPCM, 40.4 for mu-law; Wine's 39.6 and
    40.6). `wocomp.exe split` cuts the ADPCM buffers at odd places: the same sound. A reset half a second in gives
    all the buffers back; a loop of two buffers plays three times (Wine's mapper never finishes it).
  - Only those two formats were run. MP3 and the others take the same path but depend on the system's codecs.
  - The first stream of a process sometimes takes 250 to 500 ms longer when the output device is slow to start
    under Wine (PCM too, and before this change): the device was not playing yet. A sound started the moment the
    device opens loses its first 0.15 to 0.3 s there with Wine's own dsound as well.

#### The stream's timeline

- `src/wavecore.c`, the stream's timeline: an ideal device without latency (its clock I runs with real time while
  the stream plays, buffers laid along it, gaps silent) whose output the mixer plays `delta` later (the mixing period,
  10 ms and the resampler's taps; about 30 ms). A buffer is done, and the position counts, as the ideal device plays
  it. waveOutReset keeps what is between the mixer and I, which the ideal device has played, and the next buffer goes
  in at I: a game that resets and writes its mix again from its own clock (Pajama Sam 2, ten times a second) plays
  on without a gap, where an output with latency drops it at each reset. I keeps to real time until the output's
  clock has drifted a mixing period away, then runs up to 0.05% faster or slower until it is back.
  When the mixer stops for a while (the output opened again, its server held up, the machine asleep) I is set back
  to it: a device does not play then either. Before, I ran on, and everything after was heard that much late (0.85 s
  after a sink suspended for 2 s under Wine, measured against a DirectSound buffer played at the same moment; for
  good after an hour's sleep); now 35 ms as ever. The position waits instead of going back. Stopped is half the
  ring ahead (more than a mixer takes at once: the output's buffer, 500 ms at most), or never less than two mixing
  periods and 25 ms ahead over a quarter of a second in which the mixer moved: a mixer that takes several periods
  at once is back in place after each piece and is left alone.
- The mixer may take more at a time than its period says (an output that fills its whole buffer at once). The
  stream stands pieces of up to three periods and 20 ms (50 ms at a 10 ms period); longer ones ran the mixer past
  what the ring held and past the ideal device, and what it passed was lost, again and again (a mixer taking 60 ms
  at a time: 409 frames in two minutes, and 328 played twice; 120 ms: 989 and 242). The period now follows the
  pieces: a step of the mixer's position between two ticks longer than the period allows for sets the period it takes to
  stand it with a quarter to spare, up to 0.3 of the ring; two minutes of shorter steps bring it down again. The stream is then that much further behind the game
  (75 ms for 120 ms pieces), which no stream fed in such pieces can avoid. After the change nothing is lost or
  played twice (pieces of 35 to 500 ms, two minutes each); what a stream loses is what the mixer passed in the
  first piece of each new length.
- The ring past what is written is kept silent for a quarter of its length: a tick held up (it writes every 5 ms)
  is a gap, where before the mixer ran into what the ring held a second ago and played it again.

#### Loops

- Loops (WHDR_BEGINLOOP / ENDLOOP, dwLoops) are queued a pass at a time as the ideal device nears them, so a loop for
  ever costs nothing; waveOutBreakLoop ends it with the pass being played. A loop of several buffers written while
  another loop plays is taken whole when its turn comes (before 1.8.1 only its first buffer was: it played once,
  the others never, and none of them was done).
  waveOutBreakLoop ends the loop being played, or the next one to come: with two loops queued (the second written
  once all the first's passes were) it took the passes of the one and gave back the buffers of the other, and in a
  loop's last pass, or just after it, it gave a buffer back twice. The pieces carry their loop's number now.

#### Pause, restart and reset

- Pause stops the ideal device at once, and the mixer plays up to there before the stream's buffer is stopped: what
  the position has counted is heard before the pause. (Before, the buffer stopped where the mixer was, and the 30 ms
  between the two came after the restart: recorded under Wine, 2982 frames heard at position 3311; now 3317 at
  3312.) The restart moves what is left along the timeline so the mixer is `delta` behind again, and the sound
  goes on as soon after it as a buffer after its write. A buffer written while paused starts where the device
  stopped. waveOutReset ends a pause as well (the DDK's WODM_RESET: "if playback is paused, the driver should also
  take itself out of the paused state"; before 1.8.1 the stream stayed paused, and a game that resets and writes
  again without a restart heard nothing). (A mixer that takes several periods at once may be past the ideal device at the pause: the device stops
  where its piece ends, so nothing plays twice.)

#### Callbacks

- Callbacks (WOM_OPEN, WOM_DONE, WOM_CLOSE; function, window, thread, event) come from a thread of reAL's, as XP's
  driver sent them, never inside the call (Windows 10 and 11 send WOM_OPEN inside waveOutOpen). waveOutReset and
  waveOutClose return once theirs have run, as Wine's. A callback function is called through a thunk that keeps
  EBX, ESI and EDI and clears the direction flag (Windows 10 and 11's winmm counts on them after a callback).

- A DLL of the game's that closes or resets its stream as the process ends (3.2.0): ExitProcess has ended the
  callback thread by then, and the wait for the last callbacks never did; it ends with that thread.
  `wotest.exe exit`.

#### waveOut tests

- `tests/test_wavecore.c`: buffers back to back, a write to an idle device, reset, pause and restart to the frame
  (also at once, with a write and a reset while paused, and with a mixer taking 60 ms at a time), the mixer stopped
  for a while, a mixer taking 120, 270 and 400 ms at a time, the tick held up, loops (broken, broken with two queued
  and in the last pass, for ever, and one written while another plays), and a game resetting every ~104 ms with the
  mixer's clock up to 600 ppm off: the output goes on sample by sample (a splice at most a frame off, two at 600 ppm).
  The PCM Pajama Sam 2 wrote (winmmtrace) replayed the same way against an ideal device matches it but for a frame at
  some splices.
- `tests/wotest.c` (under Wine, with `winmm.dll` and `dsound.dll` beside it): 11025 Hz 8-bit mono with a callback
  function, 8 buffers played, 30 rounds of a reset and three buffers every 100 ms, pause and restart, close. All 12
  checks pass through reAL (every WOM_DONE and WHDR_DONE, the position held while paused, one WOM_OPEN and one
  WOM_CLOSE, no callback on the caller's thread); on Wine's own winmm two fail (the position moves while paused, a
  callback runs on the caller's thread). Pajama Sam 2 confirmed in the game: no more crackling.

## DirectMusic (reDM) and MIDI

### Playback

**DirectMusic: playback**
- DLS synth (dmsynth port), including wave voices and streaming.
- Segments with sequence, band, tempo, time signature, SysEx and wave tracks.
- MIDI files, and SoundFont banks converted to DLS.

### MIDI through winmm and the GM synth

- MIDI routed through winmm (midiOut, midiStream and MCI), hooked in the system's winmm (also behind reAL's
  `winmm.dll`). The GM synth (`midi=true`) gets a program's instruments,
  in every bank and drum kit, the first time the music asks for that program (program 0 from the start): whatever the
  synth falls back to for a patch it lacks keeps the program number or is program 0, so it plays as with every
  instrument loaded, without a second copy of the collection's samples. With `midirate=auto`, when the output changes
  rate the synth is made again at the new one and takes over the old one's state (`msynth_take_state`: each channel's
  registers, the controllers' values and points to come, the queued events); notes sounding at that moment stop.
- The GM synth takes a bank select (CC0, CC32) only after a GS reset, and until a GM or XG one (XP's knows no XG one), with either `midisynth=`
  (`msynth_set_gsbank`; 3.3.0). That is Windows 11's, measured (`tests/banktest.c`, run13.bat, read by
  `tools/alchemy-kit/banks.py`: all 65 notes heard or silent alike since), and XP's, read in swmidi.sys. A DirectMusic
  port takes them always. Until 3.3.0 only `midisynth=xp` had the rule: `vista` played a song's bank changes without a GS
  reset, and where gm.dls lacks the variation, nothing at all. After a GS reset such a note is silent on Windows 11 too.
- Opened again, the device plays as new, a stream on it too: programs, volumes, pans, bends, kits and a GS reset of the song
  before are gone (`msynth_fresh`, 3.3.0). midiOutReset puts the bend and the expression back and leaves the rest (it sends
  controller 121 too). Both are Windows 11's, measured (`banktest.exe again`, run14.bat), and taken for `midisynth=xp` as well.
  Until 3.3.0 one song's settings went on into the next, which plays wrong where that one doesn't set them itself. Kept
  different: Windows 11 has one handle on the device at a time (MMSYSERR_ALLOCATED), reAL lets several share the synth, and an
  opening beside another handle resets nothing.
- A stream closed from a callback that midiStreamStop or midiOutReset sends gives the other buffers back
  first, then MOM_CLOSE, and lasts until the call it was closed in is done (3.3.0). It was freed under them: the
  other buffers never came back, or the game could crash (`streamtest.exe stopped`).
- Two threads at one MIDI handle (3.3.1; `streamtest.exe threads`). A call finds a handle and
  holds it in one step (`rl_midi_hold`): a song that closed its stream from its own callback just as another thread stopped it
  could have the memory freed under that call, and in 3.3.0 freed a second time. A midiOut handle closed by two threads at
  once was freed twice as well; the second is refused now. And when two threads stop a stream at once, neither returns while
  the other is still in a buffer's MOM_DONE (`back_finish`, 200 ms at most): 3.3.0 let the first one go early.
- The GM synth has no reverb unless `midireverb=true`: Microsoft's GS synth has none (Vista's and later's opens without
  effects, XP's swmidi.sys has none at all). Until 2.2.0 it defaulted to DirectMusic's, on.
- The GM synth has Microsoft's GS synth's voices: 32 and 8 spare (Vista's and later's GS device opens its DLS synth
  without port parameters, which defaults to 32; the constructor makes the 8), or with `midisynth=xp` 48 and 6 spare
  (swmidi.sys). Until 2.2.0 it had 64 and 16.
- The GM synth's buffers resample with sinc whatever `resampler=` says (`dm_host_set_interp`, `rl_buffer_set_interp`):
  `alchemy` is ALchemy's way with DirectSound buffers, and ALchemy never played MIDI; Windows' audio engine converts
  its GS synth's 22050 Hz with a proper filter. `linear` left the images of the music's top octave above 11 kHz
  (Pacmania 2's song in Wine: −27 dB there against −55 with sinc, and Windows 10's −40). DirectMusic's music still
  follows `resampler=`, as ALchemy resampled it. With `midisynth=xp` the kernel is XP's kmixer.sys's at its default
  quality (DefaultSrcQuality 3, "best"), which converts swmidi's 22050 Hz: 60 taps, flat to 10 kHz, −3.3 dB at
  10.5 kHz and −15 at 11.025 kHz there, where reAL's sinc is −3.6 at 10 kHz (`RL_INTERP_SINC_XP`, a Kaiser-windowed
  sinc fitted to kmixer's filter within 0.3 dB, not its table, built only once `midisynth=xp` asks for it). The
  tester heard that 1 to 7 dB at 9 to 11 kHz as "less bright". Vista's and later's audio engine is duller still
  there (Windows 7 and 10: −4 dB at 9 to 10 kHz, −11 at 10 to 10.5), so `vista` keeps reAL's.

- midiStream's callbacks (3.2.0): the stream's thread sends those that fall due together one after the other. A stream
  closed from the first of them had the rest sent after MOM_CLOSE, with what the game had freed; they go out before it now.
  midiStreamStop and midiOutReset return once the callbacks already begun are through (0.2 s at most, the close 2 s;
  since 3.3.1 0.2 s more for those another thread's Stop sends), as a game may free its buffers then. A buffer queued again
  from a MOM_DONE of the close is refused, where it never came back. A stream whose thread cannot be started is not
  opened. `streamtest.exe close`.
- The jump into a hooked function's start goes in whole (3.2.0, `rl_hotpatch`): it was written in two pieces, and a
  thread that called the function in between jumped somewhere else. With `dsound.dll` loaded late, music may be playing.

#### `midisynth=xp` without the limiter

- With `midisynth=xp` and `fixes=false` the `midi=true` music isn't limited: its buffers are mixed in after the output
  limiter (`rl_buffer_set_unlimited`, `postbuf` in `mix()`), and the sum is cut off there at 16 bits' full scale.
  XP's MIDI never went through ALchemy: swmidi's mix saturates at 16 bits, kmixer's resampler overshoots the flattened
  tops, and kmixer cuts its 16-bit output off. The tester's XP takes of Pacmania 2's song (at the synth's digital
  scale, within 0.1 dB of the offline render) sit at full scale for 7,200 to 8,000 samples in 34 s; reAL through the
  limiter did for 130 to 180, 0.4 dB lower. Not limited, reAL's does for 15,700 at XP's level (+0.05 dB): about twice
  XP's, most of it in the song's first three seconds, at the same RMS level. It isn't XP's messages coming a
  fraction of a millisecond apart where reAL's land on one sample: with the drums struck together spread over 0 to 6
  samples, the offline render clips as much (16,400 to 21,000). XP's own takes differ by half as much again from
  second to second.
  Settled for 2.2.4 with takes from an XP virtual machine of our own (5.1.2600.5512, its output recorded at 44.1 kHz
  FLAC): its chain is flat, and every single note, chord and pan of the test files matches reAL's within 0.05 dB.
  What differs is only a drum note struck several times at the same instant (29.mid has 1,695 of them): XP's level
  for such a hit scatters from hit to hit, −7 to +7 dB (standard deviation 1.2 to 2.8 dB per note) about reAL's,
  which sits at XP's average (−0.7 to +0.2 dB). The copies' overlap (see below) is what such a hit sounds as, and
  XP decides it by when each message reaches swmidi in real time; swmidi's and mciseq's code there does what reAL
  does. reAL renders the copies on the same frame every time, so it gives the average and not the scatter; the
  peaks above are that scatter's loud hits. Nothing in the synth changed for it.
  With the fixes the music stays limited, as does `vista`'s (Vista's and later's audio engine has a limiter of its
  own). The limiter holds the rest of the mix 3 ms back; the music isn't.

#### `midisynth=xp` and Microsoft's `gm.dls` (2.3.0)

- `midisynth=xp` takes only Microsoft's `gm.dls` (2.3.0, `dm_gm_dls_path_ms`): XP's synth played no other set, and
  what it sounds as was matched with that one. The file is known by its size and FNV-1a (3,440,660 bytes,
  0xbb87d9a5); `gmdls=` naming a copy of it is used, another file is passed over with a line in the log for the same
  places reDM looks in (the registry's GMFilePath, system32\drivers and the rest), and no SoundFont is looked for.
  Without it the MIDI synth has no instruments. reDM's DirectMusic, and `midisynth=vista`, take `gmdls=` as before.
  reALcfg says so while `midisynth` is `xp`: under the reDM page's settings for every game, and under a game's own
  on the Games page.

#### `midisynth=xp`: where swmidi.sys differs

- `midisynth=xp` (`msynth_set_xp`): the GM synth as Windows XP's (swmidi.sys, 5.1.2600.5512) instead of DirectMusic's
  and Vista's and later's (wdmaud.drv's, the same DLS synth msynth ports), where swmidi's code differs:
  - every voice starts 1200 mB up (StartVoice: `+ 0x4b0` after the velocity term), still limited to 0 dB, and the mix
    is neither halved before the voices nor doubled after (Mix only clears the buffer): XP plays 6 dB louder, and a
    voice tops out 6 dB lower;
  - no minimum attack or release (the volume envelope's start takes the articulation's, scaled by velocity; the DLS
    synth makes both rate/1000 at least): with gm.dls's short attacks a note released at once releases from full and
    rings out, and copies of a note struck together all play, the earlier ones stopped from full (see below how
    long they last);
  - a voice's pitch, volume and filter are taken at the end of each stretch and ramp there from the last, as in the
    DLS synth, but in swmidi's own blocks of 1024 frames (the 0x1000-byte buffers it renders, FUN_0001838a; the voice
    mix is FUN_00019644), and a stretch doesn't end where the voice was stopped, as the DLS synth's does; its Mix
    (FUN_00013054) takes the whole block's events before it mixes any of it. With xp `voice_mix` ends its stretches on
    that grid, and `synth_mix` mixes a block at a time, each with its block's events. So a voice stopped by the same
    note struck again fades out over the block it was struck in, from the block's start to its end: on XP the copies
    of a drum struck together are heard for up to 46 ms (gstest's on XP: 6 to 41 ms over 12 hits), and the hit is 2 to
    4 dB louder; a hi-hat or tambourine still ringing when it's struck again is already fading before the strike
    (Pacmania 2's song, where the tester heard them as cymbals). In real time a block's events have to have come
    before any of it is mixed, so with xp `dm_host_midi` stamps a message a block later (46 ms), past what the sink
    has mixed. XP's MIDI was late too: swmidi places a message about 40 ms past where it has rendered
    (FUN_000125c8's 0x188) and renders 46 ms at a time. It frees its spare voices once a block, as it starts the
    block's events (FUN_00012b6a), and a voice released past −80 dB plays its last stretch to the end, loop and all,
    before it's freed (the DLS synth stops a looped wave at the loop's end then);
  - a note-off releases the newest note-on's voices (swmidi keeps its voices newest first and stops at the first that
    matches; the DLS synth releases the oldest's), and a note struck again stops the note's voices from any region,
    once (unless the region is self non-exclusive), not only each of its regions' own;
  - All Sound Off (CC120, and CC126/127) releases each held voice, sustained or not, where the DLS synth stops every
    voice at once;
  - no reverb or chorus (no effects at all, so `midireverb` doesn't apply), no channel pressure, CC74 or XG mode; a program a
    bank lacks plays bank 0's.
  - Same as Vista's: the velocity table (4000·log10(v/127)), the dB table (4095·10^(i/200)), the pan law, the per-voice
    limit and the gain arithmetic, CC7, CC10 and CC11 applied as they change, sustain, mono mode and the RPNs, the
    release and quick-stop code, key groups. swmidi is a DLS level 1 synth, which matters only with another
    collection (`gmdls=`): no envelope delay or hold, no filter, no vibrato LFO, no region velocity ranges, and a
    velocity-to-attenuation connection read from the file (gm.dls has none: its default is this synth's curve).
  - Measured against gstest on XP (an emulated Pentium II with XP SP3), its notes at XP's own send times, each hit's
    first 300 ms against the held snare's: released at once 0.0 dB (XP 0.0; Vista's way −15.1), released after 20 ms
    0.0 (0.0), four copies struck together +3.9 (+3.8), the same as Microsoft's sequencer sends them +4.9 (+5.6),
    piano held +1.1 (+1.2), piano released at once −5.2 (−5.1), after 20 ms −3.8 (−4.0); the crash, struck again
    200 ms later, about 1 dB louder than XP's. Before the block grid the four copies were +1.4 and +1.3. Pacmania 2's
    29.mid: −8.9 LUFS, XP's −9.0; its bands within 0.3 dB of XP's but 3 to 6 kHz, 1.2 dB up.
  - Not done: the DLS level 1 limits above.

#### Waves reverb

- The Waves reverb.

#### 3.2.0: the synth and SoundFonts

- A wide bend (48 semitones, or 24 at 11025 Hz) at its top on a high note crashed: the voice's step
  (`cents2ratio * base`, 32 bits as in dmsynth) went below 0 and the voice ran backwards out of its wave. gm.dls did it
  at 11025 to 44100 Hz. Such a voice now plays at the highest step there is. With `MS_FIX_STEP` the sums don't wrap at all; without it they wrap as
  dmsynth's, but never below 0. `test_msynth --self` has it.
- A damaged SoundFont whose zones multiply (each preset zone meets every zone of its instrument) kept the conversion busy
  for 13 s, holding the collections' lock; past 4 million pairs it is refused. `test_sf2 --self`.
- The shared reverb of a synth above 67 kHz (InitAudio and CreatePort take up to 96000 Hz) echoed too soon: the delays
  outgrow the lines dsdmo's Waves reverb has and wrap (the first echo 8 ms on at 96000 Hz, not 32). reDM's has longer
  ones there with its fixes on (`wavesrev_new_long`); the SetFX effect stays as dsdmo's. `test_wavesrev --self`.
- An audiopath's send whose target buffer had gone fed whichever buffer took its slot; it plays to nothing now.
- IDirectSoundConnect::AddSource holds the source while it asks for its format (another thread could remove it).
- A wave's channels are copied in typed loops at download: 13 ms a minute of 44.1 kHz stereo to 4, under the engine lock.
- `mix_multi`'s SSE2 loops: a 16-bit wave interpolated four samples at a time (`pmaddwd` on each pair of samples), gains
  in 16 bits, eight at a time. At 22050 Hz, 46 voices of gm.dls on the reverb path take 2.0 ms a second and not 2.6,
  without it 1.8 and not 3.6; the output is the same (`test_msynth --self`, against the scalar loops).
- A port deactivated (`Activate(FALSE)`, a game that lost the focus) went on sounding in 3.2.0:
  [since then](#a-directmusic-port-deactivated-321) it falls silent.

### Notifications and audiopaths

**DirectMusic: notifications and audiopaths**
- Notifications.
- Standard audiopaths: shared stereo + reverb, dynamic 3D, mono and stereo, made as dmime makes them (773211f9): a
  configuration of one port (the default synth, drums on 10, the audiopath feature) and the type's defined buffers,
  built by CreateAudioPath's code below. The shared stereo and reverb are the sink's own first two buffers.
- The performance's state as dmime keeps it (+0x108: not set up, Init's, InitAudio's; CloseDown sets it back,
  AddPort and AssignPChannel(Block) make it Init's): CreateStandardAudioPath is InitAudio's only
  (DMUS_E_AUDIOPATHS_NOT_VALID otherwise, before any argument is looked at), CreateAudioPath and
  Get/SetDefaultAudioPath answer DMUS_E_NOT_INIT when not set up and DMUS_E_AUDIOPATHS_NOT_VALID after Init, and
  AddPort, AssignPChannelBlock and AssignPChannel answer DMUS_E_AUDIOPATHS_IN_USE after InitAudio (reDM did them).
  Without DMUS_AUDIOF_BUFFERS a standard path fails with E_POINTER (dmime makes it with no buffers, which
  CreateAudioPath refuses), and so does InitAudio with a default path, leaving the performance not set up; reDM
  made them with buffers. `tests/comcmp.sh dx7test.exe stdpath` matches.
- InitAudio with no output device fails with DirectSound's DSERR_NODRIVER, as dmime's (reDM answered
  E_OUTOFMEMORY). Not followed: dmime's PlaySegmentEx then answers 88781170, reDM's DMUS_E_NOT_INIT.
- The shared reverb's DMO is one object while anyone holds it, as dsound's buffer gives its effect.
- The 3D path's Doppler and pitch, matching Windows dsound.

### Audiopath configurations

**DirectMusic: audiopath configurations** (`src/music/dmapcfg.c`, `dmcom.c`'s cfg_path, `dmhost.c`)
- The configuration object (CLSID_DirectMusicAudioPathConfig, the 'DMAP' form: descriptor, top-level buffers, port
  configurations with their buffers and PChannel maps, the tool graph) loaded by the loader or IPersistStream, with
  the DSBC buffer descriptions as dsound loads them (effects made at load, 'data' through IPersistStream).
- CreateAudioPath as dmime builds it (77320f10): top-level buffers first, then each port's, shared buffers found
  again by GUID (the standard path's stereo and reverb too), the maps' buffers looked up in the port, the path, the
  other ports and the performance, PChannels from blocks of 16 (drums on 10 honoured, freed with the path) on the
  map's buffers' buses when the port has the audiopath feature.
- The defined buffers (Reverb with Waves, EnvReverb mix-in with I3DL2, 3D dry, mono, stereo) and DSBC ones, playing
  in the sink: effects cloned from the configuration and run as each block is written (no JIT, no Discontinuity, as
  dsound's sink), sends (GUID_DSFX_SEND, its IDirectSoundFXSend object, dsound's fixed-point mixing and millibel
  table) into mix-in buffers, which are written after the buffers that send to them.
- A category or name of 64 characters in the 'DMAP' form is cut to 63, so that it ends (3.2.0).
- GetObjectInPath for configured paths: buffers (dwBuffer across the maps), their effects, mix-ins (PChannel 0 only),
  the primary buffer; ConvertPChannel as dmime (broadcast values pass, others DMUS_E_NOT_FOUND).
- `tests/cfgcmp.sh` runs `tests/cfgtest.c`'s configurations one by one against Microsoft's: all match, the port and
  sink stages included, but for the `pan` lines: on buffers without DSBCAPS_CTRLPAN, Microsoft's GetPan answers
  DSERR_CONTROLUNAVAIL and reAL's DS_OK (as ALchemy, since 1.5.0: volume, pan and frequency need no CTRL flag).

### Port objects

**DirectMusic: port objects** (`src/music/dmport.c`)
- The synth port, as dmusic's DirectX 8 software synth port: IDirectMusicPort, IDirectMusicPortDownload and
  IKsControl. It is what PChannelInfo, the audiopath port stage (DMUS_PATH_PORT, by PChannel as dmime converts it)
  and the configuration's ports return.
- GetCaps (Microsoft Synthesizer, flags 0xe85), GetNumChannelGroups (the groups the performance uses), channel
  priorities (dmsynth's defaults: channel 9 0x8000000f, then 0x8000000e down the others), GetFormat, the KS properties
  (GM/GS/XG, DLS1/DLS2, sample memory, playback rate, volume and effects sets), GetRunningStats, PlayBuffer, Read,
  and the methods Microsoft leaves E_NOTIMPL.
- GetRunningStats is dmsynth's (7748fcd4, 77485a00): average voices, lost notes (preallocation steals and note-ons no
  voice started for), CPU, and the output's peak in dB, published once per second of samples, with dmsynth's MMX peak
  quirk (the first sample of each four is not checked for the minimum). `DMGT_STATS` (dmgt) and `MS_STATS`
  (test_msynth) print them for an offline comparison; they match on both render paths.

#### The sink stage and IDirectSoundConnect

- The sink stage (0x5000): an object with IReferenceClock (the master clock; GetLatencyClock's gives the latency
  clock), IKsControl and dsound's private IDirectSoundSynthSink (6efc7dcc): GetLatencyClock (the sink's own clock),
  SampleToRefTime / RefToSampleTime (the sink's sample clock in dsound's steps: whole 1/10000 s, then ms), GetFormat
  (16-bit mono at the synth's rate, 18 bytes) and Activate.
- And dsound's IDirectSoundConnect ({182ea05a-5de3-4405-8589-f0aadf3b6ac5}, 6efc7dec): the buses numbered as
  dsound's sink numbers them (1, 2, ... as its buffers are made, the reverb buffer's first) and listed newest buffer
  first; GetBusCount, GetBusIDs, GetFunctionalID, GetSoundBufferBusIDs; CreateSoundBuffer, a buffer on new buses
  made stopped (GetCaps: the description's flags and LOCSOFTWARE; always 16-bit at the synth's rate, the
  description's channels only), gone with its buses once the application lets go of it; AddSource (a source at another rate refused with
  E_NOTIMPL, one whose GetFormat fails kept with its failure), RemoveSource, SetMasterClock. GetSoundBuffer looks
  the bus up and then calls the buffer's GetFormat where it means QueryInterface (6efd748c), so it always fails with
  E_INVALIDARG; with the fixes on, reDM's gives the buffer. Not as dsound: an outside source and master clock are
  held but not used (the port's synth plays, on the sink's own time), and CreateSoundBufferFromConfig refuses
  everything (reDM reads buffer configurations in its audiopath configurations; it has no object to take one from).
  `tests/comcmp.sh porttest.exe connect` matches.

#### Downloads and instruments

- IDirectMusicPortDownload for an application's own downloads (Pro Evolution Soccer 6 builds its instruments that
  way): AllocateBuffer and the buffer object, GetDLId from the port's counter (the one its collections use),
  Download straight to the synth, GetBuffer by id, Unload, with dmusic's results (E_POINTER for a buffer too small
  for its header, DMUS_E_UNKNOWNDOWNLOAD for a type there is none of, an instrument without articulation refused,
  Unload of a buffer not downloaded S_OK). It used to be stubbed with E_NOTIMPL, and the game crashed on the buffer
  it never got.
- IDirectMusic's own version (dmusic 77189995): 7, and 8 once asked for IDirectMusic8 (IDirectMusic2 leaves it, so
  dmime's Init asking for IDirectMusic2 changes nothing). It only decides IDirectMusic::Activate's answer and, with
  no default port set, which port GetDefaultPort picks among hardware ones; reDM has its synth only.
- IDirectMusic::Activate activates or deactivates every port that IDirectMusic made (77189c75); it activated none,
  so a DirectX 6 application that activates its ports that way played nothing. A port's Activate answers S_FALSE
  when it was so already. `tests/comcmp.sh dx6test.exe dmversion` (IDirectMusic from CoCreateInstance, as
  IDirectMusic8, from Init as DirectX 6 and 8) matches.
- `tests/comcmp.sh porttest.exe` matches (`COMCMP_DIR=/tmp/real/sp/port`), its `download` and `inst` sections too.
  GetRunningStats' CPU is measured time (milliseconds of synth work in the last second, as dmsynth), so on a busy
  machine reDM's can read 10 or 20 where Microsoft's read 0.
- Instruments one at a time, the DirectX 6/7 way: Collection::GetInstrument hands out an IDirectMusicInstrument
  (GetPatch / SetPatch, any value; the same object while it lives; DMUS_E_INVALIDPATCH for a patch the collection
  lacks), Port::DownloadInstrument downloads it with the engine's DLS code (key ranges included) as an
  IDirectMusicDownloadedInstrument (the same object, counted, for the same instrument and patch without ranges;
  UnloadInstrument S_FALSE until the last, then DMUS_E_NOT_DOWNLOADED_TO_PORT), and Performance::DownloadInstrument
  through the PChannel's port, with its group and channel (porttest `inst`).
- **Compressed waves in a collection** (4.0.0; Gothic 2's are MS ADPCM) are decoded by the system's codecs as they are loaded, as
  dmusic.dll does: up to 3.3.1 the synth refused them, and their instruments were silent. `tests/dlsacm.sh` compares the
  downloads with Microsoft's: 48 such waves and 12 plain ones in six collections, MS ADPCM and IMA ADPCM, some with a format to
  decode to ('wavu'), the same to the byte. A format that would stop a codec (a block of 0, more samples than a block has) is refused
  before it gets to one. They take
  their decoded size in memory: about 15 MB if all of Gothic 2's were loaded.

#### CreatePort, AddPort and music buffers

- IDirectMusic::CreatePort: a synth port of its own each time, as dmusic's (a host of its own: synth and sink, freed
  with the port; it outlives the performance). The parameters as dmusic and its synth settle them: voices 1-1000
  (32), channel groups (the port keeps what was asked, the synth at most 1000; 1 when not given, 2 reported back),
  audio channels 1-2, rate 11025-96000 (22050), reverb only, no sharing; each one brought into range makes it
  S_FALSE, except that dwFeatures given makes it S_OK; dwValidParams comes back with them all; DX7's smaller
  structure works; E_NOINTERFACE for a port GUID that is not the synth's (dx6test `port`).
- AddPort / RemovePort / AssignPChannelBlock / AssignPChannel / PChannelInfo with several ports: Init's performance
  has no port added (AddPort(NULL) adds its own and assigns PChannels 0-15 when there are none); AddPort of a port
  does not assign PChannels; a port not added is E_INVALIDARG; a group beyond the port's channel groups is assigned
  and answered S_FALSE, group 0 accepted; after RemovePort the PChannels stay, to no port, and play nothing. A
  CreatePort'ed port joins the engine's ports (at most 8 per performance, a removed one keeping its place).
- CreateMusicBuffer and IDirectMusicBuffer as dmusic's (dx6test `buffer`): the size rounded up to 8, events in time
  order (after those at the same time; an earlier one moves the start time), DMUS_EVENTHEADER layout, status bytes
  dmusic packs (F0, F4, F5, F7 and running status refused), E_OUTOFMEMORY when full, DMUS_E_BUFFER_EMPTY,
  SetUsedBytes beyond the size DMUS_E_BUFFER_FULL. PlayBuffer plays each event at its time (the start time plus
  its offset, the master clock's time; one already past at once) on its channel group (0: all), and answers
  DMUS_E_SYNTHINACTIVE until Activate(TRUE). Microsoft's sink under Wine never lets its voices go, so dx6test
  `play` compares only what sounds; `DX6TEST_TIMES=1` prints when each note starts.
- The master clock's and the latency clock's AdviseTime / AdvisePeriodic / Unadvise are E_NOTIMPL in Microsoft's
  DLLs too (the master clock: E_POINTER for no cookie); reDM answers the same (dx6test `clock`).
- A CreatePort'ed port with one audio channel has a mono synth (no pan), its one bus written to both sides of the
  host's stereo buffer.

#### The DirectX version of a performance, before Init and after CloseDown

- The DirectX version, as dmime keeps it (+0x370): 6 when the performance is created, 7 after a QueryInterface for
  IDirectMusicPerformance2, 8 after one for IDirectMusicPerformance8, each QueryInterface setting it again (the
  last one asked for wins). Below 8: GetGraph / SetGraph work before Init (DMUS_E_NOT_FOUND for none) and the graph
  set then is Init's; Init keeps the prepare time and bumper length (a DX8 application's go back to 1000 / 50 ms);
  SendPMsg stamps no time on an untimed message (MUSICTIME keeps 0, no time flag is E_INVALIDARG); no
  MUSICALMOSTEND; Stop of everything sends no GM reset (dx7test `6`, `7`, `8`, `qi`, `notify`, `stopall`).
- Every version: Set/GetPrepareTime and Set/GetBumperLength work before Init; Init and InitAudio work again after
  CloseDown (reDM keeps its engine and starts it over), and between CloseDown and that Init every method answers as
  dmime's does with no master clock, ports or audiopaths (DMUS_E_NO_MASTER_CLOCK, DMUS_E_NOT_INIT, E_INVALIDARG,
  DMUS_E_AUDIOPATHS_NOT_VALID: dx7test `closed`); Init's performance has no port until AddPort, so no latency
  (GetLatencyTime is the time now) and nothing played (dx7test `noport`); a QueryInterface for the performance's
  IDirectMusicGraph or IDirectMusicTool no longer keeps a reference that nothing gives back.
- Segment::InitPlay (77311e05): for a segment never asked for IDirectMusicSegment2 or 8 (nor cloned from one), a
  state that never plays, on no segment, holding the performance without a reference: GetSegment and
  GetObjectInPath DMUS_E_NOT_FOUND, GetStartTime -1, SetTrackConfig DMUS_E_TRACK_NOT_FOUND, its StampPMsg the
  performance's; IsPlaying S_FALSE and Stop / StopEx S_OK on it; E_NOTIMPL for any other segment (dx7test
  `initplay`).
- Stop of everything sets every assigned PChannel back on its port, as dmime does (7730a313): the controllers'
  state, All Sound Off, Reset All Controllers 30 ms on, a DX8 application's GM reset on each group's channel 0, and
  nothing sent before 60 ms on. A note held through Stop used to keep sounding (dx7test `stopall`).

### COM methods

**DirectMusic: COM methods**
- GetParam, SetParam and GetParamEx.
- SetTrackConfig, SetPChannelsUsed and SendPMsg.
- GetSegmentState, TimeToRhythm, AdjustTime, ClonePMsg and PChannelInfo.
- Start times as dmime resolves them (7730959f / 7730ae6a): grid, beat and measure, DMUS_SEGF_MARKER (the next play
  marker) and SEGMENTEND, and DMUS_SEGF_ALIGN with the VALID_START flags: the segment comes in partway at its first
  valid start (its marker track), else at the next measure, beat or grid, its start point moved on (GetStartPoint).
  GetResolvedTime takes the same flags. `comptest.exe align` matches.
- Track objects: GetTrack, InsertTrack, RemoveTrack, and track and segment Clone.
- SegmentState::GetObjectInPath.

### Lyrics and segment trigger tracks

**DirectMusic: lyrics and segment trigger tracks** (`src/music/dmseg.c`, `dmtrack.c`, from dmime)
- The lyrics track ('lyrt'): DMUS_LYRIC_PMSGs at each lyric's physical time, chosen by logical time, through the
  state's graph; Clone; a header asking for reference time or a tool's queue fails the load.
- The segment trigger track ('segt'): each event plays its segment (or a style's motif, by name) with its flags on
  the state's audiopath; SetParam passes parameters to every event's segment (ten deep at most); IsParamSupported
  answers S_OK for every type; Clone. A reference that does not load fails the track.
- A track whose Load fails is left out of the segment, which loads with DMUS_S_PARTIALLOAD.
- `tests/comcmp.sh trktest.exe lyrics` and `trigger` (`cases.py tracks`) match.

### Parameter control track

**DirectMusic: parameter control track** (`src/music/dmseg.c`, `dmtrack.c`, from dmime 77310eae)
- Load ('prmt': 'prol' objects with 'proh', 'prpl' parameters with 'prph' and 'prcc' curves; a time format other
  than music or reference time fails it, a parameter without curves is left out); both lists kept newest first,
  as dmime keeps them. Clone keeps the curves from the first one not over before the start.
- InitPlay asks the state's path for each object's IMediaParams (GetObjectInPath) and sets its time format;
  an object that refuses it (dsdmo's effects take reference time only) gets nothing.
- Play sends each curve starting in the range as one AddEnvelope segment (music time converted to reference
  time for that format). On a seek, loop, start or flush it starts again from the first curve at or after the
  position; what is left of the curve before is sent linear from its current value, whatever its shape, or as a
  jump to its end once over (not on a loop). DMUS_S_END once no curves are left.
- EndPlay flushes, for each parameter that was sent curves, what ended before the last one's start; dmime counts
  the parameters from 0 again for each object, so only the first object's states are looked at (kept).
  GetParam/SetParam/IsParamSupported: unsupported.
- `FXPROBE_LOG=probe.txt tests/comcmp.sh trktest.exe param` (`cases.py paramctl`) matches: the envelopes dmime
  gives the probe effect (tests/fxprobe.c now has IMediaParams) for plays from the start, from a start point in a
  curve, with a loop, and of a clone. dmime spins forever on a clone shorter than its loop points; the test
  avoids that.
- reAL's standard effects (`src/dsfx.c`, `src/fx.c`) have IMediaParams and IMediaParamInfo as dsdmo's CParams:
  AddEnvelope, FlushEnvelope, SetParam (which turns the newest segment into a jump), GetParam (the newest
  segment's end value), reference time only; Process works in 3 ms quanta and follows the envelopes to each
  quantum's time stamp; Clone copies the envelopes. The sink gives its buffers' effects the reference time of
  each piece it mixes. `tools/dsfx/cmp.sh` with `DMO_ENV`, `DMO_SETPARAM`, `DMO_FLUSH`, `DMO_T0` and `DMO_INFO`
  compares envelopes, curves and parameter descriptions with dsdmo.dll: all match.
- Found on the way: CloseDown now shuts down every segment state and frees every queued message, and a state
  lets its audiopath go when it leaves the performance, as dmime does (an application keeping a state no longer
  keeps the audiopath's buffers and effects); a race in PlaySegment could leave a second state object holding
  the audiopath.

### The loader and containers

**DirectMusic: the loader and containers** (`src/music/dmldr.c`, from dmloader's CLoader and CContainer)
- The loader keeps a list of classes, each with its entries (a descriptor, the object once loaded, the garbage
  collection links). GetObject finds an entry by object GUID, memory, stream, full path, name and category, name,
  file name, then the object itself (a full path is never matched against a relative file name, as in dmloader),
  creates the object by class, loads it with IPersistStream::Load from a stream that hands out the loader
  (IDirectMusicGetLoader), and merges what the object says of itself into the entry, then tells the object.
  SetObject, SetSearchDirectory, ScanDirectory (no cache file), CacheObject, ReleaseObject, ReleaseObjectByUnknown,
  ClearCache, EnableCache, EnumObject, CollectGarbage, LoadObjectFromFile, and the private IDirectMusicLoader8P
  (dynamic references, the streams' references) as dmloader has them; the default GM collection is set up at
  creation. File streams read on demand (no Stat, a short read fails), so a large gm.dls or SoundFont is opened
  through the process-wide collection cache.
- Every object loads from the stream it is given, and its references go through the stream's loader: bands'
  collections, wave, style, chord map and segment trigger tracks, styles' chord maps. Collections are now objects
  of their own (CLSID_DirectMusicCollection with IPersistStream). Segments, collections, bands and styles have
  Get/Set/ParseDescriptor as their DLLs do (segments parse 'DMSG'/'AASE' forms, waves and MIDI files).
- The container (CLSID_DirectMusicContainer): Load of a 'DMCN' form gives the loader each item (embedded or a
  reference) with SetObject, then loads them unless DMUS_CONTAINER_NOLOADS; EnumObject with aliases;
  Get/Set/ParseDescriptor; when it goes it releases its items from the loader (dmloader never keeps the KEEP
  flag, so every item is released). A segment's embedded container is loaded through the loader while the
  segment loads and let go of afterwards (dmime 77313c61).
- A let-go-of entry stays in its class while it has a place to load from or a name (dmloader's 0xc14 mask).
- An object that fails to load after content that refers back to it (a script of a language there is no engine for, with a
  segment whose script track calls it) was freed while the content's entry still listed it, and the next ClearCache or
  the loader's last Release read it. dmloader does the same (77384ad1). reAL takes the entry out of every such list first
  (`entry_forget`; `scrtest <dir> cycle`, run by `tests/dsreg.sh`).
- With the fixes (REDM_NOFIXES turns them off): GetObject and SetObject give the application its stream back in the
  descriptor when its Clone fails, where dmloader leaves what Clone wrote, mostly NULL; a container's ParseDescriptor
  ends a name or category of 64 characters. GetObject's answer to such a Clone is dmloader's E_OUTOFMEMORY.

#### Locks

- Locks (reAL's own rules, as reDM has one performance lock where dmime has several):
  - The loader calls nothing with its lock held except the Load in GetObject, as dmloader does. Releases and
    Zombies of objects it lets go of wait until its lock is let go. GetDescriptor in ReleaseObject and the
    dynamic-reference methods is asked before the lock is taken.
  - Nothing calls the loader, or waits for a thread that may, while holding a performance's lock:
    - track and segment Loads parse without it and take it only to put the new data in place, or to sort a
      shared style again;
    - a script's first Init runs with it let go;
    - COM objects the engine releases under it (script track scripts, messages' tools, graphs and user objects,
      effects' IMediaParams, audiopaths) are released once this thread's outermost hold ends
      (`dm_host_release_later`).
  - A script's Zombie takes the script's lock, so it waits for a routine running on another thread.
  - A script's Init asks again under the script's lock whether it was done: a script track starting and the game's own
    Init at once did it twice, and the performance was never let go of.
  - A segment state's GetObjectInPath holds the state's audiopath while it asks it: a segment ending just then let it go
    on the transport thread.
- A track loaded again while it plays: the states playing it end their state on the old data and start a new
  one on the new data, which seeks to where they are (dmime's tracks re-seek when their validate count changes).
  Before, the old data was freed under them.
- Collections are reference counted (dls_addref / dls_release). Holders are the COM object, each band
  instrument and each port download (a port's per-collection state is keyed on a serial, not the address).
  Collections loaded from a stream are freed with their last holder; files stay in the process-wide cache.
- `tests/comcmp.sh trktest.exe container` and `loader` (`cases.py container` and `tracks`) match: partial loads,
  descriptors and flags of every item, lookups by GUID, name, alias and file, NOLOADS, embedded containers,
  ReleaseObject of a container from the cache, ScanDirectory, SetObject, a disabled cache, EnumObject of all types.

### Scripts, stages 1 and 2 (AudioVBScript)

**DirectMusic: scripts, stages 1 and 2** (the whole AudioVBScript interpreter came with stage 1) (`src/music/dmscript.c`, `src/music/dmavs.c`, from dmscript.dll)
- The script object (CLSID_DirectMusicScript): IPersistStream::Load of a 'DMSC' form ('schd' flags, descriptor
  chunks up to 'scve', the embedded container loaded through the stream's loader, 'scla', 'scsr'); Init, CallRoutine,
  Set/GetVariableVariant/Number/Object, EnumRoutine/EnumVariable, Get/Set/ParseDescriptor (ParseDescriptor writes
  the script's own descriptor first, as dmscript's does), IDirectMusicObjectP's Zombie, and IDispatch for other
  scripts (routines, variables and "Load"). Error information (DMUS_SCRIPT_ERRORINFO) is filled as dmscript does
  it: the "file»line»description" split, 1-based line and column, the script's file name when the error names none,
  only as much as the caller's dwSize holds. A syntax error lets Load succeed and makes Init fail with it.
- The language comes from the registry as in dmscript (HKCR\<language> with a DMScript key; OLEScript engines
  are stage 4); AudioVBScript is reDM's own engine and works without the registry entry. An unknown language
  fails Load with DMUS_E_SCRIPT_LANGUAGE_INCOMPATIBLE, a file without source with DMUS_E_SCRIPT_INVALID_FILE.
- AudioVBScript (dmavs.c, CAudioVBScriptEngine): the lexer, the parser with its 26 messages, the shunting-yard
  expression compiler and the executor over a stack of VARIANTs: Dim, Sub, Set, Call, If/ElseIf/Else, integer
  arithmetic (wrapping), comparisons as -1/0, bitwise And/Or/Not, Is on objects, implicit routine variables,
  dotted property chains and method calls, the runtime messages, and dmscript's own variant conversions and copies
  (no arrays or references; Let/Set checking). Quirks kept: "sub_x" lexes as Sub; an If condition's own error is
  replaced by the If's type mismatch; a VT_I2 or VT_R8 set from the application is kept as is (and is then not a
  number to the script).
- The "DirectMusic" item: the constants (IsSecondary ... NoCutoff), the performance's methods, the content by
  alias. The content (the container's objects) are proxies loaded with the script (schd 1), downloaded at Init
  (schd 1+2), or on the script's "x.Load" through the loader's dynamic references; a nested script is Init'ed.
- The performance's IDispatch (CAutDirectMusicPerformance, aggregated, made on first QueryInterface):
  SetMasterTempo/GetMasterTempo, SetMasterVolume (a CC7 curve message to every channel, the volume table of
  dmscript) / GetMasterVolume, SetMasterGrooveLevel/Get, SetMasterTranspose (a transpose message)/Get, Trace (a
  script lyric message) and Rand, with the argument checks and "An error occurred in a call to X". The segment's
  IDispatch has only Load so far (Play and the rest are stage 3).
- Found on the way: the performance's global parameters are now dmime's list (any GUID, its size fixed by the
  first set; E_INVALIDARG when not set), InitAudio sets automatic download off as dmime does, and
  GUID_PerfMasterTempo now changes the tempo map (it was ignored).
- `tests/comcmp.sh scrtest.exe <dir> lang` (884 lines: 55 syntax cases, a 70-routine script, the variable calls,
  a script driving another, the messages the performance methods send, global parameters) and `files`
  (`cases.py script`: content loaded in each way, a missing item, errors with the file name) match, except a
  VBScript file (stage 4).
- dmscript loses a syntax error inside a call's arguments in an expression (its error code is overwritten) and
  then crashes running the routine. reDM loses it too: the script loads unless a later error is reported, and the
  routine fails with E_FAIL when it reaches that call (before 2.4.0 it ran the script's first call in its place).
  GetVariableObject of a variable holding Nothing crashes in dmscript; reDM returns E_POINTER.
- Script source by reference (a DMRF list in place of 'scsr'; not supported until 2.2.0): dmscript takes a reference
  with a class of GUID_NULL and neither an object GUID nor a name (anything else is DMUS_E_SCRIPT_INVALID_FILE),
  has the loader make its source loader for it (CLSID_DirectMusicScriptSourceCodeLoader, uncached), which reads the
  file as ANSI text from where the stream stands to its end, and takes the text from that (00409359, 0040f145,
  0040f4d4). reDM has that object too (`rm_script_source_create`). `tests/comcmp.sh scrtest.exe <dir> ref`
  (`cases.py scriptref`: a reference that loads and runs, ones with a name, a GUID and a class, a missing file and
  no file name) matches.
  (`files` matched in full once stage 4 brought VBScript.)

### Scripts, stage 3 (automation objects)

**DirectMusic: scripts, stage 3** (`src/music/dmscript.c`: dmscript's CAutDirectMusic* classes)
- IDispatch on the segment (Load, Play, Stop, DownloadSoundData, UnloadSoundData, Recompose), the segment state
  (IsPlaying, Stop), the audiopath (SetVolume, GetVolume) and the audiopath configuration (Load, Create), each an
  aggregated object made on the first QueryInterface, with dmscript's method tables (argument types, optional
  arguments and their interfaces) and its translation of the script flags into segment flags (AtMeasure ->
  DMUS_SEGF_MEASURE, AlignToBar -> ALIGN|VALID_START_BEAT|MEASURE, NoCutoff -> NOINVALIDATE, AtImmediate clears
  DEFAULT ...), composition commands and composition flags (PlayFill/Intro/Break/End/EndAndIntro go through the
  composer's AutoTransition, as does Stop PlayEnd). Play on an audiopath of another performance remembers it so
  Stop stops it there; a segment state's Stop goes to the performance it plays on. The methods act on the running
  script's performance and composer.
- Found on the way: PlaySegmentEx with DMUS_SEGF_AUTOTRANSITION and a template composes the transition (the
  template's Compose from the segment playing then) and plays it, then the segment from its end, as dmime 7730d51c
  does (the transition template was ignored). A segment state the application meets without having played it (a
  composed transition's, through GetSegmentState) now has a segment object for GetSegment.
- dmscript's parser keeps going after an error inside a call's arguments within an expression (its error code is
  overwritten when the call is pushed) and reports the last error it met, or none; reDM does the same now, and runs
  such a script's call as nothing instead of crashing.
- `tests/comcmp.sh scrtest.exe <dir> auto` (`cases.py scriptauto`: a script with two segments and an audiopath
  configuration in its container) matches: every method, the flag combinations, auto-transitions, an audiopath's
  volume curves, the errors. Its playing checks are made only after immediate plays and stops, as reAL's clock
  runs fast with the null ALSA device.

### Scripts, stage 4 (VBScript, JScript, the script track)

**DirectMusic: scripts, stage 4** (`src/music/dmscript.c`, `dmseg.c`, `dmtrack.c`, `dmcom.c`)
- VBScript, JScript and any other Active Scripting language a script names: dmscript's host (the site,
  IObjectSafety, the "DirectMusic" item added with its members global, the script's errors through
  OnScriptError, the latest kept), run on one thread of its own that has COM initialized, as dmscript does,
  with each call made from there (BSTRs and IID_NULL for those engines).
- The script track (CLSID_DirectMusicScriptTrack): 'scrt' / 'scrl' / 'scre' events ('scrh' header, the script
  by reference through the stream's loader, 'scrn' the routine; any of them missing fails with
  DMUS_E_INVALID_SCRIPTTRACK, a missing script with the loader's error), sorted by logical time. InitPlay Inits
  each script on the performance; Play sends each event in [start, end) as a DMUS_PMSGT_USER message to the
  track's tool (the event's flags giving TOOL_IMMEDIATE / QUEUE / ATTIME, a copy of the event as its user object;
  none on a flush), and the tool's ProcessPMsg calls the routine with the event's time as what the script plays
  starts from. SetParam of 1cc7e0bf-981c-4b9f-be17-d572fc5fa933 (the only parameter it knows) makes script errors
  messages of type 15000 (the DMUS_SCRIPT_ERRORINFO after the header, stamped by the state's graph). Clone takes
  any range and leaves that setting out. A script whose engine is not started yet is Init'ed with the performance
  let go, as its code may call it.
- dmscript crashes sending a routine's runtime error (0040416a takes the performance from the host's reference
  count); reDM sends it with the script's performance.
- `tests/comcmp.sh scrtest.exe <dir> ole` (VBScript and JScript, 152 lines) and `track` (`cases.py scripttrack`:
  AudioVBScript and VBScript scripts on a track, every event flag, a clone, an Init error as a message, the load
  errors) match; `files` now matches with its VBScript file.

### Track objects on their own

**DirectMusic: track objects on their own** (`src/music/dmseg.c`, `dmtrack.c`, `dmcom.c`)
- CoCreateInstance of every track class reDM has (sequence, tempo, time signature, SysEx, band, wave, chord,
  command, style, motif, pattern, mute, chord map, signpost, marker, lyrics, segment trigger, parameter control)
  gives the track with no items, as each class's constructor leaves it (the style and motif tracks seed the
  application thread's rand(), as dmstyle's constructors do).
- IPersistStream::Load reads the track's own chunk ('seqt', LIST 'lyrt', RIFF 'DMPT', ...) and resolves its
  references through the stream's loader (IDirectMusicGetLoader). Without one, the segment trigger track fails
  before reading (E_NOINTERFACE), the style and chord map tracks after reading (E_NOINTERFACE), the band track with
  0x88781150, and the wave track at its first item's reference, as their DLLs do.
- InitPlay / Play / PlayEx / EndPlay on a state and performance of the application's choosing: the engine keeps the
  track's state as a segment state would, with every group bit and on the application thread's rand(). The chord
  map, signpost, mute and marker tracks hand out no state and leave the state pointer as it was (Play and EndPlay
  take no notice of it); a style or pattern track without a style fails with E_POINTER, a motif track without a
  motif with E_FAIL; the wave track fails with DMUS_E_NOT_INIT when an item's wave is not downloaded to its port
  (and, as dmime's, keeps the track: its state is never ended).
- The state Segment::InitPlay gives works for that too (it used to be E_NOTIMPL): its tracks play on an engine state
  with no segment, no audiopath and no graph, so their messages are stamped by the performance and a track asking
  the state for its segment finds none (the sequence track's time signature cache then keeps its default), as on
  dmime's. `tests/comcmp.sh dx7test.exe trackplay <files>` plays every track of segment files that way (each in
  turn, the messages reaching the performance's graph from that track compared): bells1, fe_hard_04 and 24 of
  `tools/sty`'s files (styles, patterns, chord maps and signposts, lyrics, triggers, parameter control, scripts,
  markers, mute, waves) match.
- Found on the way:
  - dmime's lyrics, segment trigger, parameter control and script tracks answer IPersist (only the band track did);
  - a wave track's download answers what its last part's did (S_FALSE when its waves were downloaded already),
    and so does Segment::Download: it was S_OK;
  - a DirectX 7 synth port, what CreatePort makes without DMUS_PORTPARAMS8 and the audiopath feature, and the
    port Init's AddPort(NULL) adds, takes no waves (DownloadWave and AllocVoice E_NOTIMPL, as dmusic's 7718c7fe,
    so a wave track's InitPlay fails with DMUS_E_NOT_INIT); reDM played them.
- A segment made with CoCreateInstance has a length of 1 and no tracks, and plays (it used to refuse).
- Found on the way: the performance's time signature when no track gives one is the newest one in its time
  signature list (dmime 77304559), not 4/4 from time 0, so a segment without a time signature track aligns
  secondary segments to the beat of the one before it.
- `tests/comcmp.sh trktest.exe standalone lyr.sgt basic.sgt bells1.sgt pctl.sgt c1.sgt params.sgt aprim.sgt
  wavemute.sgt` matches: every class made empty (interfaces, class ID, supported parameters, GetParam, Clone,
  direct play), and every track of those files loaded with and without a loader, played in a new segment and
  directly. Two differences are left: a pattern track playing alone in a segment (no chord track) and a motif
  triggered by a segment trigger track the application plays directly call rand() for some notes in a different
  order than dmstyle does, so a note or two lands a few ticks off.

### Tool graphs and application tools

**DirectMusic: tool graphs and application tools**
- The graph object (CLSID_DirectMusicGraph, `src/music/dmgraph.c`, from dmime's CGraph): InsertTool, GetTool,
  RemoveTool (a removed tool stays referenced until the graph goes), StampPMsg, the descriptor, IPersistStream::Load
  of a 'DMTG' form, and the private Clone (IDirectMusicTool8 tools are cloned, others shared).
- Graphs on the performance (Get/SetGraph), segments (Get/SetGraph, shared by Clone, loaded from a segment file's
  'DMTG' form), segment states (a clone of the segment's, made at play) and audiopaths.
- The performance, segment states and audiopaths answer QueryInterface for IDirectMusicGraph, and their StampPMsg
  chains the graphs: state graph → audiopath graph (virtual PChannels) → performance graph → output tool. The
  performance also answers IDirectMusicTool (the output tool).
- GetObjectInPath stages 0x1200/0x1300 (segment graph and tools), 0x2200/0x2300 (audiopath) and 0x3200/0x3300
  (performance), with the graphs made on demand where Microsoft makes them.
- A segment file's 'DMTG' form with working tools: `build/testtool.dll` (tests/testtool.c) is a tool class of its
  own, which tooltest registers while it runs when the DLL is next to it; tools/sty's `tgraph.sgt` (cases.py
  toolgraph) has two of them, one loading from a chunk on PChannel 0, one from a LIST form on every PChannel.
  `COMCMP_DIR=/tmp/real/sty tests/comcmp.sh tooltest.exe 'Z:\tmp\real\sty'` (testtool.dll and tgraph.sgt there)
  matches: each tool made, given the stream at its chunk's header and Init'ed in the file's order, GetTool, the
  clones a segment state's graph makes (IDirectMusicTool8), and every message each one processed while the segment
  played.
- Application tools in the message pipeline: ProcessPMsg with DMUS_S_REQUEUE / DMUS_S_FREE / S_OK, the delivery
  types (immediate, queue, at time), Flush on invalidation, DMUS_PMSGT_DIRTY at a segment's start, end and abort, and
  DMUS_PCHANNEL_BROADCAST_SEGMENT.

#### CloseDown, then Init again

- CloseDown and Init or InitAudio again, as dmime's (77308c70, 77303d4d, 7730f05e). reDM keeps its engine across
  the two and kept its state with it. CloseDown now lets go of what dmime's does: the tempo map and time
  signatures, the notification types and event, the global parameters, every PChannel and port (the resets Stop
  queued sent to them first), also when called a second time. The transport does nothing while closed. Init starts
  over: music time from 0, the master tempo 1, the master volume 0 (set before Init or while closed it is kept to
  read and not applied), automatic download off. What is set while closed
  (global parameters, notification types, the event) is kept until the next CloseDown, as dmime keeps it. An
  audiopath made before the CloseDown is no longer the performance's: SetDefaultAudioPath refuses it
  (E_INVALIDARG) and PlaySegmentEx on it answers DMUS_E_AUDIOPATH_NOPORT.
- PlaySegment's answers (7730d57b ff.): DMUS_E_AUDIOPATH_NOPORT once the performance has had a port and none is left
  (RemovePort of the last), DMUS_E_NO_AUDIOPATH after InitAudio with no path given and no default one, and the
  port's answer again when no audiopath is left at all.
- `tests/comcmp.sh dx7test.exe reopen` (each of Init and InitAudio followed by each, what is set before and while
  closed, a created port, an audiopath and a state from before, CloseDown called by a tool, CloseDown twice)
  matches, 352 lines; tooltest's messages after a second InitAudio are those of the first.
- The transport's first pass is made before Init returns, not left to its thread: a tempo message or
  master tempo within a few milliseconds of Init could be handled before that thread first ran, and was cut out of
  the tempo map again (the map is cut from where the transport has prepared to). Seen in dx7test reopen, one run
  in nine; none in 14 since.
- After CloseDown and Init or InitAudio again, a message a tool sends on (DMUS_S_REQUEUE) goes on: reDM kept
  freeing it, as during CloseDown, so nothing past the first tool was heard. `tests/comcmp.sh tooltest.exe` plays
  through two tools after a second InitAudio.

- 3.2.0: a PlaySegment under way while another thread closes the performance down (between its checks and the play, or
  while a script track's Init has let the engine lock go) answers DMUS_E_NO_MASTER_CLOCK. The state used to stay in the
  closed performance, and played by itself after the next Init. `tests/test_perf.c --self`.

#### The order of messages to tools

- The tools get their messages from one thread at a time, in the order they were taken: the transport and the
  realtime thread both hand them over with the lock let go, and under load two messages sent one after the other
  could arrive swapped (seen in `scrtest track`, 3 runs of 30; dmime's never, in 60). What stays, in dmime too: a
  message due at its time and one prepared for a second later come to the two threads together, and either may be
  first (3 of dmime's 60 runs, 2 of reDM's); the test's events no longer fall that way.
- How it fits together: an engine message the application sees gets an application view (`dm_pmsg.ext`, a
  DMUS_PMSG with a private header). The view and the engine message are synced at every hand-over (pm_to_com /
  pm_from_com in dmcom.c). The engine calls back into the COM layer through `dm_toolops`. Messages for application
  tools wait in a queue that the host threads drain after each pass, with the engine lock released around each
  ProcessPMsg call, as Microsoft calls tools without its locks.

### Styles

**DirectMusic: styles** (`src/music/dmstyload.c`, `dmstyplay.c`, `dmcomsty.c`, from dmstyle)
- Style files ('DMST'): parts, patterns, motifs, bands, markers, DirectX 7 parts. IDirectMusicStyle8 (bands,
  motifs, patterns, time signature, tempo, embellishment lengths) and IDirectMusicBand (CreateSegment, Download,
  Unload) through the loader.
- The style track: Microsoft's pattern chooser (groove and embellishment commands, rhythm, destination groove),
  variation choice in every mode, markers and chord alignment, the chord mapping (play modes, inversions, subchords),
  ranges, curves, chase, and measure-and-beat notifications. It supports several styles, time signature changes,
  loops, transitions, stops, and control and secondary segments. dmstyle's private GUID_StyleTimeSig (for its
  composer: a segment, then a time signature) is checked as dmstyle checks it; past the checks dmstyle's pattern
  chooser reads through a NULL performance and crashes, and reDM returns E_POINTER there instead.
- The motif track: IDirectMusicStyle::GetMotif segments, with beat and marker alignment and the motif's band.
- The pattern track ('DMPT'): load, play (no inversions), and Clone by measures. IDirectMusicPatternTrack:
  CreateSegment, SetVariation (the audition, also through a part's variation lock) and SetPatternByName;
  GUID_Variations while playing and dmstyle's private 689821f4 (the track's style) and 09f25101.
- The mute track on style, sequence and wave tracks. Band objects as track parameters (GUID_IDirectMusicBand,
  GUID_BandParam).
- rand() is the one Microsoft's code uses. The style and motif tracks reseed it from time() when they are made or
  cloned; the pattern track never does. It plays the same as Microsoft's when time() is fixed (`DMGT_TIME`).
- `tools/sty/cases.py` writes the cases. `tools/sty/cap.sh <case>` compares dmgt with test_perf; every case matches
  event for event. `tests/comcmp.sh styletest.exe` gives 927 lines and `stylecom.exe` gives 189, all identical.
- Chord changes reach notes already queued (77309f00): DMUS_NOTEF_REGENERATE notes are played on in the new chord
  when it makes another note, NOINVALIDATE_INSCALE / _INCHORD notes are cut when they no longer fit; a note waiting
  to start is shortened to the chord, a sounding one ended through its tool (`cap.sh regen 20000` matches).
- A style or pattern track loaded again keeps what the application set in it: the measure and beat notification, the time
  signature's switch, the seed and the audition. dmstyle's Loads (7741313c, 77414f43) change only the styles or the
  pattern of the same track info; reDM's began a new one, and the notifications stopped. `test_perf --self`.
- SetPatternByName lets go of the pattern it replaces: a state holds the one it plays. They had all been kept until the
  track went, one for each call.
- Not read: Interactive Music Architecture's styles ('AASY', dmstyle 7740ca94) and bands ('AABN').
- Open: dmstyle's 09f25101 writes a part's variations to the address its PChannel makes (reDM doesn't).

### Chord maps and the composer

**DirectMusic: chord maps and the composer** (`src/music/dmcompose.c`, `dmcomcmp.c`, `dmtheory.c`, from dmcompos)
- Chord map files ('DMPR'): the chord palette, the chord graph (entries and their connections) and the
  signposts with their cadences. IDirectMusicChordMap (GetScale) and the chord map, signpost and chord map
  tracks, with their parameters, Clone and Save.
- IDirectMusicComposer8: ComposeSegmentFromTemplate(Ex) (with and without activity), ComposeSegmentFromShape,
  ComposeTemplateFromShape(Ex), ChangeChordMap (DMUS_CHORDMAPF_VERSION8 or the old transposition),
  ComposeTransition and AutoTransition (embellishments, the transition's band, tempo, marker track and valid
  starts). The path search, signpost choice, cadences, beat spreading and measure alignment follow Microsoft's,
  rand() call for rand() call.
- IDirectMusicSegment::Compose (the signpost track's Compose), with from and to segments (each track's Join;
  time signature and marker tracks are not IDirectMusicTrack8, so joins with them fail as on Microsoft's).
- Recomposing while playing: the signpost track recomposes at the start (DMUS_TRACKCONFIG_PLAY_COMPOSE) or on a
  loop (DMUS_TRACKCONFIG_LOOP_COMPOSE) and sends GUID_NOTIFICATION_RECOMPOSE. The transport thread's rand() is
  seeded from time() when it starts, as Microsoft's is, so these compose the same chords.
- On a chord map with cycles, the path the search found is read back along its marks, which can lead round a
  cycle for ever: Microsoft hangs, adding chords until memory runs out. reDM follows the path as found when that
  happens (`c10.sgt`), with REDM_NOFIXES too, since Microsoft gives no result to match there.
- Microsoft's flaws fixed (off with REDM_NOFIXES):
  - ChangeChordMap drops the chord track's chord names, failing or not; reDM keeps them.
- MIDIToMusic with a key of 245 or more (a chord not filled in) could go round for ever: the walk over the octaves is in
  bytes (77307ddb), and past 255 it starts again below the note. dmime's does too; reDM's ends after a full round, with
  no result of Microsoft's to match. Every call that did return gives what it gave.
- ChangeChordMap took time with the square of the chords (20,000: 1.2 s with the engine locked, now 8 ms).
- Not emulated: a missing "from" chord in ComposeTransition leaves stack contents in Microsoft's buffer; reDM
  uses the default chord there (which is what the stack held in every test).
- `python3 tools/sty/cases.py <dir> compose2` writes the chord maps, styles and templates. `tests/comcmp.sh
  comptest.exe` with the templates (c1..c9, t1..t6) and the modes shape, change, trans, join, recomp, align and pattrack (`cases.py` align, pattrack), and
  `cmapcom.exe` and `theorytest.exe`, all match.

### The segment object (2.2.0 audit)

**DirectMusic: the segment object against dmime, 2.2.0's audit** (`tests/segtest.c`, each mode through
`tests/comcmp.sh`: set 30 lines, clone 11, load 97, desc 22, all as Microsoft's)
- SetLength fails with DMUS_E_OUT_OF_RANGE at or below the start point and below the loop's end (77311636).
  SetLoopPoints takes a start equal to its end (773127da: only a start below 0, an end past the length and a start
  past the end fail).
- Clone gives the clone the segment's descriptor as it is (77313b58), loaded or not; Compose's clone too.
- GetAudioPathConfig: E_POINTER for no pointer, and the pointer is left alone when there is no configuration.
- Load (77314212) empties the segment first (77312fe5: tracks and graph), so after a Load that fails it has
  neither, and a graph set with SetGraph doesn't outlast a Load. The header (length, repeats, start, loop,
  resolution) is only written from a 'segh': without one it stays what it was (1 tick for a new segment), and a
  Load that fails after it keeps what it read.
  - Fewer than 4 bytes: DMUS_E_CANNOTREAD. A RIFF form of a kind it doesn't know: S_OK, empty, marked loaded.
  - A track header naming neither a chunk nor a list (also one too short to say): DMUS_E_INVALID_TRACK_HDR.
  - A track of a class that can't be made is left out, with DMUS_S_PARTIALLOAD (reDM kept an empty track and
    answered S_OK). One reDM has no player for but Windows can make (dmcompos's melody formulation track, an
    application's own) is still kept, empty.
  - A MIDI file sets only the length: the rest of the header stays what it was.
- ParseDescriptor (773136a4): a dwSize of 0 is filled in and one too small is E_INVALIDARG with the flags left
  alone; data it doesn't know is E_FAIL with no flags.
- The descriptor's category chunk is 'catg' (every class's descriptor read 'cat ', so none had a category).
- dmime's GetDescriptor copies the name, category and file name whatever the flags say, so a new object shows
  what its memory held before; not emulated.
- Not ported: 'AASE' sections and 'LPTs' templates (Interactive Music Architecture files), which dmime hands to
  converter objects of its own.

### Playing and stopping (2.2.0 audit)

**DirectMusic: playing and stopping against dmime, 2.2.0's audit** (`tests/playtest.c`, each mode through
`tests/comcmp.sh`: before, past, reps, queue, stopdef, pathstop and pathfrom all as Microsoft's)
- A primary segment queued (`DMUS_SEGF_QUEUE`) when the one before is all prepared but not yet over starts where
  that one ends (7730cabe: with no primary playing, the last one finished counts). reDM started it at once, over
  the old one's tail: a game queuing its next piece on the "almost end" notification had the two overlap.
- Stop and StopEx with `DMUS_SEGF_DEFAULT` stop at the segment's default resolution, or the state's segment's
  (7730e143); reDM stopped at once. dmscript's Stop asks for that by default.
- StopEx takes the low 32 bits of its time as a music time, with DMUS_SEGF_REFTIME too (77304b26 pushes that half and
  the flags to Stop, 7730e080, which has no test of the flag): so does reDM.
- StopEx on an audiopath stops the states on it that can be stopped and answers E_INVALIDARG when there was none
  (77304bfb); PlaySegmentEx with an audiopath as pFrom stops them too (it had no effect).
- The segment state's GetRepeats is the state's own count (773159da: the segment's when it was made, limited so
  the end stays in range), not what the segment has now.
- An automatic transition is composed from where the segment before is at that time, start point and loops
  counted (7730d842: the state's offset, not its start time).
- A start time in the past is DMUS_E_TIME_PAST (7730d35b; reDM answered 0x88781212), an audiopath that isn't
  active DMUS_E_AUDIOPATH_INACTIVE (7730d8b8; DMUS_E_NOT_INIT).
- Before Init: what needs the clock answers DMUS_E_NO_MASTER_CLOCK (GetTime, GetLatencyTime, GetQueueTime, the two
  conversions, PlaySegment(Ex), Invalidate, IsPlaying before it looks at its pointers), Stop S_OK;
  SetNotificationHandle, AddNotificationType and RemoveNotificationType work and are kept for Init (77305bf6,
  7730a5d3). reDM answered DMUS_E_NOT_INIT to all and lost the handle.

### Tracks in clock time and the rest of the 2.2.0 audit

**DirectMusic: tracks in clock time and the rest of 2.2.0's audit** (`tests/clocktest.c` with `cases.py
clocktracks`, `tests/playtest.c` usepath, params and stopmsg with `cases.py segpath`, all as Microsoft's)
- Tracks playing in clock time (`DMUS_TRACKCONFIG_PLAY_CLOCKTIME`, or every track of a segment with
  `DMUS_SEGIOF_CLOCKTIME`): besides the wave track, the tempo, sequence, sysex, lyrics, segment trigger and
  parameter control tracks play so now (only wave tracks did). As dmime's (tempo 7731c75c, sequence 7731a6cd,
  sysex 7731b8e7, 77324096 for the other three) they divide the times by 10000 and play as ever on what are then
  milliseconds, their items' times taken as milliseconds too; each message is stamped in reference time, held to
  it (`DMUS_PMSGF_REFTIME | DMUS_PMSGF_LOCKTOREFTIME`), at its milliseconds times 10000 (dmime's 32-bit multiply,
  so past 214 s it wraps) after the clock-time offset; notes and curves have no measure, beat or grid; the mute
  track is asked at the music time of it (7731e283); a trigger's segment plays at a reference time; a parameter
  control curve's time is made music time for an object that wants that (7732214e). An application's PlayEx with
  `DMUS_TRACKF_CLOCK` on these tracks does the same (it stamped music time).
- The segment state's GetParam asks a track set to play in clock time in clock time (77315bc6: any with an
  IDirectMusicTrack8, so the style, band and composer tracks too), its next time made ticks from the segment's
  start as dmime makes it.
- The time signature and marker tracks have no clock time (no IDirectMusicTrack8), as dmime's.
- Track answers: AddNotificationType / RemoveNotificationType E_NOTIMPL from the tempo, sequence, sysex, wave,
  lyrics, segment trigger and parameter control tracks (77307918; S_FALSE before); GetParam with no pointer is
  E_POINTER from the tempo, time signature, marker and wave tracks before they look at the GUID; GetParamEx and
  SetParamEx E_NOTIMPL from the sequence and sysex tracks, the next time untouched.
- The mute track's answers are asked for again after a seek, a loop, a flush or a control segment's start
  (7731e1e1, from the sequence and wave tracks); reDM kept them, so a mute or remap that came later was missed for
  a PChannel asked about before. A segment trigger track doesn't start its segments again in a span played again
  after a flush (773102cc).
- A segment's audiopath configuration ('DMAP' in its file) is loaded (77312b28; its failure is the Load's), handed
  out by GetAudioPathConfig and kept by a clone (Compose's too, with the graph); `DMUS_SEGF_USE_AUDIOPATH` plays
  such a segment on a path made from it, active, which the state keeps (7730d66f; reDM ignored the flag), and a
  segment without one as if the flag weren't there; a path that can't be made fails the play with
  DMUS_E_NO_AUDIOPATH.
- InitAudio's DMUS_AUDIOPARAMS (7730f26a, 7730f5f5): the features (dwFlags, or all, unless the parameters give
  them), voices, rate (held to 11025..96000 Hz) and synth class taken, and with fInitNow what was used written back
  once it has worked, S_FALSE when something asked for wasn't (reDM wrote back the rate and voices only, and
  always).
- An application's DMUS_PMSGT_STOP for a segment or a state stops it (7730e8db); a message with the PChannel
  DMUS_PCHANNEL_KILL_ME is freed by SendPMsg (77304ee3: reDM looked at the type).
- A flush keeps a segment's abort notifications (7730463b). A state stopped or replaced flushes its parameter
  control tracks' envelopes from then on (77315936, 773222ee); they went on moving the effect's parameters.
- A PChannel block starts with dmime's controller values (7730a7d9: volume -415, reverb -87, chorus and the mod
  wheel -127 for the mergers' bases, where reDM had 0 until the first full stop), AssignPChannelBlock on a block
  there already starts it afresh, and AssignPChannel resets the PChannel's transposition (7730b064).
- An RMID file's own collection (77314430): a 'DLS ' form in it, RIFF or LIST, before or after the MIDI data,
  becomes a collection the segment connects to (GUID_ConnectToDLSCollection, group 0xffffffff), so its instruments
  are downloaded from it (reDM skipped the chunk); with two, the last. One that can't be read fails the Load with
  DMUS_E_DESCEND_CHUNK_FAIL, the MIDI data loaded before it kept. An RMID with no MIDI file in its 'data' loads
  empty, S_OK (reDM failed it). `tests/rmidtest.c`, beside bells.dls in a prefix with no gm.dls.
- A PChannel block made by assigning one PChannel of it (7730b0b7 -> 7730a7d9): the other fifteen are on port 0
  (the port added first), group 0 (all its groups), each its own channel, and play there, as the output doesn't ask
  whether one was assigned; PChannelInfo gives them so. reDM dropped them. (dx6test port.)
- A segment's zombie state (IDirectMusicObjectP::Zombie, 77313061, from the loader's garbage collection): its
  tracks, audiopath configuration and graph let go, and from then every method but InitPlay, Save and GetSizeMax
  answers DMUS_S_GARBAGE_COLLECTED (SetTrackConfig after its GUID tests). reDM had it for scripts only.
  (segtest zombie: the loader's call made directly.)
- The performance outside the usual order (edgetest init, ports, ptrs):
  - Init and InitAudio (7730f140, 7730f6d1): bad pointers E_POINTER and a window handle that isn't a window
    E_HANDLE, both before DMUS_E_ALREADY_INITED; an IDirectSound ** to NULL is fine.
  - AddPort, AssignPChannel or AssignPChannelBlock before Init (an unknown port: E_INVALIDARG; AddPort
    DMUS_E_NOT_INIT) mark the performance, so a later Init or InitAudio is DMUS_E_ALREADY_INITED (+0x108); CloseDown
    clears it.
  - RemovePort with no Init is E_INVALIDARG, not DMUS_E_NOT_INIT (7730641f); PChannelInfo is DMUS_E_NOT_INIT while
    +0x108 is clear, and E_INVALIDARG for a PChannel there isn't, as before Init once AddPort or an assign has set it
    (7730677a); AssignPChannelBlock past block 0x0ffffffd is E_INVALIDARG.
  - AddPort has no limit of eight ports (77305f17): reAL holds 32.
  - GetTime, GetPrepareTime and GetBumperLength test their pointers (E_POINTER) first; ClonePMsg tests both.
- SendPMsg (77304e7e) reads a message as its type whatever its dwSize (reAL takes what is past its end as 0) and
  takes an application's DMUS_PMSGT_WAVE, freed when it comes due (77307763); reDM refused both with
  E_INVALIDARG. (edgetest sendpmsg.)
- PlaySegmentEx on another performance's audiopath is E_INVALIDARG (7730d58a). (edgetest otherpath.)
- A segment state the performance has let go of (77316457: its segment, performance and graph released) answers
  StampPMsg with DMUS_E_NOT_INIT and GetObjectInPath for the segment, performance and performance graph stages with
  DMUS_E_NOT_FOUND (77316019, 773163ca). (edgetest retired.)
- 2.3.0: a flush drops a wave as dmime does (77309981): one not started yet goes, `DMUS_WAVEF_NOINVALIDATE` or not,
  and one sounding is cut at the flush unless it can't be invalidated (tooltest flushes, "flush waves"); the sysex
  track answers DMUS_S_END when its message can't be allocated (7731b7a1); a WAV file loaded as a segment has no
  descriptor of its own on either path (neither Load nor the loader copies the wave's GUID, name or version into
  the segment's, as Microsoft's don't; ParseDescriptor still reads them) (segtest load, "a WAV file"); and the
  stop-all PChannel reset flushes the ports a second time after its messages (7730a376). The Download S_FALSE noted
  here before doesn't happen: every test segment downloads as with Microsoft's, gm.dls there or not (a test program
  that never loaded dsound.dll had been answered by Wine's own dmime).

### Loops, repeats and clock-time segments (found with mutated files, 1.6.2 to 2.2.0)

#### Loops with no end, and very short ones

- What the native runs found were loops with no end, all the original's code on values no real file has, ended
  under DM_FIX_GUARDS: a loop end past the length with no repeats, and a state already past its end (a start
  point beyond the length), which held the transport's target for ever; a curve whose step is 0 in its 16 bits,
  sent again at the same time for ever; style patterns with a signature of no beats, which the pattern filter
  brought back for ever; a pattern start billions of ticks from the time played, whose part offsets wrapped
  before arriving; and a start point millions of bars in, walked pattern by pattern (stopped after 65536).
- A loop of a tick or a few, repeated (1.8.1; it had been left as only a great deal of work): every pass starts
  its notes, bands and chords again and each chord goes through every note still sounding, so the work grows
  with the square of the passes. A 1-tick loop took 21 s to play 3 s of music (2 ticks 1.6 s, 4 ticks 0.3 s, 24
  ticks nothing to speak of). Under DM_FIX_GUARDS a loop shorter than a 128th note (24 ticks) is not repeated.
  A segment with a length in clock time (a wave file's) is left alone: a short sound looped is a thing games do.

- 3.2.0:
  - The measure and beat notifications of a segment within a beat of 2^31 ticks (a file's start point) had no end: the
    next beat's time wrapped. Each round queued a message, with the engine lock held, until memory ran out. They stop at
    the last beat there is, with the fixes or without (time signature and style tracks). The file fuzzer had not asked for
    notifications; it does now.
  - `DMUS_SEGF_MARKER` against an endless loop with no play marker inside walked every repeat with the lock held (0.03 s
    for a loop of a 4/4 measure, 1.9 s for 24 ticks). The passes that are alike are left out; the time found is the same.
  - `tests/test_perf.c --self` checks both.

#### Wave files with repeats

- A wave file played with repeats (`SetRepeats`; 7 Wonders of the Ancient World loops its music so) played once,
  until 2.2.0: the transport's repeat step moved the state back to the loop's start in music time only. dmime's
  (77316e4e, 77316eb4, 77316f0e) also keeps where the loop starts, where it ends and where the pass began in
  clock time, and on each repeat moves the state's clock-time offset, position and end on by what the pass took; a
  wave track is played in clock time, so without it the second pass was past the wave's end. `tests/waveloop.c`
  plays a 0.5 s wave with 0, 2 and endless repeats, and 3 with `SetLoopPoints`, and prints the segment's
  notifications: the same as Microsoft's (`comcmp.sh`), with the fixes and without.

#### Segments in clock time

- A segment in clock time (`DMUS_SEGIOF_CLOCKTIME` in its header: its length, loop and start are 100 ns times, as
  DirectMusic Producer saves a wave segment set to clock time) with repeats ended as it started, until 2.2.0.
  dmime plays such a state with a transport of its own (773164ce, from 77316a4d), which keeps the position, the
  loop (`rtloopstart` to `rtloopend`) and the length in clock time, and checks the loop in clock time when the
  state is made (77315437, with repeats: no loop end means the length, a loop past the length lengthens it, the
  repeats are limited, and a start at or past the loop's end has no loop). Both are ported (`ss_play_clock`,
  `ss_create`). With the fixes a loop shorter than 1 ms isn't repeated: the transport goes round once for every
  pass, so a file with a loop of 100 ns would keep it busy for good (dmime's too).
  `tests/waveloop.c clock` writes such a segment with a wave track and compares its notifications with
  Microsoft's: no repeats, 2, 2 with a loop from 100 to 300 ms (loops at 300 and 500 ms, the end at 900) and an
  endless loop all match, and the wave sounds through each pass as with Microsoft's. (Clock-time mode for the
  tempo, sequence, sysex, lyrics, segment trigger and parameter control tracks was added later in 2.2.0; see above.)
- A segment with a length in clock time (a WAV loaded as a segment, or a file whose header has one) played by its `SetLength`, `SetStartPoint` and `SetLoopPoints`, until 2.2.0. dmime makes such a state's length,
  start and loop from the segment's clock-time ones when the state is made (773153e0, through 77312e8c: by the
  segment's own tempo track, 120 without one), so what those three set doesn't count: a WAV given a length of 768
  ticks and a loop from 192 to 384 loops whole on Microsoft's (loops at 500 and 1000 ms, the end at 1500, where
  reDM had 300, 400 and 800), and one given a start point half way in starts at its beginning. Ported
  (`seg_r2m`, `ss_create`), with the state's start point in clock time made from its ticks again (77315521,
  through 77312ddc: `seg_m2r`), and the start of 773155db (`ss_end`: the length in ticks by the performance's tempo
  at the state's start, before the end time is worked out; with the fixes a loop whose end that brings to its
  start or below isn't repeated, as in `ss_play`). `tests/waveloop.c 2 part`, `0 start` and `2 start`
  match Microsoft's, with the fixes and without.

#### Queued and replaced states

- The transport took a playing state's clock time again from its ticks on every pass (7730c8e4 does that only
  for a state still waiting for its start). Nothing for a state in music time; one in clock time keeps its
  position in 100 ns, and lost up to half a tick of it at every loop.
- A secondary segment queued after a state (`PlaySegmentEx` with `DMUS_SEGF_SECONDARY | DMUS_SEGF_QUEUE` and the
  state as pFrom) starts at that state's end (7730d6f8: the start time is 773155db's for it, and
  `DMUS_SEGF_REFTIME` is dropped; the flags are looked at after the segment's default resolution is put in for
  `DMUS_SEGF_DEFAULT` and after a clock-time segment's musical flags are taken off, and an automatic transition
  is composed for the time that gives). reDM started it at the time given and stopped the state there, until
  2.2.0. `tests/waveloop.c 0 after` and `1 after`: as Microsoft's (the wave again at 500 ms, or at 1000 after a
  repeat).
- `PlaySegmentEx` with the segment itself as pFrom stopped the state it had just made along with the ones
  before, so nothing played, until 2.2.0: dmime keeps the new state out of that stop (7730d925). `tests/waveloop.c
  0 self`: as Microsoft's (the first stopped at 200 ms, the second playing from there to its end).
- A state's first-start step (7730c76e) is done once, as dmime's is (its own flag at 7730c777); reDM's ran again
  when a queued state reached its start, or one put back before its start by an invalidation did, with the tempo
  map rebuilt and the end time worked out a second time.
- The check for a performance left without an audiopath let `DMUS_SEGF_DEFAULT` (0x4000) through where dmime's
  looks at `DMUS_SEGF_USE_AUDIOPATH` (0x4000000, 7730d66f).
- With the fixes on, every segment of the test set plays the same as under 1.6.1 (321 runs compared).
#### A crash at exit

- `dm_perf_free` used to destroy the playing segment states before freeing queued messages that still named them
  (a notification's state), which crashed notiftest at exit. It now frees the messages first.

## Toolchain, audits and releases

### The toolchain: llvm-mingw (after 2.2.0)

**The toolchain: llvm-mingw** (after 2.2.0): releases are built with
[llvm-mingw](https://github.com/mstorsjo/llvm-mingw) 20261202 (clang 23.1.7), its msvcrt build, in place of zig cc
(Zig 0.17.1, clang 22.1.8). `build.sh` takes it from `$LLVM_MINGW` (put in PATH) or PATH, before a MinGW gcc and
then zig, and tells zig by its command (`zig cc`, `ziglang cc`), not by "zig" anywhere in a path.
- Not its UCRT build: that one imports `powf`, `exp2f`, `sin` and others from the system's UCRT, so the sound would
  depend on the Windows (or Wine) running it, and Wine 9.0's 32-bit UCRT has `exp2` wrong (2^-0.9966 as 0.500001,
  not 0.50118, so test_mixcore's `rl_db100_to_gain(-600)` failed) and no `powf`. Zig's builds link their math into
  the DLL; the msvcrt build does too (mingw-w64's), and imports only `acos`, `log10`, `sinh` and `tan` from
  msvcrt.dll. printf is mingw-w64's (`__USE_MINGW_ANSI_STDIO`, on by default from C99 on msvcrt), so `%lld` and the
  exponents print as with the UCRT.
- What mingw-w64's libuuid lacks that zig's had: DirectSound's interface IDs (the tracer links `-ldxguid`), and
  the KS format GUIDs (in libksguid; `ksmedia.h` only declares them): surround, alprobe and dsfuzz define their
  own, as fxtest does.
- dx7test's trackplay no longer calls `srand(1)` before each segment: against the UCRT it reseeded nothing either
  side draws from, but against msvcrt.dll it reseeded the application thread's rand() that dmstyle uses (which
  reDM keeps on its own), so Microsoft's style output changed from comstyle.sgt on and the run no longer matched.
- Checked against 2.2.0's zig build: the unit tests built for Windows (each source with its release flags) give the
  same output but for test_virt's -141.0 dB from ALchemy (zig: -141.1); the offline renders of 29.mid (Vista and
  XP), bells1.sgt and fe_hard_04.sgt are byte for byte the same; the DirectSound and DirectMusic suites give the
  same results; the resources are the same. The DLLs still need Windows Vista (SubsystemVersion 6.0).
- LTO was tried and left out: the same output, no faster in bench_mix, and dsound.dll 10% larger.

### 2.2.1 gone through in full

**2.2.1 gone through in full** (every source checked, with clang's static analyzer and native fuzzing under
AddressSanitizer of the loaders, effects and synth).  No crash an ordinary file or a well-behaved game reaches; what
it found are races, out-of-memory paths, malformed files and bad application calls.  What only a crash or a read
of memory that isn't the object's changes is changed unconditionally; anything else a game could see is behind
`fixes` (reDM: DM_FIX_GUARDS, the composer's `fixes`).

#### 2.2.1: reDM's performance

- reDM's performance:
  - a segment trigger track's state holds its audiopath (a track the application plays itself outlived the path:
    a use after free in Play);
  - segments, style parts and patterns are counted atomically (a segment trigger track's load lets segments go
    without the engine lock, a style's last release runs without it, while the transport counts the same objects);
  - a script track re-Loaded runs its scripts' Init again on Segment::InitPlay's bare state too (the test for a
    state that ended was "has tracks", which the bare one never has);
  - a band track out of memory lets go of the band instead of writing through NULL;
  - a curve's division of INT32_MIN by -1 (a file's duration of 0xffffffff) no longer faults;
  - the notification-type list is freed with the performance; `flush_queue` no longer asks every port's latency
    clock for a value it never used; the measure base of DM_FIX_MEASURE_NUMBER is worked out only when that fix is on.

#### 2.2.1: styles and the composer

- Styles and the composer:
  - the signpost track loader stopped reading at the chunk's end only for the first record (records larger than
    12 bytes read past it from the second on);
  - a chord-map chord table out of memory freed a block realloc had already moved;
  - a mute track with a record size of 2 GB or more allocated until memory ran out: refused as a bad chunk;
  - style markers are appended at a kept tail (a style with thousands of markers took 8 to 45 seconds to load;
    the same lists);
  - the motif's parts are sorted again under the resort lock (the segment trigger track's parse reaches it without
    the engine lock);
  - with fixes: the chord path search is no deeper than 4096 chords (a stack overflow on a long Compose), the
    measure alignment gives up after a million tries (exponential in the chords off a measure line), and 0x8000
    measures (0x7fff and a loopable shape's one more) no longer hang the signpost placement.

#### 2.2.1: the COM layer, loader and scripts

- The COM layer, loader and scripts:
  - a script loading all its content with a file missing read the freed proxy;
  - the loader's last two references going on two threads at once (the application's and a stream's) could free
    it twice: the application's references now hold one of the streams' count;
  - SendPMsg and the stamps read an application message only as far as its block (a message whose dwSize was
    raised after AllocPMsg had a SysEx read up to dwSize past it); the performance graph's StampPMsg checks the
    whole header;
  - ComposeSegmentFromShape calls the style through its own interface (another of its interfaces called a slot
    past that vtable);
  - an ACM codec's output size near 4 GB, and a script source stream positioned past its end or 4 GB long,
    wrapped a buffer's size;
  - a collection loaded from a file keeps the descriptor's name, GUID and version unless the file has them;
  - the script tool reads its track's error setting under the lock; the automation objects are made once when
    two threads ask at once (one leaked).

#### 2.2.1: the synth and DLS

- The synth and DLS:
  - a looped wave whose step passed the loop end by more than one loop read past the wave (a note far above its
    unity, a short loop, a pitch envelope's ramp): the position goes back as many loops as it passed;
  - a raw wave buffer named by several wave articulations is formatted once (the ninth wrote past its block, a
    16-bit one halved each time), and an instrument's region no longer links to one not formatted yet (its length is in bytes);
  - an instrument's region list that loops back is refused (a region a pass until memory ran out); StopVoice of
    0xffffffff, every note voice's id, does nothing; gm.dls next to a long path no longer overruns the buffer;
    the DLS and MIDI-file converters' reallocs are checked;
  - `mix_multi` mixes a batch's samples once, then each bus in one pass (the gains hold over a batch), built for
    each format and filter: 40-48 % fewer instructions in the synth, the same output.

#### 2.2.1: DirectSound, the mixer and the effects

- DirectSound, the mixer and the effects:
  - a user's reAL_hrtf.bin is checked as a SOFA file is (rate 8-384 kHz, finite elevations rising ring by ring,
    finite coefficients; a NaN elevation made every filter NaN);
  - CMSS-3D's upmixer reads the output rate once (the render thread sets it unlocked on a reopen);
  - the log is checked again under its lock (a line written as rl_log_shutdown closed it); REAL_INI / REAL_LOG of
    MAX_PATH or more are ignored; module paths cut at MAX_PATH are terminated (Windows XP leaves them unterminated);
  - the EAX 4 AGC compressor's look-ahead is clamped to its line on devices above 480 kHz (it read outside it);
  - the dsdmo effects' truncations use cvttss2si itself (a float sample far past full scale was an undefined cast);
    an effect whose lines couldn't be allocated stays untyped, and Clone reports it; with fixes, Gargle's 16-bit
    product no longer wraps above about 65 kHz (DSFX_FIX_GARGLE_WRAP);
  - the 16/32-bit output rounding truncates with cvttsd2si instead of calling floor() per sample (the same for every
    float, checked over all of them).

#### 2.2.1: winmm, the MIDI hook and the tools

- winmm, the MIDI hook and the tools:
  - hot-patched functions get their trampoline before the jump goes live (another thread could call the hook with
    the original's pointer still NULL);
  - a MIDI stream with more than 64 callbacks due at once lost the rest, MOM_DONE included (a game waiting for its
    buffer for ever): the stream thread hands them out and comes back;
  - a long stream event with MEVT_F_CALLBACK is sent (the flag is in the type's byte);
  - the waveOut and stream threads start only once their events exist (a NULL event made a spinning thread);
  - midiOutGetDevCaps takes a reDM handle as Windows takes any, reports the synth's voices (32, 48 for
    midisynth=xp) instead of 64, and midiOutGetVolume on reDM's device id reads back what SetVolume set;
  - the tracer and dmtrace build their paths within their buffers; the tracer's KS dump stops at the buffer it
    passed; dmtrace's module cache is locked.

#### 2.2.1: tidy-ups, and what was left as it is

- Tidy-ups: misplaced and stale comments (dmperf.h, spatial.h), duplicate declarations (dmi.h), named HRESULTs for
  literals, dead stores, unused variables.
- Left as they are, with reasons: CMSS-3D's two biquad chains in SSE lanes (no measurable gain, and -ffast-math lets
  the scalar code round differently); `-ffp-contract=off` for every exact source (the generated code changes,
  though i686 has no FMA); a multichannel 3D buffer in DS3DMODE_DISABLE with EAX gets no HF damping in
  `mix_inner_mc` (whether ALchemy filters it is unknown; it does, and so does reAL since 3.2.2); a script's engine freed while another script is calling
  into it (garbage collection or a reload during a cross-script call); MCI_WAIT on Wine's mciseq opening the MIDI
  mapper at the hook's depth.

### After 2.2.3: the sanitizers' gaps

**After 2.2.3: the sanitizers' gaps.** The DirectMusic suite on the UBSan DLL (`UBSAN=1 ./build.sh`), and three new
native fuzzers in `tests/san.sh`: `fuzz_eax4` (the EAX 4 effects at every device rate up to 768 kHz), `fuzz_dsfx` (the
DirectSound effects in every format, rate 100 Hz-200 kHz, with envelopes) and `fuzz_hrtf` (mutated reAL_hrtf.bin
files, loaded at every output rate, looked up and rendered).  An ASan DLL doesn't run under Wine 9.0: ASan's fixed
32-bit shadow range ([0x2fff0000, 0x3fffffff]) is already mapped in a Wine process.
- Unchanged on x86, undefined in C: the COM layer's and the loader's RIFF parsers read sizes and ids with `riff_u32`
  instead of DWORD casts at unaligned offsets; a DMUS_TEMPO_PARAM is copied in and out by memcpy (an application's
  may be only 4-byte aligned); `_ftol`'s out-of-range (and NaN) result is the x87's integer indefinite, written out.
- I3DL2 at rates too low for its delay lines (up to about 200 Hz, about 670 Hz at the odd qualities): XP's code
  makes a line of length 0 and its wrap-around loops never end. With fixes the data passes through unchanged there
  (DSFX_FIX_I3DL2_RING); everywhere XP returns, the output is the same.

#### I3DL2's NaNs, settled in 2.3.0

- Left open at 2.2.4, settled in 2.3.0 against XP's own dsdmo.dll (`tools/dsfx/cmp.sh` with `DMDIR` on it): both
  are XP's.
  - Quality 1 or 3 set through IMediaParams::SetParam (index 12): XP's output is inf/NaN too. SetParam only stores
    the quality, and the kernels read it as they go; SetQuality (6ca5aa90) is that SetParam followed by
    GetAllParameters and SetAllParameters, which work out the coefficients for it. Changed from an even quality to an
    odd one by SetParam alone, the odd quality's own code runs at once on coefficients worked out for an even one (NaN
    after an Init at an even quality, wrong values after a SetAllParameters at one), and its output grows into NaN
    unless a SetAllParameters (SetQuality, SetPreset) comes first. From odd to odd, or to an even quality, it runs as
    it should. With fixes the change from even to odd goes on as SetQuality does (`DSFX_FIX_I3DL2_SETQUALITY`): its
    output is then SetQuality's, bit for bit, and nothing else changes (3000 random runs of qualities, presets,
    parameters and discontinuities: none left with NaN; the only runs that differ from the fixes off are those with
    such a change). On that broken path XP's first blocks also depend on what its heap held, so reAL's differ there
    from XP's (2.2.4 the same).
  - The NaNs at about 100-200 Hz: the HF filter's coefficient (6ca5a1a0) takes `fsqrt` of a value that is 0 when the
    HF reference is a multiple of the rate the reverb runs at, and rounding can take it below 0. At 100 Hz (200-201
    at half rate) that happens with the default reference of 5000 Hz, and at ordinary rates with references such as
    11025 at 22050 Hz (half rate, XP's own default state) and room HF at -1000 or -9500: XP's dsdmo fills the output
    with NaN the same. With fixes the root of such a value is 0 (`DSFX_FIX_I3DL2_HFROOT`, a hook on that one
    instruction: `tools/i3dl2/asm2c.py` emits `hf_sqrt`); every other setting is unchanged, as only these gave NaN.
  - dmgt runs the effect on the program's main thread, which Wine starts at 64-bit precision (0x37f), where
    DirectSound's mixer thread is at 53 (0x27f, as `x87_enter`): at 100-201 Hz XP's dsdmo gave silence there, and
    reAL's translation gives the same at 0x37f. Comparisons of the edge cases have to keep that in mind.

#### The vocal morpher, HRTF coefficients and the file fuzzer

- The EAX 4 vocal morpher's formant filters (Chamberlin state variable filters, stable while 0 < F and
  F² + 2FQ < 4): below 44.1 kHz a high formant tuned up can pass that bound, and the output overflowed to inf/NaN.
  With the fixes (since 2.4.0 only with them: ALchemy's arithmetic otherwise), only such a filter is changed: F is held 0.1 inside the bound (the LFO's mix of two phonemes then stays inside
  it), and a formant at or above the sample rate gets F = 0, where F tends there. At 44.1 kHz and up every phoneme
  at every tuning keeps 0.7026 or more, so nothing changes there.
- reAL_hrtf.bin: coefficients of 2^20 or more are zeroed as non-finite ones are (they overflowed to inf in the
  lookup and the resampling).
- `tools/fuzz/native.py` (styles, chord maps and other dependencies, then segments; about 244,000 runs) found one
  loop with no end, the original's: a tempo track playing in clock time with a next time millions of milliseconds
  on, which dmime's 32-bit multiply by 10000 wraps to a time behind the current one, and the tempo scan goes round
  between them. It ends under DM_FIX_GUARDS.

### 2.4.0: the whole code gone through again

**2.4.0: the whole code gone through again** (every line of `src/`, `src/music/` and `winmm/`, in eight parts, each
finding checked against the code and, for reDM, against Microsoft's dmime, dmloader, dmusic and dmstyle; native tests
under AddressSanitizer for what could be shown). As at 2.2.1: what only a crash, a hang or a read of memory that
isn't the object's changes is changed unconditionally; what a game could see is behind `fixes`.

#### 2.4.0: what `fixes=false` gives

- **What `fixes=false` gives, made whole.** Fixes that were always on are now behind the switch, so that with it
  off reAL is ALchemy's or Microsoft's, bugs included:
  - ALchemy's EAX 4 effects (`eax4dsp_fixes`, the units' `alchemy_bug`): the ring modulator (left processed twice,
    right dry: [not in a slot](#eax-as-it-is-heard-322), since 3.2.2), the frequency shifter (shifting twice as far), the AGC compressor's look-ahead after off and on,
    the pitch shifter (grains backwards), the vocal morpher's reset (phoneme A's first formant zeroed) and its
    stability margin above;
  - ALchemy's reverb (`eax_fixes`, now defined in `alrv_params.c` so the reverb sees it): the late taps' pan slots
    (SR on slot 2, FR on slot 3; `tests/test_alrv` sets `eax_fixes = 0` to compare); EAX 3 air absorption set back
    to 0 (stored, not flagged); ALLPARAMETERS on a newly loaded effect (the properties left zero, as ALchemy, not
    the effect's defaults); the flanger's default delay (0.0002 s, ALchemy's, against the SDK's 0.002 s);
  - reDM's synth and collections (`MS_FIX_DEFAULT_ARTIC`, `dls_set_fixes`): an instrument with a region and no
    articulation is refused with DMUS_E_NOARTICULATION as dmsynth refuses it (with the fixes it gets the default
    articulation, as before); a wave whose data runs to the end of the DLS form fails as dmusic fails it
    (7718b784, checking the chunk's end against the RIFF range: DMUS_E_INVALIDOFFSET), and with it every instrument
    using it. SoundFonts converted by `sf2dls.c` end with an INFO list so that theirs don't.
  - With the fixes off, the vocal morpher and the equalizer can give NaN below 44.1 kHz: ALchemy's arithmetic at
    rates ALchemy never ran at. ALLPARAMETERS' zeroed effect was converted whole (its dirty mask set) with the fixes
    off; ALchemy's sounds as a new reverb ([3.2.2](#alchemy-on-four-speakers-and-more-and-its-treble-filter-322)).

#### 2.4.0: memory and crashes

- **Memory and crashes (unconditional):**
  - SOFA files (`src/sofa/hdf/dataobject.c`): a chunked dataset of 2^32 bytes passed the size check and got a
    zero-byte block in the 32-bit DLL (`size_t`), which the chunk reader then wrote past (the native 64-bit fuzzing
    could not see it); the limit is now the contiguous layout's, 256 MB. A variable named twice no longer leaks.
  - reDM's synth: a DLS2 filter Q past 22.5 dB indexed past the filter tables (the row is now worked out from the
    clamped Q; SoundFont Q is clamped to the same 22.5 dB, where it was 96); a voice's position a step short of
    2^31 (a wave of 2^19 samples, stepped more than once per sample) wrapped negative past the end test and read
    before the wave (the test is now on the difference); a streaming buffer's third pass in one call wrote past
    the output.
  - The MIDI hook: an MCI open with MCI_OPEN_ELEMENT_ID read the element's number as a string with `midi=true` (the
    log line was built even with tracing off: it now is only with it): the wide branch faulted, the ANSI one only
    survived through lstrcpynA's exception handler; log lines of long names were left unterminated.
  - Tracks joined with themselves (IDirectMusicTrack8::Join with the track as the other): dmime's joins walk the
    list they append to and never end; reDM's append what the track had when the join started.
  - Scripts: a routine of one script running in another while the first is released or reloaded used its freed
    engine: the engine is counted, held by each call, and freed by the last, and it holds its own references to
    what a routine reaches (the loader, the content, the performance and its dispatch, the composer); a routine recursing inside nested Ifs
    could overflow the thread's stack before the 1000-call limit: the stack used is bounded too (to 64 KB short of the
    thread's reserve, from VirtualQuery; 256 KB where that can't be had), with the same "Out of stack space" error; a call whose arguments fail to parse
    no longer runs the script's first call.
  - Styles: a part's variation count could reach 0 (no variation fits and the markers take 16 or more), a division
    by zero at the segment's start (DM_FIX_GUARDS); the mute cache's walk is bounded by the track's channels.
  - The performance: a script track's deferred Init lets the engine lock go, and a CloseDown then could free the
    states the transport's pass held: the pass holds them, and stops where one left (`pf->inits` tells it an Init
    ran; nothing differs when none did); a performance whose host thread did not stop (an application's tool
    stuck for 2 s) is now left with the host instead of freed under it; the application's rand() and precision
    are kept across a script Init that lets the lock go.
  - The composer: the tracks it remembers across Compose are held, so a new one at a freed one's address isn't
    taken for it.
  - Audiopath configurations: a Load while CreateAudioPath reads the configuration is locked out for the whole
    of it (`rm_apcfg_lock`).
  - The loader: ReleaseObject let the object go under the loader's lock (against the rule above); names of
    references longer than 63 characters were left unterminated.
  - Paths: GetFullPathNameA's answer of MAX_PATH or more was taken as a path (`dmhost.c`, `dmcomcoll.c`); the
    registry's GMFilePath could be read unterminated; a gmdls= Linux path too long to convert added an
    uninitialised candidate.
  - The synth host's events and threads are checked (a failure gave threads waiting on nothing, spinning).
  - DirectSound: two SetFX calls at once leaked a chain and could put one on a buffer started in between; the
    chain is installed only if the buffer still may take it. DllGetClassObject with no out pointer, CLSID or IID
    no longer faults (E_POINTER, the system's answer for no CLSID, E_INVALIDARG: reAL's choices, not measured).

#### 2.4.0: checked in Microsoft's DLLs

- **Against Microsoft, checked in its DLLs:**
  - the loader reads references' and containers' category from 'catg' (77386b05, 7738712b, 7738672f), not
    'cat ';
  - EnumPort checks the caps pointer and its size (0x134) before the index, answers S_FALSE past the ports, and
    copies the whole structure (7718abe1);
  - reference names with letters outside ASCII travel as UTF-8 and are read back as UTF-8 (they became '?');
  - CollectionEnum with a short name buffer gives a terminated prefix, as 771844f5;
  - quirks found to be Microsoft's and kept, with a comment: a failed tool Clone leaves the node without a tool
    (77303845); Stop of a state already gone sends a second MUSICSTOPPED (7730de97); the time signature cache
    keeps the relative next time (77319807); Clone of a chord drops its silent flag (dmstyle 77402be0); the SMF
    pitch bend de-duplication skips the first event (7731757a).

#### 2.4.0: application code out of the engine lock

- **Application code out of the engine lock:** PlaySegment clones the segment's tool graph (each tool's Clone) with
  the lock let go, after the checks dmime makes before InitPlay (7730d30e-7730d35b, 7730d51c) and before the play's
  lock, as dmime clones at 77311d79 before its lock at 7730d3b2; the state the play makes takes that clone. A
  state a segment trigger track starts in the transport's pass still clones under the lock (letting it go there
  is what the item above guards against). A graph's clone holds the graph's own lock only while it copies the node
  list, and calls each tool's Clone after (dmime holds it across them): a tool's Clone that calls the performance
  could otherwise deadlock against the transport's clone. The clone a play makes is kept per thread.

#### 2.4.0: the reverb, smaller behaviour, costs

- **The reverb:** with the fixes, a decay with a low LF ratio (0.1 s, LF ratio 0.1) underflowed the shelf's gain to
  0 and its coefficient to NaN, and the whole mix went silent; it now takes the shelf's limit. ALchemy has the same
  NaN, which `fixes=false` keeps. With the fixes or without: the damping guard (`isinf`/`isnan`) was compiled away
  by -ffast-math in the DLL, so short custom decays (under about 0.48 s at HF ratio 0.1) damped where ALchemy (and
  the native test) silence the line; it is a bit test now, so the DLL's output there changes, to ALchemy's.
- **Smaller behaviour:** `hrtf=auto` after a path clears the path; with `outbits=16`, 16 bits is remembered as
  refused only if it was refused at the rate the device then opens at; in waveout mode, the caps, volume and
  messages of device ids reAL doesn't list are BADDEVICEID (the system's devices were reached through them);
  the MIDI hook's callbacks run at depth 0, so a game's call from its callback sees reAL's device; logeax lines
  are flushed as the rest of the log is.
- **Cheaper, the same output:** the reverb's line wrap, the EAX 4 one-input effects' copy of the bus, script calls
  resolved at load, the composer's valid starts in one walk.

- 3.2.0:
  - an EAX 4 slot's reverb goes when the slot takes another effect or none, as the other effects do: it was kept as it
    stood, and played the rest of its old tail when a reverb was loaded again;
  - with `fixes`, slot 0's reverb takes the slot's own room again when a game comes back to EAX 4 from another version
    (whose room the engine they share has). What ALchemy does there is not known;
  - a device shut down keeps its lock and memory for the next one: a buffer call on one thread while another released
    the last DirectSound object could take a lock already freed.

#### Resolved since 2.4.0

- **Resolved since 2.4.0:**
  - CMSS-3D tail on voice stop/end (`cmss3.c`, `mixcore.c`, `buffer8.c`, `device.c`): when a CMSS-3D voice stops or
    reaches its end, it now drains `2 * block` silent frames (~42.7 ms at 48 kHz) through the upmixer and virtualizer
    before leaving the mix (matching ALchemy 2.4.2.1 at `0x10032440` / `0x1003a040`).
  - DirectMusic's system `DirectSoundCreate8` cooperative level (`dsound.c`): uses `DSSCL_NORMAL` when
    `SetCooperativeLevel` has not been called yet, matching ALchemy at `0x1001b4ed` (`[this+0x850]`, initialized to `1`).
  - I3DL2 `IMediaParams` and `IMediaParamInfo` (`fx.c`, `dsfx.c`): exposed on `DSFX_I3DL2` using XP's `dsdmo.dll`
    parameter descriptors (`0x6ca6a1e0`) and 3 ms envelope quanta.
  - `midiOutSetVolume` stereo balance (`midihook.c`, `dmhost.c`, `msynth.c`): left and right volumes are applied
    separately to the left and right channels (`msynth_set_lr_gain`), the mono sends at full volume (3.0.0; see below).
  - `mixerOpen` / `mixerGetID` on reAL `waveOut` handles (`winmm/gen.py`, `waveout.c`): routed lazily and remapped from
    `MIXER_OBJECTF_HWAVEOUT` to device `0` with `MIXER_OBJECTF_WAVEOUT` on the system `winmm.dll`.
  - MMX mixer long-loop wrap past $2^{19}$ samples (`msynth.h`, `msynth.c`, `dmhost.c`): `dmsynth.dll` (`0x6cf42cb7`)
    uses unsigned comparison and indexing (`fixes=false` preserves that); `MS_FIX_MMX_WRAP` uses signed distance and
    arithmetic sample shifting so rebased negative positions wrap cleanly.
  - DX6 segment `DMUS_S_LAST_TOOL` handling (`dmi.h`, `dmcomseg.c`, `dmcomtrk.c`, `dmstate.c`, `dmperf.c`): `seg_qi`
    and `ss_create` track the segment interface version (`0` for DX6 `IDirectMusicSegment`, `2`/`8` for `Segment2`/`8`),
    and `ss_stamp` checks `ss->version == 0` (`7731606a`) instead of `pf->dxver == 0`.

### Fixes for 2.5.0 and 2.5.1 (for 3.0.0)

Against 2.4.0, with the captures of tools/re: the 2.5.1 fast paths give the same sound (mixer 156 dB, CMSS-3D 135 dB,
upmixer, integer output and the synth identical, HRTF 149 dB, virtualiser 112 dB and up).  What was wrong, all of it
mistakes of reAL's own, so none behind `fixes`:
- **I3DL2 reverb's envelopes** (`i3dl2.c`, `dsfx.c`, `fx.c`): the reverb keeps its parameter values itself, apart from
  the envelope lists, and the two went out of step.  XP's dsdmo has one store: SetParam (`6ca66630`) keeps its value,
  an envelope's value of the moment (`6ca66660`) isn't kept, GetAllParameters (`6ca5a890`) reads the store.  So, now:
  GetAllParameters gives the newest segment's end as GetParam does (it gave the moment's value); Clone (`6ca664e0`)
  and a format set keep it (it went back to the old value); a SetAllParameters refused part way shows in GetParam;
  SetQuality and SetPreset record what they set.  `tests/test_dsfx.c --self`.
- **CMSS-3D's tail** (`device.c`, `buffer8.c`, `buffer.c`): a stopped buffer's effects ran on through the ~43 ms its
  tail drains; the primary's GetStatus said PLAYING until then.
- **Segment trigger tracks** (`dmcompattern.c`): the segment is asked for as IDirectMusicSegment, as Microsoft's
  (`77323566`).  As IDirectMusicSegment8 it raised the version of a DirectX 6 game's own segment.  The same where a
  segment or performance is given by another of its interfaces (`unsafe_segment`, `perf_from_unknown`).
  `tests/comcmp.sh vertest.exe` matches Microsoft's (12 lines); 2.5.1 differs in 3.
- **midiOutSetVolume with one side lower, `midireverb=on`** (`msynth.c`, `dmhost.c`): the reverb came out of both
  sides, and what still rang kept its old volume.  The send is at full volume now, and the sides' volumes are set on
  the reverb's output.
- **HRTF** (`hrtf.c`): with a 256-tap filter and the longest delay, the 4-at-a-time path wrote over samples it still
  needed (a file's set only; the built-in one is far from it); a block of 0 frames with a change pending wrote one.
- **Mixer calls with a waveOut handle** (`waveout.c`, `winmm/gen.py`): mixerGetLineInfo, mixerGetLineControls,
  mixerGetControlDetails and mixerSetControlDetails with one of reAL's handles, as mixerOpen and mixerGetID; the
  ids reAL doesn't list are BADDEVICEID there too.
- `tests/voltest.c` checks the primary's status, the MIDI volume's sides and the mixer calls (reAL.ini: `cmss=on`,
  `midi=on`, `midireverb=on`, `waveout=on`); 2.5.1 fails the first two.
- `cmss3.c` refuses to build with -ffast-math (build.sh never did): the FFT's sign flips are dropped and it is noise.

### The I3DL2 reverb on SSE2, and shared code (3.0.0)

- **I3DL2 reverb** (`src/i3dl2_sse2.inc`, `src/i3dl2_sse2.h`, `tools/i3dl2/asm2c.py --sse2`): the six process kernels
  (and `6ca5c020`) are generated a second time as plain C on SSE2 doubles.  The original's x87 runs at 53-bit
  precision, which is a double's, so every operation rounds the same.  What the emulated machine worked out as it ran
  (the x87 stack's top, the flags, the stack frame) the generator works out.  The samples and the whole state are the
  original's bit for bit (which NaN a NaN is aside): `tests/test_i3dl2.c` compares them with the x87 kernels (now built only with
  `-DI3DL2_REFERENCE`) over formats, qualities, presets, rates, uneven blocks, the fixes on and
  off, NaN, infinite and denormal input, and parameters changed as it plays.
  8 to 13 times faster (16-bit stereo at 48 kHz, quality 2: 363 -> 46 us per 10 ms), and dsound.dll is 240 KB smaller.
  Denormals are kept, as the x87 keeps them (MXCSR set around the kernels).
- **Measured and left alone:** HRTF (32 voices: 177 us per 10 ms, where its multiplies and adds by themselves take
  176: only fewer taps would make it cheaper); 24-bit stereo sources (at best 0.03% of a core per voice to gain).
- **Repeated code merged, nothing changed but the log:** the device's freeing (`device.c`), the end of a mix
  (`mixcore.c`), the EAX log's values (`bufferprop.c`; the vectors and level / ratio pairs of EAX 4's sources and reverbs are
  written now too),
  a track's play flags (`dmstate.c`), the style and motif tracks' SetParam and the motif and pattern tracks' start
  (`dmstyplay.c`), the embellishment lengths (`dms_style_emblength`), the loader's private interface (`dmldr.h`).
  Blocks that are alike because Microsoft's functions are (the script manager's calls) stay apart, as they are there.

### Clicks in Condemned and F.E.A.R. (panned reverb)

Reported: in Condemned and F.E.A.R., turning the camera while someone talks clicks / pops, mostly as the voice
goes from one side to the other.  Both games (logs, 2.3.1) steer FX slot 3's reverb at the talking source: every
frame (~100 ms) they set its reflections and reverb pan, as the listener turns.  reAL applied a change of the same
room in place and ramped only the input gains, so the pan gains on the outputs stepped ten times a second on a
ringing reverb (at the updates the output's second difference was 200 times its usual size).  Now the 18 output gains
ramp with the input ones (21 ms, in steps of 4 frames; ALchemy cross-fades its parameter updates, 0x10060f10).  No
extra CPU.  tests/test_mixcore.c turns a panned reverb every 100 ms and checks the updates no longer stand out.
The other report from Condemned (a voice's pitch changes while the speaker moves) is Doppler: the game gives
velocities in its own units with distance factor 1 (no SetDistanceFactor), e.g. 61 units/s for one frame when a
voice starts, an 18% shift; ALchemy computes the same (verified port), so it is the game's.

### EAX and the effects in 3.2.0

With the fixes, all but the last two (`tests/test_mixcore.c`, `tests/test_fx.c --self`, `tests/test_dsfx.c --self`):
- **A NaN or infinite reverb pan** in EAX 3's or EAX 4's ALLPARAMETERS (a game's 0 / 0 for a sound at the listener) silenced
  the whole mix until the device was opened again: it is no pan now. The call is still taken; whether ALchemy refuses it
  isn't known.
- **HF reference past half the output rate** (only with an `outrate=` such as 11025): taken as half the rate. ALchemy's
  filters fold it back, and at the rate itself the reverb is silent.
- **Distortion, bandwidth from half the output rate on** (24000 Hz, the property's highest, at 48 kHz and below): was silent
  but for a constant offset of up to 0.4 of full scale. The bandwidth stops at 0.49 of the rate, so it is heard.
- **Pitch shifter:** reAL's own window, which follows how far the pitch is from unity, took a new pitch only at its end:
  after 1 cent 2.5 minutes later, after 50 cents 3 seconds. In the same direction it is taken at once now, without a jump;
  to unity or the other way it still waits. A pitch set after unity clicked at every turn of the window.
- **IMediaParams' envelopes** over times so far apart that they wrap could give the effect a NaN (without the fixes too).
- **The Waves reverb's Discontinuity** (Play, SetCurrentPosition) ran at the caller's x87 precision, a Direct3D game's 24
  bits: at 53 now, as the effects' other calls (without the fixes too).

Cheaper, the samples the same (us per 10 ms at 48 kHz, 32-bit; `test_fx --self` compares them with the whole effects):
- a chorus with nothing in it only moves its LFOs (18.1 -> 5.7): EAX 4 loads one into slot 1 of every game;
- distortion, equalizer, vocal morpher and ring modulator are worked out for one side, as one bus feeds both (39.2 -> 19.8,
  23.1 -> 11.6, 17.9 -> 15.7, 13.8 -> 11.1).

Measured and left alone: ALchemy's reverb in runs in which no delay line wraps (18.2 -> 13.8, for 90 lines more), its
matrix to more than two speakers (nothing gained), the AGC and the autowah (60 each, a logarithm and a power for every
sample), the frequency and pitch shifters, the flanger, the echo, and all of `dsfx.c` (3 to 12 an effect).

### Ground truth rebuilt (tools/re)

The emulator and the ALchemy capture generators were outside the repo and had been lost; they are now in
`tools/re/` (`gen_all.sh`, README; the DLL itself stays out, given with `ALCHEMY_DSOUND`, checked to be 2.4.2.1).
With fixes off, 2.4.0 against fresh captures:
- the 11 EAX 4 effects (`test_fx`): identical to ALchemy (300+ dB), after one port error was fixed: the ring
  modulator's high-pass gliding down to 0 Hz switched off at 0.0001f instead of below it, and in bypass reAL
  overwrote the filter state ALchemy leaves alone (after the cutoff went to 0 and back, the left channel was off
  by up to 0.005 of full scale: 58 dB worst case).  Not an ALchemy bug, so not behind the fixes;
- the reverb (`test_alrv`, 12 cases): parameter blocks identical, audio bit-exact except the modulated environments
  19, 22 and 25 (84-147 dB);
- `test_alrv_params`: 800 records, 0 mismatches;
- `test_eax`: 400 + 400 listener sequences, 1500 + 1500 source cases, 3000 coefficients identical, after a second
  port error was fixed: the EAX 3 source's occlusion mix max(a b, a + b - 1) was rounded to float before it
  multiplied the occlusion; ALchemy keeps it in the x87 register, so in rare cases (2 in 1500) the direct or room
  gain came out 1 mB off.  20000 + 20000 more EAX 2 / 3 and 20000 EAX 4 conversions are identical too;
- `test_eax4`: 1801 context ops, 5999 source ops, 3000 conversions, 7920 effect property ops and 132 effect
  defaults identical.
The tests now run with the fixes off (test_fx, test_eax, test_eax4 ran with them on before, and leaned on captures
that avoided the fixed cases); the fixes' own checks stay with them on.  With the fixes on, 2.4.0 gives what 2.3.1
gave on all of it except those two port errors.

### The suite in the repository (3.1.0)

`tests/suite.sh` and what it runs (docs/TESTING.md). The scripts had been kept outside the repository, lost once and
rebuilt from notes, and what the rebuilt ones had missed came out when they were gone through line by line:
- the composer's tests (`comptest`) and `trktest trigger` differed from Microsoft's from run to run: reAL's rand() starts
  from the time, and the tests give only Microsoft's DLLs a fixed one. With `REDM_TIME` the same, all of them match
  (comptest's seven modes and its templates, 27,246 lines);
- of reAL's own tests, `notiftest`, `streamtest`, `lockorder` and `multiperf` had been started without the files they
  need, `wotest` without reAL's winmm.dll, and the DirectMusic ones without `redm=1`, so on Wine's own. As they should be
  run, all pass; `dsreg.sh` now looks in the log for what they ran on. (Wine 9.0's dmime crashes in `multiperf`: its
  Segment::Clone gives out a broken object.)

### 3.2.0: the whole code gone through again

Every line of `src/`, `winmm/`, the tracers, the configurator and the scripts, in nine parts, and then the fixes together
once more. Each is told where it belongs; in short:
- A mix that went silent for good, twice, with EAX on: a pan that is no number in the reverb's ALLPARAMETERS, and one bad
  sample in a float buffer (both with the fixes). The synth ran out of a wave on a high note bent far.
- Where parts met: A3D moved the DirectSound3D listener of the game's own sounds; DSSCL_WRITEPRIMARY lost reAL's own
  streams and A3D's sources for good; a slot of EAX 4 played an old reverb's tail, or another version's room.
- Hangs: a waveOut stream closed as the process ends, beat notifications near 2^31 ticks, MIDIToMusic with a key of 245 and
  above, a damaged SOFA file.
- SSE2, the output the same: the CMSS-3D upmixer, the HF filters and the speakers' weights in the mixer, the limiter, the
  dither, A3D's echoes, the synth; and EAX 4's chorus costs next to nothing while nothing is sent to it.
  `bench_mix` under Wine, 3.1.0 against 3.2.0: CMSS-3D voices 30% cheaper on stereo and 46% on 5.1, 3D voices with an EAX
  send 6 to 10%, a scene of 64 of them 6 to 8%; plain 2D voices as before, within a few percent.

### A DirectMusic port deactivated (3.2.1)

A game can silence its music by deactivating the port (`IDirectMusicPort::Activate(FALSE)`) or all of its IDirectMusic's
(`IDirectMusic::Activate(FALSE)`), as when it loses the focus. reDM only refused PlayBuffer then, and played on. Measured
with Microsoft's DLLs under Wine (`tests/acttest.c`), and now reDM's too:
- Everything stops at once, held notes, waves and the reverb with them (dmsynth 7748f860 frees every voice, 77484ef0, and
  dsound's sink stops and clears its buffers, 6efd6fb7). The music's own time goes on: a performance comes back where it
  would have been, its held notes not struck again nor a wave gone on with.
- IDirectMusic::Activate reaches every port it made (77189c75), the one a performance made with it too: Init's
  AddPort(NULL) or InitAudio, with the IDirectMusic they hand out or one of the application's given to them.
- A performance holds the IDirectMusic given to Init or InitAudio until CloseDown; reDM didn't, and an application that let
  go of it at once and went on using it called freed memory.
- A CreatePort'ed port added to a performance and never activated plays nothing. AddPort(NULL) activates the port it makes,
  whatever Activate was called before.
- Two of Microsoft's flaws, kept with `REDM_NOFIXES` only. The sink counts its samples from 0 at each activation, so what
  was queued and not yet due comes late by all the time from one activation to the next: a stray note, or a volume,
  minutes on. And what a performance sends meanwhile is lost whole, instruments and volumes with the notes, so the music
  can come back with the wrong ones. With the fixes the queue is played in time, and only the notes due meanwhile are lost.
  The latency clock, 0 while the port is inactive (GetLatencyTime: now), goes on too.

### A port's clock kept to the master clock (3.2.1)

A CreatePort'ed port has a sink of its own, which counts time by the samples it has played, while PlayBuffer's events and a
performance's come at the master clock's times. reDM never brought the two together:
- on a port played on without a performance, every note came late for good by however long the output had stalled, as it
  can while it starts (0.5 s once under Wine);
- on a port made while a performance was there, notes came early by the time the performance's output had taken to start:
  180 ms under Wine.

dsound's sink (6efd8d7e, 6efdca0a, 6efdc88f) moves its samples' times by 1/100 of the error each pass, 10 ms apart, and by
all of it once activated or after going without a pass for longer than its buffer. reDM's does so now too, by the time that
has passed, and by all of the error until its output starts, when the master clock becomes another one (a performance made
after the port) and after a second without a pass; what is queued then keeps its times. When a port's thread and the performance's have both been held up, the performance's
clock is brought up to date before the port's is compared with it: otherwise the notes after 0.33 s came 0.12 s late
(`stall5`). As the clock moves a little each pass, events sent apart for the same time can change places,
and a note's end take the next one on its key. Microsoft's loses notes so too: in 12 s of notes that end when the next begin
(`same`), 3.4 s were silent, and 7.9 s with a stall. With the fixes they keep their order, and none was lost;
`REDM_NOFIXES` leaves it as Microsoft's. After a stall of half a second (`tests/stall.sh`, a click and a note 0.4 s later each second) a note is 0.6 s after
its click, then 0.5, 0.44, 0.41 and 0.4; Microsoft's takes a few seconds longer under Wine, where its passes are further
apart. The latency clock isn't before the master clock, as dsound's. A second performance's clock starts at the master
clock's time and not the processor's.

As before, the master clock is the oldest performance's own, which follows the output, where Microsoft's is the processor's:
after a stall the music goes on from where it was, in step with everything on that clock.

### Scripts and the loader's lock, InitAudio, wave files described (3.2.2)

- **A freeze**: GetObject holds the loader's lock over the object's Load, and loading a script of VBScript or JScript waits
  for the one thread such scripts run on. When that thread was in another script's routine that loaded something with the
  same loader, each waited for the other for good. `scrtest <dir> lockup` (one thread loading scripts, a routine loading a
  segment) froze reDM and Microsoft's DLLs alike, in some runs of each. With the fixes the scripts' thread may have the
  lock of the thread that waits for it (dmldr.c, `ldr_lock`), as if that one had made the calls itself: the test, run by
  `tests/dsreg.sh`, goes through every time. AudioVBScript's scripts run on the caller's thread and never froze.
- InitAudio gives out the IDirectMusic and IDirectSound it made at the very end, as dmime's (7730f5b5). reDM gave them out
  before the default audiopath was made, and left them with the application when that failed.
- What a wave file is (IDirectMusicObject::ParseDescriptor, dswave 6c7825e2) is read from its chunks' headers, the data
  stepped over. reDM decoded the whole file for it, so a wave of a format with no codec, without its data or cut short was
  refused, by the segment's ParseDescriptor and the loader's SetObject and ScanDirectory too. The wave object's
  GetDescriptor and SetDescriptor check their arguments and answer as dswave's (6c782466, 6c782523).
- The loader's SetObject answers what the object said of the file (77382227); reDM answered S_OK whatever it was.
  A wave found again by ScanDirectory keeps its class, with the fixes: a wave doesn't say it, and dmloader's entry then has
  none to be loaded as (77384f72).
- `segtest wave`, `init` and `objects <dir>` compare these with Microsoft's: 157, 5 and 296 lines, all the same; the last
  describes every segment, style, band, chord map, collection, script, container and audiopath of `tools/sty/cases.py`.
  With `cut` it does the same with the front of each file: a segment, collection, script or audiopath cut short gets
  another answer than Microsoft's in places (mostly S_OK for E_FAIL), which was left so.

### ALchemy on four speakers and more, and its treble filter (3.2.2)

`tests/spkprobe.c` gives a dsound.dll an output of its own, so ALchemy could be measured on quad, 5.1 and 7.1 on a PC with
two speakers (the kit's run10.bat, ALchemy 2.4.2.1 on Windows 11).
- **EAX's treble loss was half of ALchemy's, in dB.** ALchemy runs its one-pole low-pass twice, one after the other, on the
  direct path (0x10072eb0) and on the sends (0x10074120), and works its coefficient out for that: each pass leaves the root
  of the gain. reAL ran it once, since EAX 2 was added: at the HF reference a sound occluded to -40 dB lost 20. Occlusion,
  obstruction, exclusion, direct and room HF and air absorption are all heard through it. With two passes a source of pink
  noise at direct HF -4000 has ALchemy's level within 0.1 dB, in all, below 500 Hz and above 4 kHz. The coefficients had
  been checked against ALchemy's code, not what they were used in. A3D's damping stays one pole. In the mixer the
  second pass takes the lanes the first left waiting: no cost to be measured with a send (32 voices, 280 us per 10 ms).
- **3D on four or more speakers** was as ported from ALchemy's code in how it is shared out: the centre, the LFE, the sides and
  front against rear agree to 0.1 dB, and so does every 2D buffer of 1 to 8 channels on all three layouts. Within the front
  pair and the rear one reAL panned with equal power, 5 dB louder ahead, 7 behind, and silent on the far side at 90
  degrees; ALchemy has its HRTF there as on two speakers. They take the levels measured for stereo now: within 1.9 dB
  of ALchemy's all around at ear height, and 3.5 above and below. A3D's reflections go the same way.
- **3D buffers with 3D disabled**, `fixes=false` only: ALchemy plays them in mono at full level on every speaker there is, the
  centre and the LFE too, and of EAX applies the treble loss but not the level. reAL does the same without the fixes,
  every measured case within 0.1 dB; with them such a buffer plays as a 2D one, as on Windows, with all of its EAX. One
  of more than two channels had no treble loss in reAL, and has now.
- A 3D buffer of more than two channels plays its first channel only in ALchemy; the mean of them all with the fixes.
- **An EAX 4 reverb loaded by a slot's ALLPARAMETERS** has properties nobody set: they read back as what the effect loaded before
  had left in that memory, and it sounds as a new reverb. One loaded by LOADEFFECT follows what is set on it as reAL's does,
  each step within 0.1 dB. With `fixes=false` reAL's unset properties are zeros, as in F.E.A.R.; they were heard from the
  start, and are now only once one is changed, as ALchemy converts what has changed (by its code: in the run the memory
  held what was then set, so nothing did). A decay set over zeros gives a reverb that is no number, in ALchemy's own
  engine too (run in the emulator). With the fixes they are the effect's defaults, as before.
- An HF filter that comes on while a voice plays goes on from what is heard; it used to start from where it last was, or from
  silence, a click of its own.

The same run had Microsoft's DirectMusic play on that Windows 11 (10.0.26100), which it couldn't: CreatePort answered
E_NOINTERFACE, and collections, scripts and containers couldn't be made (ERROR_MOD_NOT_FOUND). It was not Windows: `dmcheck`
(3.3.0) found the synth, the collections and most tracks still registered to a `dmtrace.dll`, reAL's own tracer, whose
folder had been deleted without `regsvr32 /u`. It undoes that when asked. What needs no port answered as under Wine (the
primary buffer, styles' and segments' objects), but for newer checks: a RIFF form with nothing in it, a segment with no
header, and the primary buffer's volume, read back rounded (-590 for -600).

### EAX as it is heard (3.2.2)

`tests/eaxprobe.c` measures what a dsound.dll plays for EAX, about 900 cases: every source property with distance and cones, the
direct path and the reverb apart, every environment, the EAX 4 effects and slots, Doppler, volumes. ALchemy ran it on Windows
11 (the kit's run11.bat), reAL with `fixes=false` under Wine, and `tools/spkcmp.py` compared them. The parts had been checked
against ALchemy's code one by one; what follows is where they were put together otherwise. All of EAX 2, 3 and 4's source
properties, distances, cones and air absorption agreed, but for the constant tone colour of ALchemy's HRTF on the direct path.
- **EAX 1's reverb mix.** What goes to the reverb is taken from the direct path (0x10049c30): direct 1 - mix, reverb mix. A
  source with a mix of 1 is heard through the reverb alone, and distance doesn't lessen it. With the mix left to EAX (-1, the
  default) it is gain (0.75 d + 0.8) / (d + 4), gain and d being DirectSound3D's attenuation and distance (times its factors):
  0.31 at the minimum distance. reAL kept the direct path whole and sent all of it to the reverb: 10 dB too much reverb
  near by, and a sound 3 dB too loud. `tests/test_eax.c` has 1500 cases of ALchemy's function, all identical.
- **An HF gain of 0 let everything through.** A filter coefficient of 0 plays nothing in ALchemy (0x10074663, 0x1007325b);
  reAL's mixer took it for none. So a sound at direct or room HF -10000, one obstructed to that, or the reverb of one with
  much air absorption far away, came out with all of its treble instead of silent.
- **A new HF gain is glided to**, over a block of 128 frames in ALchemy (0x10074120) and with the gains, 5 ms, in reAL; a
  filter that shuts fades out as it is. reAL changed it in one step, which clicked when a filter that takes much away opened.
- **The effects have one channel in** (a slot's submix, whatever the speakers: 0x1002e3c0), and all but the chorus and the echo
  one out. The captures had been made with two, so the autowah's envelope followed twice the level (its peak an octave
  off), and the ring modulator's loop, which with two channels does the left one twice and the right not at all, was kept as
  a bug of ALchemy's; with one there is none. The captures are made with one channel now and all match.
- **On more than two speakers** an effect with one side plays on every speaker, and one with two on its sides' front and rear
  ones, with half of each on the centre and the LFE (0x1002c430; the chorus measured on 5.1, within 0.5 dB). reAL's played
  on the front pair only. Not kept: ALchemy adds to an LFE it doesn't empty when no other slot has, so a chorus builds up
  there.
- **Effects start and stop with the sounds sent to them** in ALchemy, and starting resets them, with `fixes=false` in reAL
  as well (`eax4fx_unit_feed`): a distortion set before its first sound plays its defaults until it is set while heard; the
  echo's second tap keeps the delay that the first of two changes gave it; the vocal morpher loses a formant. Echo, chorus and
  flanger go on for a tail of 43 dB. `tests/test_fx.c --slot` compares all of it with captures (`tools/re/gen_fxs_gt.py`):
  300+ dB, the ring modulator 167. An effect taken out and loaded again within one block is a new one. With the fixes an effect always runs and plays what was set last, and the frequency shifter's right
  direction and the flanger's phase, for which ALchemy has no second side, are heard.
- **A slot's volume** is applied to what comes out of it for the reverb too, and glides over a block; it scaled the reverb's
  input in one step, so a tail didn't follow it.
- **A source faster than sound** is slowed to a tenth as in ALchemy (0x1003422d); reAL played it unshifted.

Left as they are: ALchemy's gains glide for 2 ms and reAL's for 5; a slot's sends start from silence there, so a click on a
sound's very first sample has no reverb; a reverb's tail ends at -43 dB or so, and one still ringing when the room changes goes
on in the new room (reAL lets it ring out in the old one); with EAX 3, a change of velocities alone shifts nothing until a
position changes too (0x1004c8b0's early return). The LFO phases of the chorus and flanger are not in step.

### DirectSound as it is heard under ALchemy (3.3.0)

`tests/dsprobe.c`, `spkprobe.c` and `eaxprobe.c` (the kit's run12.bat) measured what earlier passes had left out: rates, sample
formats, pitch, ends, streaming, cursors, loudness, the primary buffer and duplicates, 96 and 192 kHz outputs, 5.1 with side
speakers and 7.1 with front-of-centre ones, and the rest of EAX's reverb properties. ALchemy 2.4.2.1 on Windows 11, 41 parts.
Three things differed that weren't known, all of them ALchemy's mistakes, so reAL does them with `fixes=false` only:
- **The primary buffer's volume** is kept, read back, and heard in nothing (0x1001e4a0 sets the buffer's own voice).
- **A sound's speed** (its frequency over its own, times the Doppler shift) stays between a tenth and ten times (0x10034201), and
  SetFrequency(0), the original frequency on Windows, is a speed of 0 there (0x1001e5b0) and so a tenth.  A3D's sounds, which
  ALchemy has not, have no limits.
- **A duplicate plays in the middle** (from a pan of 0.16 dB on; one of less plays far to the side): DuplicateSoundBuffer sets the copy's pan to
  what GetPan answers (0x1001b9be), GetPan answers 65536 for 1 dB, and SetPan refuses that.

Not kept, fixes or not: ALchemy plays nothing on a mono output; it stops with an access violation on a 4.0 (surround) one;
at 44.1 kHz it damages its heap, and two of the parts ended there. On a 7.1 output whose last two speakers are front of
centre it plays the sides on those, as it doesn't look at the speaker mask; reAL shares a side sound among the front and rear
ones. A SetCurrentPosition as a sound plays is a jump in ALchemy and a short fade in reAL. Sounds of another rate than the output's
play 0.5 to 2 dB quieter in ALchemy, more the further it resamples.

The run also showed that ALchemy doesn't resample by linear interpolation, as had been said here: [`resampler=alchemy`](#resampleralchemy-330).

The rest is what was known: ALchemy's HRTF colours every 3D sound on two speakers and on a front or rear pair, a reverb's tail
ends at -43 dB or goes on into the next room, and the chorus builds up on the LFE.

The loudness and the 96 and 192 kHz outputs were run again (run13.bat): the levels at each rate agree, 3D's but for ALchemy's
HRTF. Under a mix above full scale ALchemy's two runs differ from each other by up to 4 dB, reAL's by 0.1: it is a matter of which
of its blocks of 128 frames each sound begins in. The limiter itself (`src/limiter.c`), given the same tones with some of them a
block later, comes out within 0.4 dB of each of ALchemy's levels, most to the tenth.

### Microsoft's DLLs on real Windows XP and 11 (3.3.0)

The comparisons with Microsoft's DLLs ran under Wine until then. The kit's runxp.bat ran the same programs on a Windows XP SP3 (in
a virtual machine) and on Windows 11, and on reAL: 148 parts, 94 of them line for line as one or the other.
- **Effects**: the ten runs of the effects other than I3DL2 as Windows 11's to the bit. I3DL2 is XP's to the bit at quality 1: XP
  runs it at whatever the memory it was given held (its constructor doesn't set the quality), where GetQuality says 2. reAL runs
  it at 2.
- **DirectMusic's sound**, recorded on Windows 11: each octave within 0.2 dB up to 4 kHz, a little softer above. XP's recordings
  were silent (the virtual machine's Stereo Mix gives nothing), so `midisynth=xp` was not compared with that machine.
- **The MIDI synthesizer's banks** differed: [MIDI through winmm](#midi-through-winmm-and-the-gm-synth).
- Of the rest, the timings differ from run to run, primary buffer, pan and LOCHARDWARE answers are ALchemy's on purpose, and the
  script engines, MCI and the waveOut device are Wine's. Two answers go by the DLL's version: a segment's
  SetParam(GUID_Download, NULL) is 88781166 on XP and 11 and 80004003 in DirectX 9's DLLs and reAL; a port's Download of 8 bytes
  is 8878112c on XP, 8007000e on 11 and 80004003 in reAL.
- `dopptest` had been measuring Wine's DirectMusic (it never loaded dsound.dll, which puts reDM in place); it loads it now and prints
  what XP and 11 print. `playtest stopdef` differs once in some 15 runs under Wine, whose device then starts 0.3 s late: the stop
  itself falls on the same measure.

### The mixer in parts (3.3.0)

`mix_inner` in `src/mixcore.c` had grown to 261 lines, each send's filter and gain worked out eight ways in it, and `mix_inner_mc`
set its sends up with the same lines again; 3.2.2 fixed two mistakes there. It is now steps of their own (`sends_begin`,
`send_mix`, `direct_filter`, `add_pair`, `crossfade` and so on), the sends' shared with `mix_inner_mc`.
- The same output to the bit in 180,000 random blocks, old against new (1 to 6 channels, four rates, every send, filters
  opening and shutting, jumps, idling, HRTF's mono left out). With -ffast-math, as the DLL is built, the compiler orders the
  arithmetic otherwise: at most 4e-6 apart at a peak of 3.2.
- As fast: `bench_mix` within its own scatter, its scene of 72 sounds with a reverb 5% faster.
- One thing changed: a damped source of more than two channels that goes from 2D to 3D or back has other filters each way,
  and those held what they had when it last went that way, which was heard for a moment. They start empty
  (`tests/test_mixcore.c`, `test_eax_way`).

### 4.0.0: releases, virus scanners and the log

- Some scanners took 3.3.1 for a virus (issue #8), by its looks alone: the released zip was the same as a build of its tag.
  A release's files now carry their maker, description and checksum in the header and no symbols, the configurator starts nothing out of
  sight, and `tools/release.sh` packs the zip and writes `SHA256SUMS.txt` beside it.
- Microsoft Defender finds nothing in 3.3.1's files nor in the new ones (30 December 2026, live and cloud protection on, scanned and
  downloaded). `tools/defender-check` asks it, and where it does find something, which bytes of the file it is.
- Two copies of reAL in one program (`dsound.dll` and a registered `reDM.dll`) wrote over each other's lines in `reAL.log`: each write
  now goes to the file's end.
- miditrace had no line for a message in running status that is refused.
- Every DirectSound buffer a game let go of left 20 bytes behind for good, so that a game that calls one too late gets an answer
  (Fallout 3). `tests/realstress.c`, everything reAL does at once for as long as it is told, found the process growing by some 370
  bytes a sound: what is left of each also stood in the way of using its place again. The last 4096 are kept now, and all of them
  once a game has made a late call.
- An ini with a UTF-8 mark whose first line is `a3d=true` was read by reAL's `dsound.dll` and not by its `winmm.dll`.
- `dsound.dll` is 76 KB smaller: GUIDs of the import libraries that nothing used.

## What was agreed to remain

1. ~~Surround / CMSS~~: speakers beyond stereo, CMSS-3D on quad/5.1/7.1, stereo speakers and headphones.
(EAX 5 dropped: games used it through OpenAL, which OpenAL Soft covers; the EAX 5 property set stays
reported unsupported so games fall back to EAX 4.)

Smaller items still open: none.
