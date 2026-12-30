# reAL status and handoff notes

reAL is a personal-use reimplementation of Creative ALchemy's `dsound.dll`, reverse-engineered faithfully,
with the original's flaws fixed. reDM is its own DirectMusic, built into the same DLL and selected
with `redm=1` in `reAL.ini`. It is a faithful port of Windows XP's dmime, dmusic, dmsynth, dmband and dswave.

Ground rules carried through the project:
- Match Microsoft's behaviour exactly, and check it against Microsoft's own DLLs running under Wine.
- When the original has a bug, fix it behind a flag. Fixes are on in games and off in comparison tests.
  The flags are `DM_FIX_*` in `src/music/dmperf.h`, `MS_FIX_*` in `msynth.h`, plus `dm_wave_set_fix_length`
  and `dm_set_clone_fix`. Setting `REDM_NOFIXES` in the environment turns all of them off.
- For gm.dls, use the system's copy by default. `gmdls=` in `reAL.ini` points to a custom DLS or SoundFont,
  and Linux paths work under Wine. Under Wine, which has no gm.dls, a GM SoundFont where Linux distributions install
  one is used when no gm.dls is found: `/usr/share/soundfonts/default.sf2` or `FluidR3_GM.sf2` (Arch, Fedora),
  `/usr/share/sounds/sf2/default-GM.sf2` or `FluidR3_GM.sf2` (Debian, Ubuntu). It is read whole and converted, so
  a large one (FluidR3_GM is about 140 MB) takes a moment and that much memory.

The version is 3.3.1. The other documents:
- [HISTORY.md](HISTORY.md): what was found, measured and changed in each part, and in the audits and releases.
- [TESTING.md](TESTING.md): how to run each test and what it needs.
- [alchemy-re-notes.md](alchemy-re-notes.md), [dmstyle_notes.md](dmstyle_notes.md),
  [i3dl2_notes.md](i3dl2_notes.md): reverse-engineering notes. `vtables.json`: every ALchemy class and vtable.
- [README.md](../README.md): installing, settings and the layout of the source.

## Current state

