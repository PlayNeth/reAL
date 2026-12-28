/* banktest - which bank Windows' MIDI synthesizer plays a program from: two programs on banks that have them and banks that
 * don't, chosen by controller 0 and 32, as it starts, after GM on, a GS reset and XG on; drum kits too.  One note each, 0.6 s
 * apart, to be recorded (kitrun's rec); what each is goes to the output with its time.  banktest [device] */
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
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
int main(int argc, char **argv)
{
#ifndef BANK_NODSOUND
    void *volatile keep = (void *)DirectSoundCreate; (void)keep;    /* (reAL beside it is loaded) */
#endif
    static const struct { const char *name, *msg; UINT n; } mode[] = {
        { "as it starts", NULL, 0 }, { "GM on", "\xf0\x7e\x7f\x09\x01\xf7", 6 }, { "GS reset", "\xf0\x41\x10\x42\x12\x40\x00\x7f\x00\x41\xf7", 11 },
        { "XG on", "\xf0\x43\x10\x4c\x00\x00\x7e\x00\xf7", 9 }, { "GM on again", "\xf0\x7e\x7f\x09\x01\xf7", 6 } };
    /* (gm.dls has program 4 in bank 8 and not in 1 or 5, program 38 in bank 1 and not in 5; kit 8, not 5) */
    static const struct { int prog, msb, lsb; } b[] = { { 4, 0, 0 }, { 4, 8, 0 }, { 4, 1, 0 }, { 4, 0, 8 }, { 4, 0, 1 }, { 38, 0, 0 }, { 38, 1, 0 }, { 38, 5, 0 }, { 38, 0, 1 }, { 4, 0, 0 } };
    char w[96];
    const MMRESULT r = midiOutOpen(&h, argc > 1 ? (UINT)atoi(argv[1]) : MIDI_MAPPER, 0, 0, 0);
    printf("open %u\n", r);
    if (r) return 1;
    Sleep(1000);
    t0 = GetTickCount();
    for (unsigned k = 0; k < sizeof(mode) / sizeof(*mode); k++) {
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
