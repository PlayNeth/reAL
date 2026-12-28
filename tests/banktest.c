/* banktest - which bank Windows' MIDI synthesizer plays a program from: two programs on banks that have them and banks that
 * don't, chosen by controller 0 and 32, as it starts, after GM on, a GS reset and XG on; drum kits too.  One note each, 0.6 s
 * apart, to be recorded (kitrun's rec); what each is goes to the output with its time.  banktest [device]
 * banktest again [device]: what of a song's settings is left after midiOutReset and after the device was closed and opened, a
 * stream on it too; two handles at once; and a held note as either comes.  tools/alchemy-kit/banks.py reads both */
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef BANK_NODSOUND
#include <dsound.h>
#endif

static HMIDIOUT h;
static DWORD t0;
static void m(int st, int a, int b) { midiOutShortMsg(h, (DWORD)(st | a << 8 | b << 16)); }
static void sysex(const char *s, UINT n)
{
    MIDIHDR d;
    memset(&d, 0, sizeof(d));
    d.lpData = (LPSTR)s; d.dwBufferLength = d.dwBytesRecorded = n;
    midiOutPrepareHeader(h, &d, sizeof(d));
    const MMRESULT r = midiOutLongMsg(h, &d, sizeof(d));
    for (int i = 0; i < 1000 && !r && !(d.dwFlags & MHDR_DONE); i++) Sleep(1);
    midiOutUnprepareHeader(h, &d, sizeof(d));
    printf("sysex %u\n", r);
}
static void note(const char *what, int ch, int key)
{
    timeBeginPeriod(1);
    while ((GetTickCount() - t0) % 600 > 20) Sleep(1);
    printf("%6lu ms %s\n", GetTickCount() - t0, what);
    m(0x90 | ch, key, 100); Sleep(350); m(0x80 | ch, key, 0);
    Sleep(100);
}
static const char GS[] = "\xf0\x41\x10\x42\x12\x40\x00\x7f\x00\x41\xf7";
static void reopen(UINT dev)
{
    const MMRESULT c = midiOutClose(h), o = midiOutOpen(&h, dev, 0, 0, 0);
    printf("close %u, open %u\n", c, o);
}
static void again(UINT dev)
{
    static const char *const by[] = { "midiOutReset", "close and open" };
    /* a song's: program 38, a quiet channel, on the left, bent up, a drum kit; then the note a new one would play */
    note("lead-in: program 99", 0, 60);     /* (the first can be recorded late) */
    note("new: program 0", 0, 60); note("new: kit 0", 9, 38);
    for (int k = 0; k < 2; k++) {
        char w[96];
#define UNDO() do { if (k) reopen(dev); else printf("reset %u\n", midiOutReset(h)); Sleep(120); } while (0)
#define SAY(...) snprintf(w, sizeof(w), __VA_ARGS__)
        static const struct { const char *what; int st, a, b, ch, key; } s[] = {
            { "program 38", 0xc0, 38, 0, 0, 60 }, { "volume 40", 0xb0, 7, 40, 0, 60 }, { "pan 0", 0xb0, 10, 0, 0, 60 },
            { "bend up", 0xe0, 0, 127, 0, 60 }, { "expression 40", 0xb0, 11, 40, 0, 60 }, { "kit 25", 0xc9, 25, 0, 9, 38 } };
        for (unsigned i = 0; i < sizeof(s) / sizeof(*s); i++) {
            m(s[i].st, s[i].a, s[i].b); Sleep(120);
            SAY("%s, before: %s", s[i].what, s[i].ch ? "kit 0" : "program 0"); note(w, s[i].ch, s[i].key);
            UNDO();
            SAY("%s, after %s: %s", s[i].what, by[k], s[i].ch ? "kit 0" : "program 0"); note(w, s[i].ch, s[i].key);
            m(0xc0, 0, 0); m(0xb0, 7, 100); m(0xb0, 10, 64); m(0xe0, 0, 64); m(0xb0, 11, 127); m(0xc9, 0, 0); Sleep(120);
        }
        /* a GS reset: does a bank count afterwards? */
        sysex(GS, 11); Sleep(100); UNDO();
        m(0xb0, 0, 8); m(0xc0, 4, 0); Sleep(120);
        SAY("GS reset, %s, then bank 8: program 0", by[k]); note(w, 0, 60);
        m(0xb0, 0, 0); m(0xc0, 4, 0); Sleep(120);
        SAY("GS reset, %s, then bank 0: program 0", by[k]); note(w, 0, 60);
        sysex("\xf0\x7e\x7f\x09\x01\xf7", 6); Sleep(120);
        /* a held note (an organ's) as it comes, 0.2 s in */
        m(0xc0, 19, 0); Sleep(120);
        while ((GetTickCount() - t0) % 600 > 20) Sleep(1);
        printf("%6lu ms held, then %s at once: program 19\n", GetTickCount() - t0, by[k]);
        m(0x90, 60, 100); Sleep(5); UNDO(); Sleep(400);
        m(0x80, 60, 0); m(0xc0, 0, 0); Sleep(120);
    }
    HMIDIOUT h1 = h, h2 = NULL;
    const MMRESULT two = midiOutOpen(&h2, dev, 0, 0, 0);
    printf("a second handle %u\n", two);
    if (!two) {
        h = h2; m(0xc0, 38, 0); Sleep(120); note("the second, program 38: program 0", 0, 60);
        h = h1; note("the first, as the second has program 38: program 0", 0, 60);
        printf("close %u\n", midiOutClose(h2));
        note("the first, once it is closed: program 0", 0, 60);
    }
    /* a stream (midiStreamOpen) after a song's settings */
    m(0xc0, 38, 0); Sleep(100); midiOutClose(h);
    HMIDISTRM st = NULL;
    UINT id = dev;
    const MMRESULT so = midiStreamOpen(&st, &id, 1, 0, 0, 0);
    printf("stream %u\n", so);
    if (!so) { h = (HMIDIOUT)st; Sleep(300); note("a stream after a song: program 0", 0, 60); midiStreamClose(st); }
    if (midiOutOpen(&h, dev, 0, 0, 0)) exit(1);
}
int main(int argc, char **argv)
{
    const int two = argc > 1 && !strcmp(argv[1], "again");
    if (two) { argc--; argv++; }
#ifndef BANK_NODSOUND
    void *volatile keep = (void *)DirectSoundCreate; (void)keep;    /* (reAL beside it is loaded) */
#endif
    static const struct { const char *name, *msg; UINT n; } mode[] = {
        { "as it starts", NULL, 0 }, { "GM on", "\xf0\x7e\x7f\x09\x01\xf7", 6 }, { "GS reset", "\xf0\x41\x10\x42\x12\x40\x00\x7f\x00\x41\xf7", 11 },
        { "XG on", "\xf0\x43\x10\x4c\x00\x00\x7e\x00\xf7", 9 }, { "GM on again", "\xf0\x7e\x7f\x09\x01\xf7", 6 } };
    /* (gm.dls has program 4 in bank 8 and not in 1 or 5, program 38 in bank 1 and not in 5; kit 8, not 5) */
    static const struct { int prog, msb, lsb; } b[] = { { 4, 0, 0 }, { 4, 8, 0 }, { 4, 1, 0 }, { 4, 0, 8 }, { 4, 0, 1 }, { 38, 0, 0 }, { 38, 1, 0 }, { 38, 5, 0 }, { 38, 0, 1 }, { 4, 0, 0 } };
    char w[96];
    const UINT dev = argc > 1 ? (UINT)atoi(argv[1]) : MIDI_MAPPER;
    const MMRESULT r = midiOutOpen(&h, dev, 0, 0, 0);
    printf("open %u\n", r);
    if (r) return 1;
    Sleep(1000);
    t0 = GetTickCount();
    if (two) again(dev);
    else for (unsigned k = 0; k < sizeof(mode) / sizeof(*mode); k++) {
        if (mode[k].msg) { sysex(mode[k].msg, mode[k].n); Sleep(100); }
        for (unsigned i = 0; i < sizeof(b) / sizeof(*b); i++) {
            m(0xb0, 0, b[i].msb); m(0xb0, 32, b[i].lsb); m(0xc0, b[i].prog, 0);
            Sleep(120);
            snprintf(w, sizeof(w), "%s: program %d bank %d/%d", mode[k].name, b[i].prog, b[i].msb, b[i].lsb);
            note(w, 0, b[i].prog == 4 ? 60 : 36);
        }
        for (int d = 0; d < 3; d++) {
            const int kit = d == 0 ? 0 : d == 1 ? 25 : 5;
            m(0xc9, kit, 0); Sleep(120);
            snprintf(w, sizeof(w), "%s: kit %d", mode[k].name, kit);
            note(w, 9, 38);
        }
    }
    Sleep(300);
    midiOutReset(h); midiOutClose(h);
    printf("done\n");
    return 0;
}
