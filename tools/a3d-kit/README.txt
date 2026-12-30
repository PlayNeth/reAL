A3D test: Aureal's own driver in 86Box (or on a real card), to compare reAL's A3D with

In the emulated PC: Windows 98, a Pentium II or faster, the Aureal Vortex 2 with its driver installed.

Before
- Aureal's control panel: equalizer flat, no other effect. (The test sets headphones itself, and puts back what was set.)
- Windows 98's volume: leave it as the driver set it, and leave it alone between runs.
- 86Box: sound gain at 0 dB, any register trace or diagnostic log of the card off (they cause skips).
- 86Box's status bar should stay at 100% speed. If it doesn't, pick a slower processor.
- On your PC: the output at 48000 Hz if it can be set, no effects on it, and nothing else playing.

First, each time something about the emulated card or its driver changes: CHECK.BAT on the CD, fifteen seconds. Three noises
from the right must be heard. With only one the card's own 3D is silent, and the rest would be as well.

Steps
1. Mount A3DKIT.ISO as the CD and A3DOUT.IMG as the 1.44 MB floppy (not write-protected).
   Copy a3dapi.dll onto the floppy first: Aureal's driver does not bring that DLL, games do (Unreal, Nerf Arena Blast, Half-Life).
   Without it only A3D 1.x is tried.
2. In Windows 98, open the CD in My Computer and start RUN.BAT. It copies itself to C:\A3DKIT.
3. When it says so, start the recording on your PC: record.bat on Windows, sh record.sh on Linux.
   Then press a key in Windows 98. A white window comes up; if nothing starts, click in it once, then leave the mouse alone.
   It takes two minutes; you hear a tone, noise, clicks, and Aureal's jingle near the end.
4. When it is done, stop the recording: Enter on Windows, Ctrl+C on Linux.

Send back: A3DOUT.IMG and a3d.wav.

RUN2.BAT on the CD is a second recording, of three minutes: the echoes, and A3D 1.x step by step. The same steps, with RUN2.BAT in
place of RUN.BAT.
RUN3.BAT is a third: echoes from all round and of several walls, coming and going, and the rest of A3D 1.x.
RUN4.BAT is a fourth, of three minutes: what the A3D SDK's manual says and the others have not tried.

A program that crashes there says something too: close its message and let the rest go on.
There is nothing of Aureal's in here.

For the developer: build98.sh builds the two programs (tests/a3dtest.c, tests/a3d1test.c), pack.sh the kit, look.py
tells whether a recording is whole and what it holds, and fit.py takes A3D's rules from it.
