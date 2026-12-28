reAL / ALchemy comparison kit
=============================

This runs the same thousands of DirectSound and EAX calls twice on your PC, once through ALchemy's dsound.dll and once
through reAL's, and saves every answer. Comparing the two shows every place where reAL answers differently from
ALchemy. Nothing is installed and nothing outside this folder is changed.

Run it on a Windows PC where ALchemy works (its software engine, as games get it there).

1. Unpack the whole kit into a folder of its own, for example C:\alchemy-kit.
2. Copy ALchemy's dsound.dll into the ALchemy folder inside it (the one games get from ALchemy).
3. Close games and anything else using sound, so the runs aren't disturbed.
4. Double-click run.bat. It takes about 10 minutes. You may hear short bursts of noise or clicks.
   If Windows SmartScreen warns about run.bat or dsfuzz.exe: "More info", then "Run anyway".
5. When it says Done, send results.zip.

What it does: dsfuzz.exe makes DirectSound objects and buffers and calls their methods with values from the edges
(odd sizes, limit values, infinite floats, EAX properties of every version and size), printing what each call
returns. Windows loads the dsound.dll that sits next to the program, so the copy in the ALchemy folder runs under
ALchemy and the copy in the reAL folder under reAL. results\system.txt notes your Windows version, sound device
and which ALchemy dsound.dll was used. The reAL in the kit runs with fixes=false (reAL.ini), so it's compared as
ALchemy's twin.

If a run crashes or hangs, dsfuzz.exe notes it in the results and the script goes on with the next batch.

More passes, if asked for them:
- run2.bat runs the same calls one seed per process, so a crash loses one seed and not 25. It takes an hour or more
  and writes results2.zip.
- run3.bat runs alprobe.exe, DirectSound and EAX case by case, in a few minutes, and writes results3.zip.
- run4.bat runs applyprobe.exe under ALchemy, reAL and Windows' own DirectSound: a tone through a 3D buffer, moved
  away with each dwApply value, the level the speakers get recorded (the default output's loopback). Leave the
  volume up and nothing else playing; it takes about three minutes and writes results4.zip.
- run5.bat runs levelprobe.exe the same way: how loud a tone comes out on each channel for 2D buffers at several
  pans and 3D buffers in several places, about two minutes, results5.zip.
- run6.bat runs levelprobe.exe noise: pink noise, 3D every 15 degrees around and at five elevations, each channel's
  level in three bands, about three minutes, results6.zip.
- run7.bat runs levelprobe.exe near: pink noise from a 3D buffer at the listener's own position (head-relative at
  0,0,0, the usual way to play a sound "nowhere"), inside the minimum distance, and from a stereo 3D buffer; then
  applyprobe.exe cross: whether a deferred 3D change is applied by an immediate set of something else, by SetVolume
  or by Stop and Play. About four minutes, results7.zip.
- run8.bat runs levelprobe.exe noise (each band's level at every angle), applyprobe.exe cross (with another
  buffer's Play and Stop) and the noise again after asking DirectSound for headphones. About eight minutes,
  results8.zip.
- run9.bat runs levelprobe.exe clicks: one sample from each of about a hundred directions, what the speakers get
  written to a file for each dsound.dll (a few MB each); then the noise after asking the same DirectSound object for
  headphones. About six minutes, results9.zip.
- run10.bat needs no surround speakers: spkprobe.exe gives ALchemy a quad, 5.1 and 7.1 output of its own and
  measures what each speaker is sent, and what EAX does to sounds with 3D off. Then it runs reAL's comparison
  tests under Microsoft's own DirectMusic and DirectSound, as this Windows has them. The Microsoft folder has to
  have the tests and no dsound.dll, and the files they play: what tools/sty/cases.py makes, two of them again as
  bells1.sgt and fe_hard_04.sgt, and tools/mkdls.py's collection as bells.dls and fe_hard.dls. About half an hour,
  results10.zip.
- run11.bat runs eaxprobe.exe under ALchemy: how loud each sound and its reverb come out for every EAX property, with
  distance and cones, every environment, EAX 4's effects and slots, Doppler, volumes, many sounds at once, and how
  long changes take. Its output is one of its own, so nothing should be heard. About 20 minutes, results11.zip.
- run12.bat runs dsprobe.exe under ALchemy: DirectSound without EAX (sample rates and formats, pitch, how sounds begin,
  end and loop, distances and cones, sounds in motion, overload, writing into a playing sound, the cursors, hardware
  buffers, focus, the primary buffer), on more speaker layouts and output rates; then eaxprobe.exe for what run11.bat
  left out (surround, the other reverb properties, which sounds reach the reverb, EAX changing as a sound plays). A part
  of it runs with reAL, whose reAL.ini has fixes=false and resampler=alchemy, and the last minute plays tones through
  waveOut in the formats this Windows has codecs for. About an hour and a half, results12.zip.
- run13.bat: which banks Windows' MIDI synthesizer plays programs from (banktest.exe, recorded; banks.py reads it), and
  dsprobe.exe's loudness and output rates again, which run12.bat's version didn't repeat exactly. 6 minutes, results13.zip.
- run14.bat: what is left of a song in Windows' MIDI synthesizer after midiOutReset and after the device was closed and
  opened (banktest.exe again, recorded). A minute, results14.zip; no other DLL is needed.
- runxp.bat is for a Windows XP PC, without ALchemy: reAL's comparison tests under XP's own DirectMusic and DirectSound,
  call by call, and its MIDI synthesizer and DirectMusic recorded from "Stereo Mix". The programs in its XP folder have to
  be marked for XP first (forxp.py), with the files of run10.bat's Microsoft folder and xp.mid and xpall.mid (xpmid.py), and
  sound.dls (tools/mkdls.py sound.dls whole) with the segments of tools/sty/cases.py. About 40 minutes, the folder resultsxp.
- dmcheck.exe, by itself, says which of Microsoft's DirectMusic a Windows has (dmcheck.txt).
Each pass writes its own folder and zip, so running one doesn't touch another's results.
