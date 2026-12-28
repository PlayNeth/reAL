#!/usr/bin/env python3
"""xpmid.py <out.mid> [all]: a General MIDI file for runxp.bat, 24 seconds: notes of sixteen instruments, drums, then the volume,
expression, pan, pitch bend, modulation, sustain and sixty-four notes at once, a second or so each, so that Windows XP's
synthesizer (swmidi.sys) recorded can be compared with midisynth=xp.  all: another, 95 seconds: every instrument, every drum, the
other drum sets and banks, velocities, long and short notes, tunings and bend ranges, the pressures, the resets, GS and GM."""
import struct, sys

ev = []                                                 # (ms, bytes)
def note(t, ch, k, v, ms):
    ev.append((t, bytes((0x90 | ch, k, v)))); ev.append((t + ms, bytes((0x80 | ch, k, 0))))
def cc(t, ch, c, v): ev.append((t, bytes((0xb0 | ch, c, v))))

def vlq(n):
    b = [n & 127]
    while n > 127: n >>= 7; b.append(n & 127 | 128)
    return bytes(reversed(b))
def some():
    for i, p in enumerate((0, 6, 11, 19, 25, 30, 33, 40, 48, 52, 56, 65, 73, 80, 88, 114)):
        ev.append((i * 500, bytes((0xc0, p))))
        note(i * 500 + 20, 0, 60, 100, 400)
    for i, k in enumerate((36, 38, 42, 46, 49, 51, 45, 56)):
        note(8000 + i * 250, 9, k, 110, 100)
    ev.append((10000, bytes((0xc1, 48))))                   # strings, held, with everything moved
    t = 10000
    for c, values in ((7, (100, 64, 32, 127, 100)), (11, (127, 64, 32, 100, 127)), (10, (64, 0, 127, 64)), (1, (0, 64, 127, 0))):
        note(t + 20, 1, 67, 100, 1400)
        for i, v in enumerate(values): cc(t + 20 + i * 280, 1, c, v)
        t += 1600
    note(t + 20, 1, 67, 100, 1400)
    for i in range(29): ev.append((t + 20 + i * 48, struct.pack("BBB", 0xe1, 0, (64 + (i * 8 if i < 8 else 120 - i * 8 if i < 22 else i * 8 - 224)) & 127)))
    ev.append((t + 1460, bytes((0xe1, 0, 64))))
    t += 1600
    cc(t, 0, 64, 127); ev.append((t, bytes((0xc0, 0))))     # the pedal
    for i in range(6): note(t + 20 + i * 100, 0, 60 + 2 * i, 90, 50)
    cc(t + 1400, 0, 64, 0)
    t += 1700
    for i in range(64): note(t + i * 8, 2 + i % 6, 36 + i, 100, 1200)

def rpn(t, ch, h, l, v): cc(t, ch, 101, h); cc(t, ch, 100, l); cc(t, ch, 6, v)
def every():
    t = 0
    for p in range(128):
        ev.append((t, bytes((0xc0, p)))); note(t + 10, 0, 60, 100, 300); t += 400
    for k in range(27, 88): note(t, 9, k, 100, 80); t += 200
    for kit in (8, 16, 24, 25, 32, 40, 48, 56):         # (other sets: heard only if the collection has them)
        ev.append((t, bytes((0xc9, kit))))
        for i, k in enumerate((36, 38, 42)): note(t + 20 + i * 120, 9, k, 100, 80)
        t += 400
    ev.append((t, bytes((0xc9, 0))))
    for bank in (1, 8):                                 # a bank there isn't, and one GS has
        cc(t, 0, 0, bank); ev.append((t, bytes((0xc0, 4)))); note(t + 20, 0, 60, 100, 400); t += 500
    cc(t, 0, 0, 0); ev.append((t, bytes((0xc0, 0))))
    for v in (1, 16, 32, 64, 96, 127): note(t + 20, 0, 60, v, 250); t += 350
    for k in (0, 12, 24, 108, 120, 127): note(t + 20, 0, k, 100, 250); t += 350
    ev.append((t, bytes((0xc0, 19))))                   # an organ: tuned, bent
    for what, v in (((0, 1), 32), ((0, 1), 64), ((0, 2), 62), ((0, 2), 64)):
        rpn(t, 0, what[0], what[1], v); note(t + 20, 0, 60, 100, 350); t += 450
    for span in (2, 12, 24):
        rpn(t, 0, 0, 0, span); note(t + 20, 0, 60, 100, 700)
        ev.append((t + 250, bytes((0xe0, 127, 127)))); ev.append((t + 500, bytes((0xe0, 0, 0)))); ev.append((t + 750, bytes((0xe0, 0, 64)))); t += 850
    rpn(t, 0, 0, 0, 2)
    note(t + 20, 0, 60, 100, 1200); ev.append((t + 400, bytes((0xd0, 127)))); ev.append((t + 800, bytes((0xa0, 60, 127)))); t += 1400
    for c in (120, 123, 121):                           # all sound off, all notes off, the controllers reset
        cc(t, 0, 7, 60); note(t + 20, 0, 60, 100, 900); cc(t + 400, 0, c, 0); note(t + 1000, 0, 64, 100, 300); t += 1500
    cc(t, 0, 91, 127); note(t + 20, 0, 60, 100, 200); t += 900       # (reverb, chorus: sends)
    cc(t, 0, 91, 0); cc(t, 0, 93, 127); note(t + 20, 0, 60, 100, 200); t += 900
    for sysex in (b"\x7e\x7f\x09\x01\xf7", b"\x41\x10\x42\x12\x40\x00\x7f\x00\x41\xf7", b"\x7f\x7f\x04\x01\x00\x20\xf7"):   # GM on, GS reset, master volume
        ev.append((t, b"\xf0" + vlq(len(sysex)) + sysex)); note(t + 200, 0, 60, 100, 400); t += 800

(every if "all" in sys.argv[2:] else some)()
ev.sort(key=lambda e: (e[0], e[1][0] & 0xf0 != 0x80))
out, at = b"\0\xff\x51\x03" + (500000).to_bytes(3, "big"), 0
for ms, e in ev:                                        # (500 ticks a beat at 120 beats a minute: a tick is a ms)
    out += vlq(ms - at) + e; at = ms
out += vlq(1500) + b"\xff\x2f\0"
open(sys.argv[1], "wb").write(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 500) + b"MTrk" + struct.pack(">I", len(out)) + out)
