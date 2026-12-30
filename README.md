<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/logo-dark.png">
    <img src="docs/logo.png" alt="reAL" width="216">
  </picture>
</h1>

A drop-in `dsound.dll` that brings back **EAX, 3D audio, surround and DirectMusic** in classic PC games.

reAL is an open reimplementation of **Creative ALchemy**'s `dsound.dll` and of Microsoft's **DirectMusic**. Put it in place of DirectSound and a game gets ALchemy's EAX 1–4 effects and reverb, HRTF 3D audio on headphones, surround up to 7.1 with CMSS-3D upmixing, and, if you want it, a DirectMusic of its own. No Creative hardware or Windows DLLs are needed. It's made for Linux with Wine or Proton, and works on Windows too.

Both halves are checked against the originals: the EAX processing bit for bit against ALchemy, and DirectMusic call for call against Windows XP's DLLs. Settings live in one `.ini` file, and `reALcfg.exe`, a small configurator, can install reAL into a game and change them for you.

*reAL is an independent project, not affiliated with or endorsed by Creative Technology or Microsoft, and contains none of their files. Creative, ALchemy, EAX, Microsoft, DirectSound and DirectMusic are trademarks of their owners.*

---

## Contents

- [Requirements](#requirements)
- [Installing](#installing)
- [Uninstalling](#uninstalling)
- [What it does](#what-it-does)
- [Settings](#settings)
- [Files reAL uses](#files-real-uses)
- [Troubleshooting](#troubleshooting)
- [HRTF data](#hrtf-data)
- [Building from source](#building-from-source)
- [For developers](#for-developers)
- [How reAL is made](#how-real-is-made)
- [License](#license)

---

## Requirements

- A **32-bit game** that plays its sound through DirectSound, and optionally DirectMusic or Windows' MIDI. Games that play through waveOut instead work with reAL's `winmm.dll` (see [waveOut games](#waveout-games)).
- **Linux** with Wine or Proton, or **Windows**. reAL plays through WASAPI and uses Microsoft's Universal C Runtime, which Windows 10 and 11 include; Windows 7 and 8.1 get it from Windows Update.
- **Optional, for DirectMusic music (reDM):** the General MIDI collection `gm.dls`. Windows has it; under Wine, copy it from a Windows install, point `gmdls=` at another DLS file or a SoundFont, or install your distribution's GM SoundFont (Arch: `soundfont-fluid`; Debian/Ubuntu: `fluid-soundfont-gm`), which reAL finds by itself.
- **Optional, for HRTF on headphones:** nothing for the built-in set (`hrtf=builtin`, SADIE II's KU100 dummy head), a SOFA file of any HRTF measurement, or a `reAL_hrtf.bin` you build yourself (see [HRTF data](#hrtf-data)). Without any of them, 3D sounds use stereo panning.

## Installing

### Linux (Wine / Proton)

Unzip the release, then run `install.sh` for the prefix the game uses:

```sh
WINEPREFIX=~/Games/foo ./install.sh                  # every program in the prefix
WINEPREFIX=~/Games/foo ./install.sh --app game.exe   # only game.exe; the rest keep Wine's dsound
```

It copies `dsound.dll` into the prefix's `syswow64` (64-bit prefix) or `system32` (32-bit prefix), keeping Wine's own copy, sets the `dsound=native,builtin` override, and writes a default `C:\windows\reAL.ini`.

- **Proton:** use the game's prefix, `.../steamapps/compatdata/<appid>/pfx`.
- **After a Wine or Proton update,** run it again: updating the prefix puts Wine's `dsound.dll` back.
- **By hand, for one game:** put `dsound.dll` next to the game's exe and run the game with `WINEDLLOVERRIDES=dsound=n,b` (on Steam: `WINEDLLOVERRIDES=dsound=n,b %command%` in the launch options).

### Windows

Put `dsound.dll` next to the game's exe. Don't replace the one in `System32` or `SysWOW64`.

> **Games that create DirectSound through COM** (`CoCreateInstance`; Hot Wheels: Beat That!, for one) load Windows' own `dsound.dll` and never see the one next to them. For those, set the two paths in `tools/dsound-com-redirect.reg` to your `dsound.dll` and double-click it. It points DirectSound's COM classes at reAL for your Windows user, so it also applies to any other 32-bit program of yours that does the same (few do). It doesn't apply to programs run as administrator. `tools/dsound-com-redirect-undo.reg` removes it.

### The configurator

`reALcfg.exe` from the release does the installing for you, on Windows and under Wine. Keep it in a folder with reAL's `dsound.dll` and `winmm.dll`: those are the ones it installs.

It speaks English, Brazilian Portuguese, Spanish, French, German, Italian, Polish, Russian, Japanese, Chinese (Simplified and Traditional) and Arabic. It starts in Windows' language, and the box at its top changes it. Something reads wrong in yours? Corrections are welcome: every text is in `config/lang.h`, each language under the English.

- **Games:** add a game's exe to the list, then *Install reAL* copies `dsound.dll` into its folder (and `winmm.dll`, with the box ticked, for [waveOut games](#waveout-games) for a MIDI game that never loads `dsound.dll`, and for one that uses A3D); *Uninstall* takes them out again. A `dsound.dll` (or `winmm.dll`) the game had of its own is set aside as `dsound.dll.reAL-backup` and put back. Under Wine it also sets the game's DLL overrides, and removes those it set; an override that was there already is left as it is. The list says which reAL each game has, and the one beside the configurator where that differs (*Install reAL* puts that one in). Below it are the settings a game may need otherwise than the rest (Buffers, Duration and the output buffer among them); *Kept in* says where they go: the `reAL.ini` in the game's folder, or a `[game.exe]` section of your own `%APPDATA%\reAL\reAL.ini` for a folder you can't write to. For a few games known to need something (Midnight Club 2, Nerf Arena Blast, Unreal, Unreal Tournament, Pajama Sam 2), *Fill in what it needs* sets the fields, for you to save and install. Under them, read-only, is what reAL also takes for that game from elsewhere: a `[game.exe]` section of the other ini files, keys of its `reAL.ini` outside `[default]`, and ALchemy's `dsound.ini` beside reAL's DLL. 64-bit games are refused: reAL is 32-bit, as ALchemy is.
- **Sound, reDM, reAL:** all of reAL's [settings](#settings), for every game. They are kept in `%APPDATA%\reAL\reAL.ini`, with only what differs from what holds without that file written (reAL's defaults, or `C:\windows\reAL.ini` where that sets something). A number or rate reAL would not take as typed (out of its range, or not a number) is pointed out and nothing is saved.
- **reAL** also has the two registrations that are the Windows user's and not one game's: DirectSound made through COM pointed at reAL (what `tools/dsound-com-redirect.reg` does by hand; Windows only), and `reDM.dll` registered as DirectMusic's server (see [DirectMusic](#directmusic-redm); Windows asks for administrator rights for this one). Both point at the DLLs beside the configurator: undo them before moving or deleting that folder, and register `reDM.dll` again after putting a newer reAL there.

The game's folder has to be writable: for a game under `Program Files`, run the configurator as administrator. If that administrator is another account than yours, the list of games, the settings for every game and the COM redirect are that account's, not yours; the DLLs and the game's own `reAL.ini` are the game's either way. It reads and writes the `[default]` section of an ini file: keys a hand-written machine or user file has outside any section are reAL's to read but do not show, and what reaches one game from a `[game.exe]` section, from its `reAL.ini` outside `[default]` or from a `dsound.ini` shows on the Games page, read-only. It follows the system's colours, a dark scheme under Wine included, and sizes itself for the screen's scale.

### waveOut games

Some games never use DirectSound and play through Windows' waveOut functions instead (Pajama Sam 2, for one). For those, `winmm.dll` from the release goes next to the game's exe as well; it loads reAL and plays the game's waveOut sound through it.

- **Wine / Proton:** `WINEPREFIX=~/Games/foo ./install.sh --winmm /path/to/game.exe` installs reAL into the prefix, copies `winmm.dll` next to the game (one the game has of its own is kept as `winmm.dll.reAL-backup`) and sets the game's `winmm` and `dsound` overrides to `native,builtin`. By hand: copy both DLLs next to the exe and run it with `WINEDLLOVERRIDES="winmm,dsound=n,b"`.
- **Wine / Proton, for every game in a prefix:** `WINEPREFIX=~/Games/foo ./install.sh --winmm` (no game named) puts reAL's `winmm.dll` in the prefix's system directory in place of Wine's, keeps Wine's beside it as `winmm.dll.wine`, and sets the prefix's `winmm` and `dsound` overrides to `native,builtin`. Nothing goes next to the games. Run it again after a Wine upgrade, as for `dsound.dll`. Copying reAL's `winmm.dll` over the system one by hand does not work: it needs Wine's beside it under that name.
- **Windows:** copy `winmm.dll` and `dsound.dll` next to the game's exe. (Never over the one in the Windows folder.)

### Checking it works

Set `log=1` in `reAL.ini` and start the game. `reAL.log` appears next to the game's exe, and its first line names reAL's version and build.

## Uninstalling

- **Wine / Proton:** `WINEPREFIX=~/Games/foo ./install.sh --uninstall` puts Wine's `dsound.dll` (and `winmm.dll`, if `--winmm` replaced it) back and removes the global `native,builtin` overrides. Per-game overrides made with `--app` or `--winmm` stay, but fall back to Wine's DLLs. Delete any `winmm.dll` you put next to a game, and give a `winmm.dll.reAL-backup` there its name back.
- **With the configurator:** pick the game and *Uninstall*; on the reAL page, *Undo* and *Unregister* if you used those. Its list of games and the settings for every game are in `%APPDATA%\reAL`; delete that folder to leave nothing behind.
- **Windows:** delete `dsound.dll` (and `winmm.dll`, if you added it) from the game's folder. If you used the COM redirect, run `dsound-com-redirect-undo.reg`. If you registered `reDM.dll` (see [DirectMusic](#directmusic-redm)), run `regsvr32 /u` on it.
- You can also delete `reAL.ini`, `reAL.log` and `reAL_hrtf.bin`.

---

## What it does

reAL has two halves in one DLL. The DirectSound side is the ALchemy reimplementation, and **reDM** is its own DirectMusic, a port of Windows XP's, switched on with `redm=true`. Both are complete.

ALchemy has two engines. On Creative X-Fi and Audigy cards it translates DirectSound to OpenAL. Everywhere else, Wine included, it runs Creative's own software renderer straight to WASAPI: HRTF, CMSS-3D, the "HRvb" reverb and all the EAX 4 effects. That second engine is the sound reAL recreates, so reAL is **its own mixer playing through WASAPI**, not another OpenAL wrapper. [`docs/alchemy-re-notes.md`](docs/alchemy-re-notes.md) has the details.

### DirectSound

- **All of DirectSound 8:**
  - buffers in PCM (8, 16, 24 and 32-bit), float and WAVE_FORMAT_EXTENSIBLE, 1 to 8 channels;
  - looping and one-shot sounds, Lock / Unlock, position notifications, duplicate buffers;
  - volume, pan and frequency, with a 32-tap windowed-sinc resampler;
  - smoothed volume changes and declicked position jumps;
  - ALchemy's output limiter: a mix that goes above full scale is turned down for as long as it does, not cut off flat;
  - writing to the primary buffer (DSSCL_WRITEPRIMARY), as Windows' DirectSound does.
- **Hardware 3D voices:** reAL reports hardware-accelerated buffers, as ALchemy does, so games turn on their best sound options.
- **Answers as Windows does:** reAL has been compared with Windows 7's DirectSound over thousands of random call sequences. Where Windows accepts a call, so does reAL; where ALchemy is more lenient than Windows, reAL keeps ALchemy's behaviour. The differences kept on purpose are listed in [`docs/STATUS.md`](docs/STATUS.md#kept-different-on-purpose).
- **Capture and full duplex** are passed to the system's DirectSound. In a Wine prefix `install.sh` points `realdsound=` at Wine's own `dsound.dll`, which it keeps as `dsound.dll.wine`, so games can record there too.

### EAX

- **EAX 1.0, 2.0 and 3.0:** ALchemy's own reverb, its property handling and its per-sound model (direct, room, obstruction, occlusion, exclusion, roll-off, air absorption), checked bit for bit against ALchemy.
- **EAX 4.0:** the context, four effect slots with a reverb engine each, per-sound sends, and all 12 effects: reverb, AGC compressor, autowah, chorus, distortion, echo, equalizer, flanger, frequency shifter, pitch shifter, ring modulator and vocal morpher. The 11 non-reverb effects are ported from ALchemy's, and match it to better than 160 dB as a slot runs them.
- **EAX 5.0** isn't supported, on purpose: games used it through OpenAL, which OpenAL Soft covers. reAL reports it unsupported, so games fall back to EAX 4.

### 3D audio and speakers

- **DirectSound 3D:** listener and sounds, deferred settings, cones, distances, and Doppler with ALchemy's formula.
- **HRTF on headphones,** from the built-in KU100 set, a SOFA file or a `reAL_hrtf.bin` (see [HRTF data](#hrtf-data)). Off by default.
- **3D sounds of any channel count** are accepted, as ALchemy accepts them, and play as their mono mix while positioned.
- **Speakers:** stereo, headphones, quad, 5.1 and 7.1, from Windows' speaker setup or `speakers=`. ALchemy's layouts, its channel converter for multichannel sounds (the LFE goes to the fronts through its bass limiter), and its 3D panning across the speakers.
- **CMSS-3D** (`cmss=on`, off by default as in ALchemy): ALchemy's stereo-to-surround upmixer for music, ambience and videos. On quad, 5.1 and 7.1 it moves centred sound to the centre speaker and ambience to the rears and sides; on stereo speakers and headphones it virtualizes the rear pair. It matches ALchemy to better than −80 dB.

### DirectSound effects

- **SetFX:** Gargle, Echo, ParamEq, Chorus, Flanger, Distortion, Compressor, Waves reverb and I3DL2 reverb, as bit-exact ports of Microsoft's own effects. Their checks and placement match Windows 7's DirectSound.

### DirectMusic (reDM)

`redm=true` makes reAL answer for DirectMusic itself. It needs nothing from Microsoft except the General MIDI collection, and `gmdls=` can point at another DLS file or a SoundFont instead.

- **What's covered:**
  - the loader with its cache, containers and MIDI files;
  - segments and all their tracks: sequence, band, tempo, time signature, SysEx, wave, marker, lyrics, triggers and parameter control;
  - the performance, with transitions, loops, notifications and tool graphs;
  - the DLS synth, with the Waves reverb;
  - audiopaths and their configurations;
  - ports, buffers and clocks, including the older DirectX 6 and 7 ways of driving them;
  - styles, chord maps and the composer;
  - scripts: AudioVBScript, VBScript, JScript and the script track.
- **Checked against Microsoft's DLLs:** test programs run against both and their output is compared line by line, and offline captures are compared event by event.
- **When reAL takes over:** when the game loads `dsound.dll`, which nearly every game does before its music starts. For a game that creates DirectMusic first, copy `dsound.dll` to `reDM.dll` and register it with `regsvr32` (under Wine, `wine regsvr32`). Games with `redm=true` get reDM, and every other program is handed to the DirectMusic registered before.

### MIDI music

`midi=true` adds a "reDM GM Synth" output and makes it the MIDI mapper, for games that play General MIDI through Windows' MIDI functions (Claw, for one). The music plays through reAL with the same GM collection. It sounds as Microsoft's GS Wavetable Synth does on Windows Vista and later; `midisynth=xp` makes it sound as on Windows XP, whose synth is 6 dB louder, has no reverb even with `midireverb=true`, lets a note released at once ring on and copies of a note struck together overlap for up to 46 ms, and is resampled as XP did it, a little brighter at the top. It plays the music 46 ms later than `vista`, as it needs XP's blocks' notes before it plays them; XP's synth was late too. It plays only Microsoft's own `gm.dls`, the set XP's synth was made for: a `gmdls=` naming a copy of it is used, another file is passed over (the log says so) for the system's `gm.dls`, and without one the MIDI music has no instruments. DirectMusic (reDM) still takes `gmdls=` as it is. With `fixes=false` its loud music clips as XP's did: it goes round the output limiter and is cut off at full scale.

### waveOut

With reAL's `winmm.dll` next to the game, the game's waveOut sound plays through reAL's mixer, alongside everything else it plays, about 30 ms behind the game. reAL keeps the timing of a device with no latency, so a game that resets its sound to write its mix again from its own clock (Pajama Sam 2 does this ten times a second) plays on smoothly, where Wine's output drops a little at every reset and crackles. Its callbacks come from a thread of reAL's, as on Windows XP, which avoids the hangs some old games have on Windows 10 and 11. Compressed formats (ADPCM, µ-law, MP3: whatever Windows has a codec for) are decoded and play the same way; `waveout=pcm` leaves those to Windows' own winmm. The midiOut, MIDI stream and MCI calls still go to Windows' winmm, where `midi=true` catches them as before.

For other wrappers: `winmm.dll` also loads, as the game starts, any DLL beside it that exports `void WINAPI WinmmProxyAttach(void)` (under that plain name, not a decorated one such as `_WinmmProxyAttach@0` or `WinmmProxyAttach@0`: export it with a `.def` file), and calls it. That lets a DirectDraw or GDI layer come into a game that never loads it; one the game loads itself is left alone. Only DLLs with that export are loaded. It is called inside Windows' loader lock, so it should do no more than a DllMain may, such as installing hooks; waveOut, MIDI and MCI calls made there go to Windows' own winmm, not reAL.

### Where reAL differs from ALchemy

reAL fixes what ALchemy gets wrong:

- **Cleaner sound:**
  - no ~11 kHz cut on the output;
  - a windowed-sinc resampler for every rate. ALchemy's is clean for sounds of 22.05 and 44.1 kHz, but 11 kHz ones and any that are pitched go through a simple cubic first: a 4 kHz tone in an 11 kHz sound loses 2 dB and gets a mirror image 12 dB below it. Everything it resamples is also 0.5 to 2 dB quieter. `resampler=alchemy` gives ALchemy's, `resampler=linear` plain linear interpolation. Games with 11 kHz sounds (Nerf Arena Blast) seem duller with sinc, as those sounds have nothing above 5.5 kHz and linear's images are gone: set `resampler=bright` for such a game to have them back (sinc for what the sound has, and linear's images above it, for sounds of 11 kHz and below), or `linear`.
- **EAX fixes:**
  - EAX 3 reverb panned hard right goes to the right speakers (ALchemy swaps two of its slots, so it lands in the front speaker);
  - setting EAX 3 air absorption back to 0 takes effect;
  - an EAX 4 reverb loaded through ALLPARAMETERS starts from the default room (ALchemy leaves whatever was in its memory, mostly zeros, which breaks F.E.A.R.'s extra reverb slot);
  - a 3D sound with its 3D turned off plays as a plain stereo one, with all of its EAX (ALchemy plays it in mono on every speaker at once, the subwoofer too, and muffles an occluded one without making it quieter);
  - the flanger's default delay is the SDK's 0.002 s (ALchemy: 0.0002).
- **EAX 4 effect bugs fixed:**
  - what a game sets before the first sound is heard counts: ALchemy's distortion plays its defaults instead, and its echo can miss one of two delays set together;
  - the frequency shifter's right side and the flanger's phase work (ALchemy gives both sides the left one);
  - the frequency shifter shifts by the frequency asked for, not twice it;
  - the pitch shifter plays forwards (ALchemy's comes out reversed in ~20 ms chunks);
  - the AGC compressor keeps its look-ahead after being switched off and on;
  - the vocal morpher's reset no longer zeroes a formant;
  - the chorus and flanger work at 192 kHz;
  - the vocal morpher stays stable below 44.1 kHz (there a high formant tuned up made its filters overflow to inf/NaN);
  - a slot's volume is applied after the effect.
- **`fixes`** (on by default): where ALchemy lets through something harmful, reAL refuses a zero 3D distance, as Windows does, and keeps a runaway Doppler shift or volume out of the mix. The output limiter lets nothing through above full scale and turns every speaker down together (ALchemy's lets a sudden loud peak through to be clipped, and limits each speaker on its own, which moves a sound towards the quieter one). It also fixes flaws in Microsoft's DirectSound effects, and gives a game that writes the primary buffer itself a play cursor that moves smoothly instead of in 10 ms steps. The sound also moves to a device that becomes Windows' default while the game runs, as with Windows' DirectSound; ALchemy stays on the old one. `fixes=false` behaves as ALchemy and Microsoft's DirectSound do.

reDM fixes Microsoft's DirectMusic bugs the same way; `REDM_NOFIXES` in the environment turns those off. [`docs/HISTORY.md`](docs/HISTORY.md#directmusic-redm-and-midi) has the details.

---

## Settings

reAL reads `reAL.ini` from these places, later ones winning:

1. `C:\windows\reAL.ini` (in a Wine prefix, `drive_c/windows/reAL.ini`), for every game on the machine;
2. `%APPDATA%\reAL\reAL.ini`, the user's own, which needs no administrator to write (the configurator keeps the settings for every game there);
3. the `[game.exe]` sections of those two, so that what they hold for one game is not undone by the user's settings for all;
4. `dsound.ini` next to `dsound.dll`, in ALchemy's format;
5. `reAL.ini` in the game's folder;
6. the file named by the `REAL_INI` environment variable.

Keys in `[default]` apply to every game, and a `[game.exe]` section overrides them for that game. [`reAL.ini.example`](reAL.ini.example) explains every key. The common ones:

| Setting | What it does |
|---|---|
| `log` | `0` off, `1` info, `2` API calls, `3` everything (very verbose). With `1` or more, refused calls are logged too. |
| `redm` | `true` uses reDM, reAL's own DirectMusic. (`music` before 2.0, still understood.) |
| `gmdls` | Another DLS file or SoundFont (`.sf2`) for reDM's instruments. A Linux path works under Wine. MIDI with `midisynth=xp` takes only Microsoft's `gm.dls` (a copy of it named here is fine). |
| `midi` | `true` plays the game's MIDI music through reDM's GM synth. `midisynth=` (`vista`, the default: as Windows Vista and later; `xp`: as Windows XP), `midirate=` (default `22050`; `auto` renders at the output's rate, unresampled, and follows it if the game changes its format) and `midireverb=` (default `false`, as Windows' MIDI synth has no reverb; `true` sends the music through reDM's Waves reverb) adjust it. Instruments are loaded as the music first uses them, so a large SoundFont isn't held in memory twice. |
| `waveout` | With reAL's `winmm.dll` next to the game: `true` (default) plays the game's waveOut sound through reAL, `pcm` only its uncompressed streams, `false` leaves it to Windows' (or Wine's). |
| `a3d` | `true` answers games that ask for Aureal's A3D, 1.x or 2.0, and plays their A3D sounds through reAL. Off by default: turn it on per game, since a game with both A3D and EAX may then use A3D in place of EAX. (A program that loads neither `dsound.dll` nor `winmm.dll` needs a copy of reAL's `dsound.dll` named `a3dapi.dll`, or `a3d.dll` for A3D 1.x.) It needs reAL's `winmm.dll` next to the game as well, so that reAL is there when the game looks for A3D. Positions and, with 2.0, occlusion (walls muffling what is behind them) and reflections (echoes off the walls). An `a3d.dll` in the game's folder can stay; for a game that wants one and has none, copy `dsound.dll` as `a3d.dll`. |
| `a3dreflections` | How loud A3D's reflections are, in per cent of what A3D makes them: `100` (default), `0` for none, up to `200`. |
| `speakers` | `auto` (Windows' setup), `stereo`, `headphones`, `quad`, `5.1` or `7.1`. |
| `cmss`, `cmssintensity` | CMSS-3D upmixing of stereo sounds, and its rear level (`-100`, the most, to `99`, next to none; `0` is ALchemy's default). |
| `hrtf` | `auto` (default: a `reAL_hrtf.bin` or `reAL_hrtf.sofa` if there is one, otherwise panning), `builtin` (SADIE II's KU100 dummy head), a path to a SOFA file or a `reAL_hrtf.bin` (a Linux path works under Wine), or `off`. |
| `resampler` | `sinc` (default), `bright` (sinc, but sounds of 11 kHz and below get linear's false treble above their own), `linear`, or `alchemy` (as ALchemy does it). The `midi=true` synth's music is always resampled with `sinc`, as Windows' audio engine does with its MIDI synth: ALchemy never played it. |
| `fixes` | `false` behaves as ALchemy. |
| `outbits` | `16`: reAL's output stream is 16-bit, converted by reAL with dither (as any 16-bit output is by default), where it is normally float and the sound server converts. For a sound card that runs at 16 bits under Wine (PulseAudio's default): quiet sounds and the tails of fades keep their shape. `dither=false` turns the dither off. |
| `latency` | WASAPI buffer length in ms; `0` uses ALchemy's `buffers` × `duration` / 2. |
| `outrate` | The output's sample rate: `device` (default, the device's own), `game` (the game's primary format when it is 44100 or 48000 Hz) or a rate in Hz. Sounds at that rate play without resampling; under PipeWire, the device switches to it when its `allowed-rates` include it. |
| `buffers`, `duration`, `maxvoicecount`, `disabledirectmusic` | ALchemy's own keys, with the same meaning and limits. |
| `enabled`, `realdsound` | `enabled=false` hands everything to the DirectSound named by `realdsound=`. |

**Environment variables:** `REAL_LOG=0`–`3` overrides `log`, `REAL_INI` names an extra ini file, `REAL_NOFIXES` is `fixes=false`, and `REDM_NOFIXES` turns off reDM's fixes.

## Files reAL uses

| File | |
|---|---|
| `dsound.dll` | reAL itself. |
| `winmm.dll` | For [waveOut games](#waveout-games) and those that use A3D (`a3d=true`): next to the game's exe, it loads reAL, in time for A3D, and passes it the game's waveOut calls. |
| `reAL.ini` | Settings (see [Settings](#settings)). |
| `dsound.ini` | ALchemy's settings file, if you have one next to the DLL. |
| `reAL.log` | Next to the game's exe, with `log=1` or more; `logfile=` puts it elsewhere. Send it with any bug report. |
| `reAL_hrtf.bin`, `reAL_hrtf.sofa` | HRTF filters, next to `dsound.dll` or in the Windows folder. |
| `gm.dls` | DirectMusic's instruments, for reDM: the system's, or the one named by `gmdls=`. |
| `reDM.dll` | Only if you registered reAL as DirectMusic's server (a copy of `dsound.dll`). |

## Troubleshooting

- **Nothing changes, and `log=1` writes no `reAL.log`:** reAL isn't being loaded.
  - Under Wine: run `install.sh` again (a Wine or Proton update puts Wine's DLL back), or check the `dsound=n,b` override.
  - On Windows: the game may create DirectSound through COM; use the COM redirect (see [Installing](#windows)). The redirect doesn't apply to games run as administrator.
- **A game misbehaves or crashes:** set `log=1` and look for `refused:` lines in `reAL.log`. Each one is a DirectSound call reAL turned down, with its arguments and where in the game it came from. A game seldom expects a call that works on Windows to fail, so these are the first place to look. Please report problems with the log.
- **Midnight Club 2 (Miles Sound System):** the game's Miles Sound System audio is bugged and needs [MC2FrameFix](https://github.com/PlayNeth/MC2FrameFix) to work properly.
- **Midnight Club 2 stops at the intro with "Unsupported backbuffer format":** that is its saved video mode, not reAL. Delete `options.cfg` (the game's own settings) and start it again.
- **No DirectMusic music:** set `redm=true` for that game. If the game creates DirectMusic before loading `dsound.dll`, register `reDM.dll` (see [DirectMusic](#directmusic-redm)). The log says which GM collection was loaded; if none was found, set `gmdls=`.
- **Microsoft's DirectMusic under Wine** (`winetricks directmusic`) needs two private DirectSound interfaces that Wine's dsound lacks. reAL passes them to the real dsound, so point `realdsound=` at Microsoft's `dsound.dll` for those games, or use reDM instead.
- **No MIDI music** in an older game: try `midi=true`.
- **Crackling or stutter:** raise `latency=`, or `buffers` / `duration` for that game.
- **Unreal / Unreal Gold, a low rumble and scratches with `Use3dHardware=True`:** in its hardware 3D mode the game plays a loud low-frequency loop, which its software mode does not. ALchemy sounds the same, so reAL keeps it. Set `Use3dHardware=False` in the `[Galaxy.GalaxyAudioSubsystem]` section of `Unreal.ini`: the game then mixes and pans its sounds itself, without DirectSound 3D or EAX.
- **To compare with ALchemy:** `fixes=false` and `resampler=alchemy`.

## HRTF data

reAL can render 3D sounds on stereo speakers and headphones through per-direction filters, as ALchemy does on both. Without them a 3D sound is panned at ALchemy's level for its direction, but without ALchemy's tone colour. The filters come from one of three places:

- **The built-in set:** `hrtf=builtin` in `reAL.ini`. It is the Neumann KU100 dummy head of the [SADIE II database](https://www.york.ac.uk/sadie-project/database.html) (University of York, 2018), diffuse-field equalised: 752 directions from straight below to straight above, set to the same loudness as ALchemy's HRTF. It isn't ALchemy's sound, but it needs no measurement. It is off by default, because the default stays what ALchemy without HRTF data sounds like.
- **A SOFA file:** the standard format (AES69) HRTF measurements are published in, such as those of the SADIE, ARI, LISTEN, CIPIC and FABIAN databases or of your own head. Name it with `hrtf=<path>` (a Linux path works under Wine), or call it `reAL_hrtf.sofa` and put it next to `dsound.dll` or in the Windows folder. reAL takes the impulse responses at one distance, keeps the file's rings of directions, up to 144 a ring (or samples any other layout onto rings 10° apart), makes each response a delay and 64 taps of minimum phase, as for the built-in set, and sets it to the same loudness. The log names the file and how many directions it holds, or why it wasn't used.
- **A `reAL_hrtf.bin`:** next to `dsound.dll` or in the Windows folder, or named by `hrtf=<path>`. It is used whenever it is there (`hrtf=auto`, the default). The file isn't included: build it from a measurement of the implementation you want to match, such as your own ALchemy install. The tools are in the release's `tools` folder:

```
hrtfprobe.exe                                   # on Windows: plays and records itself -> hrtfprobe.wav / .txt
python3 tools/hrtf_extract.py hrtfprobe.wav hrtfprobe.txt measured.npz
python3 tools/hrtf_build.py measured.npz reAL_hrtf.bin
```

Measured against ALchemy: a median difference of 1.1 % (−39 dB) over 133 directions, with ear levels within 0.1 dB.

The comparison kit's `run9.bat` makes the same measurement (97 directions) with `levelprobe.exe clicks`:

```
python3 tools/clicks_to_npz.py ALchemy.f32 ALchemy-clicks.txt measured.npz
python3 tools/hrtf_build.py measured.npz reAL_hrtf.bin
```

To hear the sets before choosing one, put headphones on and press "Listen and compare..." under the configurator's HRTF setting, or run `listen.exe` from the release's `tools` folder: it plays a sound that moves around you and switches between the built-in set, no HRTF and any SOFA files you add, by name or as a blind test. Its other mode does the same for CMSS-3D: stereo music or a WAV of yours, with it off, on and at its strongest.

`hrtf=off` turns HRTF off either way. `tools/hrtf_sadie.py` regenerates the built-in set (`src/hrtf_ku100_data.h`) from [SADIE II](https://zenodo.org/records/12092466)'s `D1_48K_24bit_256tap_FIR_SOFA.sofa`.

## Building from source

Releases are built with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) 20261202, its **msvcrt** build:

```sh
# unpack llvm-mingw-20261202-msvcrt-<host>.tar.xz from its releases, then put its bin in PATH or:
export LLVM_MINGW=/path/to/llvm-mingw-20261202-msvcrt-<host>
./build.sh              # -> build/dsound.dll, the tracers, the test programs, and runs the native unit tests
```

Run again, it builds only what has changed (`./build.sh clean` for everything), several files at a time (`JOBS=` to set how
many).

Not its UCRT build: that one takes the math functions (`powf`, `exp2f`, `sin`...) from the system's UCRT, so
reAL's sound would depend on the Windows or Wine running it, and Wine 9.0's 32-bit UCRT gets `exp2` wrong and has
no `powf`. The msvcrt build links mingw-w64's own math into the DLLs, as Zig's builds did theirs (all but `acos`,
`log10`, `sinh` and `tan`, which come from msvcrt.dll).

Without llvm-mingw, `build.sh` takes a MinGW-w64 gcc from PATH, and without that Zig 0.17 (`pip install ziglang`),
which built 2.2.0 and before. `CC=... ./build.sh` names another compiler.

`tests/suite.sh` tests a build with everything there is: see [docs/TESTING.md](docs/TESTING.md).

---

## For developers

### Repo layout

```
src/        the DLL (C11, Win32 COM by hand)
  dsound.c, buffer*.c  IDirectSound8; buffers: creation (buffer.c), IDirectSoundBuffer8 and notifications
                       (buffer8.c), 3D buffers and listener (buffer3d.c), property sets and EAX (bufferprop.c)
  device.c             the WASAPI output thread
  mixcore.*            the platform-independent voice mixer (unit tested natively)
  spatial.*            the DirectSound 3D model (distance, cones, Doppler)
  eax*.c, alrv*.c      EAX 1-4 and ALchemy's reverb; eax4dsp.* the 11 non-reverb EAX 4 effects
  speakers.c, cmss3.c, virt.c, hrtf.c   speaker layouts, CMSS-3D, virtualizers, HRTF
  hrtf_builtin.c, hrtf_ku100_data.h     the built-in HRTF set (SADIE II's KU100)
  hrtf_sofa.c, sofa/                    SOFA files (libmysofa's reader, BSD licence)
  waveout.c, wavecore.c                 waveOut through reAL (with winmm/, the winmm.dll proxy)
  midihook.c, midistream.c, midimci.c   `midi=true`: reDM's MIDI device in winmm's midiOut, MIDI streams, MCI
  fx.c, dsfx.c, i3dl2.c                 DirectSound effects (SetFX)
  a3d.c, a3dwalk.c, echo.c              Aureal A3D 2.0 over reAL's own buffers (`a3d=true`), and the echoes of its
                                        reflections
  a3d1.c, a3dlaw.c                      A3D 1.x, and the rules both have
  refused.c            the log of refused calls
  music/               reDM: engine (dm*.c), synth (msynth.c), DLS / SoundFont, COM layer (dmcom*.c)
config/     reALcfg, the configurator (plain Win32), and its texts in twelve languages (lang.h)
tests/      native unit tests, and test programs run under Wine (comcmp.sh and fuzzcmp.py compare them with
            Microsoft's DLLs)
tools/      RE helpers (pe.py, rtti.py), re/ (ALchemy's code run in an emulator: the ground-truth captures
            the native tests compare with; see re/README.md), dmgt (drives Microsoft's DirectMusic offline),
            listen/ (listen.exe: HRTF sets, CMSS-3D, builds and settings compared by ear), sty/ (style, chord map
            and segment test cases), dsfx/ and i3dl2/ (effect comparisons), hrtf_*.py,
            dsound-com-redirect*.reg, mkicon.py and mklogo.py (the configurator's icon and the README's wordmark)
tracer/     dstrace, the DirectSound API tracer
dmtrace/    dmtrace, the DirectMusic API tracer (gen.py generates its wrappers from the MinGW headers)
docs/       STATUS.md (the current state and what's open), HISTORY.md (how each part got there), TESTING.md (how to
            run the tests), RE notes, vtables.json (every ALchemy class and vtable), logo*.png (the wordmark)
```

[`docs/TESTING.md`](docs/TESTING.md) describes how each part is tested against the originals.

### dstrace: DirectSound API tracer

`build/tracer/dsound.dll` sits in front of another `dsound.dll` and logs every call the game makes and what came back, including the raw values of every EAX property. This is how reference traces are taken from ALchemy, whose software engine has no call logging of its own.

```
game dir/
  dsound.dll            <- build/tracer/dsound.dll
  alchemy_dsound.dll    <- ALchemy's dsound.dll, renamed
  dstrace.ini           (optional) target=alchemy_dsound.dll  level=1|2
```

Run with `WINEDLLOVERRIDES=dsound=n,b`. The output is `dstrace.log` next to the game's exe. `level=2` adds the per-frame calls (Lock, Unlock, GetCurrentPosition, GetStatus, AddRef, Release).

### dmtrace: DirectMusic API tracer

Logs what a game asks DirectMusic to do (it's how reDM started). DirectMusic is a set of COM classes, so dmtrace is installed as their server for the current user instead of going into the game's folder:

1. `./build.sh` builds it as `build/dmtrace/dmtrace.dll`, with `dmtest.exe` and `test.mid` beside it. Put `dmtrace.dll` somewhere permanent, such as `C:\dmtrace\`.
2. Run `regsvr32 C:\dmtrace\dmtrace.dll`. No administrator rights are needed: it only writes to `HKCU\Software\Classes\CLSID`, so Windows' own registration is untouched. (Under Wine, whose COM ignores per-user classes, it also redirects the machine-wide entries and keeps the originals to restore.)
3. Run the game, not as administrator. The log is `dmtrace.log` next to the game's exe.
4. `regsvr32 /u C:\dmtrace\dmtrace.dll` uninstalls it.

`dmtrace.ini` next to the DLL: `level=1` (the game's calls), `2` (also AddRef / Release, GetTime, GetParam and similar), `3` (also DirectMusic's internal calls); `target_dir=` loads the DirectMusic DLLs from another folder. `dmtest.exe` plays `test.mid` through DirectMusic as a smoke test.

---

## How reAL is made

reAL is developed with AI assistance, and I'd rather say so plainly. AI is used for the reverse engineering (reading ALchemy's and Microsoft's disassembly) and for writing a good part of the code. I direct the work, review the changes and test them, and nothing ships just because it compiles.

What keeps it honest is that every part is checked against the originals:

- **ALchemy:** ALchemy's own code is run in an emulator (`tools/re`) and reAL's output is compared against it. The EAX 4 effects, the reverb and EAX 1–4 property handling match sample for sample or bit for bit, and with `fixes=false` ALchemy's bugs are reproduced too. ALchemy's DLL isn't in the repo; you supply your own to run the comparisons.
- **Microsoft:** DirectSound and DirectMusic behaviour is compared call for call against Microsoft's own DLLs under Wine, in a regression suite of nearly 100 tests that runs on every release.
- **Safety:** a native AddressSanitizer + UBSan suite, fuzzing against ALchemy, and an independent review pass on top of my own before each release.
- **Games:** real games, and your reports. One person can't test every game that uses these APIs, so issues are welcome.

[`docs/TESTING.md`](docs/TESTING.md) has the tests and how to run them, and [`docs/HISTORY.md`](docs/HISTORY.md) what they found.

---

## License

MIT, see [`LICENSE`](LICENSE). A personal project; ALchemy is © Creative Technology. This repository contains no Creative or Microsoft binaries. Parts of the code were written or translated from the disassembly of their DLLs, and those files say so.

SOFA files are read with [libmysofa](https://github.com/hoene/libmysofa)'s reader, © 2016-2017 Symonics GmbH, Christian Hoene, BSD licence: its notice is in [`src/sofa/LICENSE`](src/sofa/LICENSE).

The built-in HRTF set is derived from the [SADIE II database](https://www.york.ac.uk/sadie-project/database.html), © 2018 University of York, Apache License 2.0: C. Armstrong, L. Thresh, D. Murphy and G. Kearney, "A Perceptual Evaluation of Individual and Non-Individual HRTFs: A Case Study of the SADIE II Database", Applied Sciences 8(11), 2018. Its notice, what was changed and the licence are in [`LICENSE-HRTF`](LICENSE-HRTF).