**DirectSound core** ([history](HISTORY.md#directsound-api-primary-buffer-windows-alchemy))
- All of DirectSound 8's buffers, listener and notifications, answering as ALchemy where it was measured (2.4.2.1's
  software engine on Windows 11) and otherwise as Windows 7. Random calls compare it with both.
- [Writing the primary buffer](HISTORY.md#primary-buffer) works as on Windows 7, which ALchemy does not do.
- With `log=1`, [refused calls](HISTORY.md#refused-calls-in-the-log) are logged with their arguments and caller.
- [SetFX](HISTORY.md#directsound-effects-setfx): the nine effects, bit-exact ports of dsdmo's (Windows 11's; the I3DL2
  reverb is XP's). The I3DL2 reverb [runs on SSE2](HISTORY.md#the-i3dl2-reverb-on-sse2-and-shared-code-300) since 3.0.0,
  the samples unchanged.

**Output, mixer and resamplers** ([history](HISTORY.md#output-mixer-and-resamplers))
- A mixer of its own over WASAPI, at the device's rate, the game's or a given one (`outrate=`).
- Resamplers: `sinc` (default), [`bright`](HISTORY.md#resamplerbright-300), `linear` and [`alchemy`](HISTORY.md#resampleralchemy-330) (as ALchemy does it).
- ALchemy's [output limiter](HISTORY.md#output-limiter) (3 ms late), or with the fixes reAL's own, which lets nothing
  above full scale out. [Integer output](HISTORY.md#output-conversion-and-dither-outbits16) as ALchemy converts it, with
  dither.
- [Inaudible voices](HISTORY.md#inaudible-voices) cost almost nothing.

**EAX and reverb** ([ground truth](HISTORY.md#ground-truth-rebuilt-toolsre))
- EAX 1 to 4: properties, ALchemy's reverb and the 11 other EAX 4 effects. With `fixes=false` the captures of
  ALchemy's own code match: properties and conversions identical, the reverb bit-exact but for three modulated
  environments (84-147 dB), the effects at 300+ dB (one of them 167).  How it all
  [comes out](HISTORY.md#eax-as-it-is-heard-322) was measured under ALchemy too.
- A panned reverb's gains [ramp](HISTORY.md#clicks-in-condemned-and-fear-panned-reverb) instead of stepping (Condemned,
  F.E.A.R.).

**HRTF, speakers and CMSS-3D** ([history](HISTORY.md#3d-panning-and-hrtf))
- Without HRTF data, 3D on two channels has ALchemy's [levels](HISTORY.md#3d-on-stereo-speakers-without-hrtf) for each
  direction, not its tone colour.
- HRTF from a `reAL_hrtf.bin`, a [SOFA file](HISTORY.md#sofa-files) or the
  [built-in KU100 set](HISTORY.md#sadie-iis-ku100-in-place-of-kemar-and-the-bass-310) (`hrtf=builtin`, off by default).
- Speakers up to 7.1. CMSS-3D (off by default) on quad, 5.1, 7.1, stereo speakers and headphones; a voice that stops
  [drains its tail](HISTORY.md#resolved-since-240).

**winmm, waveOut and MIDI** ([history](HISTORY.md#winmmdll-waveout-and-installsh))
- reAL's `winmm.dll` passes a game's [waveOut](HISTORY.md#waveout-streams) to reAL, about 30 ms behind the game;
  [compressed formats](HISTORY.md#compressed-formats) are decoded by the system's codecs. MIDI and MCI stay the
  system's.
- `midi=true` plays winmm's MIDI through [reDM's GM synth](HISTORY.md#midi-through-winmm-and-the-gm-synth), as Vista's
  and later's, or with `midisynth=xp` as [Windows XP's](HISTORY.md#midisynthxp-where-swmidisys-differs).

**reDM, the DirectMusic** ([history](HISTORY.md#directmusic-redm-and-midi)), `redm=true`
- The loader and containers, segments and their tracks, performances, tool graphs, audiopaths and their configurations,
  ports, the DLS synth, styles, chord maps and the composer, and scripts (AudioVBScript, and VBScript and JScript
  through their own engines), also driven the DirectX 6 and 7 ways.
- The [comparisons with Microsoft's DLLs](TESTING.md#directmusic-against-microsofts) match but for what the history
  names and the [races](TESTING.md#known-reference-races) in Microsoft's own output.
  They ran on [real Windows XP and 11](HISTORY.md#microsofts-dlls-on-real-windows-xp-and-11-330) too.

**A3D** ([history](HISTORY.md#aureal-a3d)), `a3d=true`, off by default
- Aureal's A3D 2.0 over reAL's own buffers: sources, occlusion and reflections (`a3dreflections=`). Unreal, Unreal
  Tournament and Nerf Arena Blast use it. A3D 1.x: DirectSound with A3D's distance, treble, cones and Doppler. Both
  [measured with Aureal's own driver](HISTORY.md#measured-with-aureals-own-driver-400).

**Configurator** ([history](HISTORY.md#configurator-and-ini-files))
- `reALcfg.exe` installs reAL into a game's folder, and edits a game's settings, every game's settings
  (`%APPDATA%\reAL\reAL.ini`) and the two COM registrations. It was
  [tested under Wine](HISTORY.md#looks-resources-scaling-and-tests), not on Windows itself.

**install.sh** ([history](HISTORY.md#installsh-realdsound-and-wines-own-dlls))
- Installs into a Wine prefix, for every program or with `--app` for some; `--winmm` adds `winmm.dll`, next to a game or
  for the whole prefix. It keeps Wine's own DLLs beside reAL's and has to run again after a Wine upgrade.

**Toolchain** ([history](HISTORY.md#the-toolchain-llvm-mingw-after-220)): llvm-mingw 20261202, its msvcrt build, not the
UCRT one.

## Kept different on purpose

Known differences from Windows, kept on purpose ([in full](HISTORY.md#known-differences-from-windows-kept-on-purpose)):
- ALchemy's hardware answers: LOCHARDWARE in GetCaps, DirectSound's GetCaps, DS_OK for an HRTF 3D algorithm, and the
  primary buffer below DSSCL_WRITEPRIMARY.
- What is read back: deferred 3D values are the new ones, a cone orientation is as given, a duplicate's 3D values are
  ALchemy's.
- Non-finite 3D values are refused, where Windows takes them.
- Calls ALchemy takes and Windows refuses are taken, among them 3D buffers of any channel count and volume, pan and
  frequency without their CTRL flags ([measured](HISTORY.md#measured-against-alchemy)).
- Other error codes where both refuse, mostly for bad formats.

Known differences from ALchemy ([in full](HISTORY.md#what-of-alchemys-is-not-copied-on-purpose)):
- Refused or limited: formats with no channel or a rate of 0, 0-byte buffers, a volume above 0 (taken as 0), SetFormat
  on a secondary buffer, SetNotificationPositions(0), WAVE_FORMAT_EXTENSIBLE of 9 or more channels.
- Its read-back quirks. EAX listener properties through a 2D buffer are taken, where ALchemy refuses them.
- ALchemy's 2D is about 1 dB below Windows' and reAL's.
- With the fixes on, its bugs: [what `fixes=false` gives](HISTORY.md#240-what-fixesfalse-gives) lists them, and since 3.2.2
  [3D buffers with 3D disabled](HISTORY.md#alchemy-on-four-speakers-and-more-and-its-treble-filter-322).

From Microsoft's DirectMusic:
- `DM_FIX_*` and `MS_FIX_*` fix its bugs; loops with no end
  [are cut](HISTORY.md#loops-with-no-end-and-very-short-ones).
- Where Microsoft's code crashes or hangs, reDM answers an error or goes on; each part's history names the cases.

## Known limits and what is open

Nothing is left of [what was agreed to remain](HISTORY.md#what-was-agreed-to-remain). Smaller things the history leaves
open:
- EAX 5 is reported unsupported on purpose: games used it through OpenAL, which OpenAL Soft covers.
- A3D: [measured](HISTORY.md#measured-with-aureals-own-driver-400) in headphone mode only, so on more than two speakers and
  with an HRTF the echoes' levels by direction are reAL's own. A3D 1.x has not been played in a game yet.
- waveOut: of the compressed formats only mu-law and IMA ADPCM were run.
- `midisynth=xp` does not have swmidi's [DLS level 1 limits](HISTORY.md#midisynthxp-where-swmidisys-differs), which
  matter only with another collection than gm.dls.
- reDM:
  - Interactive Music Architecture's 'AASE' sections, 'LPTs' templates, 'AASY' styles and 'AABN' bands are
    [not ported](HISTORY.md#the-segment-object-220-audit).
  - dmstyle's private 09f25101 does not write a part's variations back ([styles](HISTORY.md#styles)).
  - An application's own source or master clock on the sink is
    [held but not used](HISTORY.md#the-sink-stage-and-idirectsoundconnect), and CreateSoundBufferFromConfig refuses
    everything.
  - SetObject and ParseDescriptor of a file cut short answer S_OK in places where Microsoft's
    [refuse it](HISTORY.md#scripts-and-the-loaders-lock-initaudio-wave-files-described-322).
  - Two cases of tracks played on their own call rand() in
    [another order](HISTORY.md#track-objects-on-their-own) than dmstyle.
- The configurator is in [twelve languages](HISTORY.md#languages-and-a-window-that-fits-them-400), the
  translations not yet read by native speakers; [the games it knows](HISTORY.md#where-a-games-settings-are-kept-and-known-games-330)
  are five.
