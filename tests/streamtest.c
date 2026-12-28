/* streamtest: midiStream on the MIDI mapper (reDM GM Synth with midi=true): two buffers, 480 PPQN, a tempo
 * change with MEVT_F_CALLBACK, position polling, pause / restart, stop, close.  Expected notes: C4 at 0 ms (500 ms
 * long), E4 at 500 ms (250 ms, tempo doubled), G4 at 750 ms, C5 after a 300 ms pause at ~1300 ms.
 * "streamtest close": the stream closed from a callback, with another callback of the same moment and a buffer to come:
 * both buffers come back before MOM_CLOSE, nothing after it, and what is queued meanwhile is refused.
 * "streamtest stopped": closed from the first of the callbacks that a midiStreamStop, and then a midiOutReset, sends: all
 * three buffers come back, before MOM_CLOSE. */
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <stdio.h>
#include <string.h>
static volatile LONG n_open, n_done, n_pos, n_close;
static void CALLBACK cb(HMIDIOUT h, UINT m, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
    if (m == MOM_OPEN) InterlockedIncrement(&n_open);
    if (m == MOM_DONE) InterlockedIncrement(&n_done);
    if (m == MOM_POSITIONCB) { InterlockedIncrement(&n_pos); printf("  POSITIONCB at offset %lu\n", ((MIDIHDR *)p1)->dwOffset); }
    if (m == MOM_CLOSE) InterlockedIncrement(&n_close);
}
static DWORD *ev(DWORD *p, DWORD delta, DWORD e) { *p++ = delta; *p++ = 0; *p++ = e; return p; }
static void pos(HMIDISTRM h, const char *what)
{
    MMTIME t = { TIME_MS }, k = { TIME_TICKS };
    midiStreamPosition(h, &t, sizeof(t)); midiStreamPosition(h, &k, sizeof(k));
    printf("%-14s ms %5lu ticks %5lu  done %ld\n", what, t.u.ms, k.u.ticks, n_done);
}
static MIDIHDR c1, c2;
static volatile LONG n_after;
static MMRESULT r_close = 99, r_again = 99, r_out = 99;
static void CALLBACK cb_close(HMIDIOUT h, UINT m, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
    if (n_close) InterlockedIncrement(&n_after);
    if (m == MOM_POSITIONCB) r_close = midiStreamClose((HMIDISTRM)h);
    if (m == MOM_DONE) {
        InterlockedIncrement(&n_done);
        if ((MIDIHDR *)p1 == &c2) {
            r_out = midiStreamOut((HMIDISTRM)h, &c2, sizeof(c2));
            r_again = midiStreamClose((HMIDISTRM)h);
        }
    }
    if (m == MOM_CLOSE) InterlockedIncrement(&n_close);
}
static int close_from_callback(void)
{
    HMIDISTRM h; UINT dev = MIDI_MAPPER;
    if (midiStreamOpen(&h, &dev, 1, (DWORD_PTR)cb_close, 0, CALLBACK_FUNCTION)) { printf("no stream\n"); return 1; }
    static DWORD b1[3], b2[3];
    ev(b1, 0, (MEVT_NOP << 24) | MEVT_F_CALLBACK);          /* (its callback and the buffer's MOM_DONE together) */
    ev(b2, 4800, MEVT_NOP << 24);
    c1 = (MIDIHDR){ (LPSTR)b1, sizeof(b1), sizeof(b1) };
    c2 = (MIDIHDR){ (LPSTR)b2, sizeof(b2), sizeof(b2) };
    midiOutPrepareHeader((HMIDIOUT)h, &c1, sizeof(c1)); midiOutPrepareHeader((HMIDIOUT)h, &c2, sizeof(c2));
    midiStreamOut(h, &c1, sizeof(c1)); midiStreamOut(h, &c2, sizeof(c2));
    midiStreamRestart(h);
    for (int i = 0; i < 300 && !n_close; i++) Sleep(10);
    Sleep(300);
    printf("closed from a callback: close %u, done %ld, after the close %ld, queued meanwhile %u, closed again %u, still queued %d\n",
           r_close, n_done, n_after, r_out, r_again, (c1.dwFlags | c2.dwFlags) & MHDR_INQUEUE ? 1 : 0);
    return 0;
}
static void CALLBACK cb_stopped(HMIDIOUT h, UINT m, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
    if (n_close) InterlockedIncrement(&n_after);
    if (m == MOM_DONE && InterlockedIncrement(&n_done) == 1) r_close = midiStreamClose((HMIDISTRM)h);
    if (m == MOM_DONE && (inst != 1234 || !(((MIDIHDR *)p1)->dwFlags & MHDR_DONE))) InterlockedIncrement(&n_after);
    if (m == MOM_CLOSE) InterlockedIncrement(&n_close);
}
static int close_when_stopped(void)
{
    static DWORD b[3][3];
    static MIDIHDR c[3];
    int bad = 0;
    for (int k = 0; k < 200; k++) {
        HMIDISTRM h; UINT dev = MIDI_MAPPER;
        n_done = n_close = n_after = 0; r_close = 99;
        if (midiStreamOpen(&h, &dev, 1, (DWORD_PTR)cb_stopped, 1234, CALLBACK_FUNCTION)) { printf("no stream\n"); return 1; }
        for (int i = 0; i < 3; i++) {
            ev(b[i], 48000, MEVT_NOP << 24);
            c[i] = (MIDIHDR){ (LPSTR)b[i], sizeof(b[i]), sizeof(b[i]) };
            midiOutPrepareHeader((HMIDIOUT)h, &c[i], sizeof(c[i]));
            midiStreamOut(h, &c[i], sizeof(c[i]));
        }
        midiStreamRestart(h);
        const MMRESULT r = k & 1 ? midiOutReset((HMIDIOUT)h) : midiStreamStop(h);
        for (int i = 0; i < 300 && (!n_close || n_done < 3); i++) Sleep(1);
        if (r || r_close || n_done != 3 || n_close != 1 || n_after) {
            bad++;
            printf("%d: %s %u, close %u, done %ld, closed %ld, wrong %ld\n", k, k & 1 ? "reset" : "stop", r, r_close, n_done, n_close, n_after);
        }
    }
    printf("closed as it is stopped: %d wrong\n", bad);
    return bad != 0;
}
int main(int argc, char **argv)
{
    void *volatile keep = (void *)DirectSoundCreate; (void)keep;
    if (argc > 1 && !strcmp(argv[1], "stopped")) return close_when_stopped();
    if (argc > 1 && !strcmp(argv[1], "close")) return close_from_callback();
    HMIDISTRM h; UINT dev = MIDI_MAPPER;
    MMRESULT r = midiStreamOpen(&h, &dev, 1, (DWORD_PTR)cb, 0, CALLBACK_FUNCTION);
    printf("open %u dev %u\n", r, dev);
    if (r) return 1;
    MIDIPROPTIMEDIV td = { sizeof(td), 480 };
    printf("timediv set %u\n", midiStreamProperty(h, (LPBYTE)&td, MIDIPROP_SET | MIDIPROP_TIMEDIV));
    static DWORD b1[64], b2[64];
    DWORD *p = b1;
    p = ev(p, 0, MEVT_SHORTMSG << 24 | 0x00c0);           /* program 0 */
    p = ev(p, 0, MEVT_SHORTMSG << 24 | 0x643c90);         /* C4 on */
    p = ev(p, 480, MEVT_SHORTMSG << 24 | 0x003c80);       /* off after a quarter (500 ms) */
    p = ev(p, 0, (MEVT_TEMPO << 24) | MEVT_F_CALLBACK | 250000);   /* tempo x2 */
    p = ev(p, 0, MEVT_SHORTMSG << 24 | 0x644090);         /* E4 */
    p = ev(p, 480, MEVT_SHORTMSG << 24 | 0x004080);       /* off after a quarter (250 ms) */
    MIDIHDR h1 = { (LPSTR)b1, sizeof(b1), (DWORD)((BYTE *)p - (BYTE *)b1) };
    p = b2;
    p = ev(p, 0, MEVT_SHORTMSG << 24 | 0x644390);         /* G4 */
    p = ev(p, 480, MEVT_SHORTMSG << 24 | 0x004380);
    p = ev(p, 0, MEVT_SHORTMSG << 24 | 0x644890);         /* C5 (after the pause) */
    p = ev(p, 480, MEVT_SHORTMSG << 24 | 0x004880);
    MIDIHDR h2 = { (LPSTR)b2, sizeof(b2), (DWORD)((BYTE *)p - (BYTE *)b2) };
    printf("prepare %u %u\n", midiOutPrepareHeader((HMIDIOUT)h, &h1, sizeof(h1)), midiOutPrepareHeader((HMIDIOUT)h, &h2, sizeof(h2)));
    printf("out %u %u\n", midiStreamOut(h, &h1, sizeof(h1)), midiStreamOut(h, &h2, sizeof(h2)));
    pos(h, "before restart");
    Sleep(100);
    pos(h, "paused 100ms");
    midiStreamRestart(h);
    Sleep(250); pos(h, "250 ms");
    Sleep(500); pos(h, "750 ms");
    Sleep(200); pos(h, "950 ms");
    midiStreamPause(h);
    Sleep(300); pos(h, "paused 300");
    midiStreamRestart(h);
    Sleep(500); pos(h, "after resume");
    printf("buffers done %ld (2), flags %lx %lx\n", n_done, h1.dwFlags, h2.dwFlags);
    midiStreamStop(h);
    pos(h, "stopped");
    midiOutUnprepareHeader((HMIDIOUT)h, &h1, sizeof(h1)); midiOutUnprepareHeader((HMIDIOUT)h, &h2, sizeof(h2));
    printf("close %u\n", midiStreamClose(h));
    printf("callbacks: open %ld done %ld positioncb %ld close %ld\n", n_open, n_done, n_pos, n_close);
    return 0;
}
