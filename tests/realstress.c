/* realstress - everything reAL does, all at once, for as long as it is told: a game's sound and worse.
 *
 *   realstress.exe [minutes] [soak] [seed=N] [voices=N] [threads=N] [only=ds,eax,music,a3d,wave,midi] [cycle=SECONDS] [log:file]
 *
 * 5 minutes, 96 voices, 4 threads and all the parts unless told otherwise.  It goes beside reAL's dsound.dll and winmm.dll
 * and a reAL.ini with a3d=true, redm=true and midi=true, on Windows or under Wine, and needs no other file: its songs are
 * MIDI files it makes itself, in %TEMP% and in memory.
 *
 *   ds      voices of every kind made, copied, played, changed, written to and let go of by several threads; streams refilled
 *           when their notifications come; the listener moved 60 times a second, deferred; effects; a second DirectSound
 *           object that comes and goes and, once a round, takes the primary buffer (every other sound is lost and restored)
 *   eax     EAX 1 to 4: rooms, sources, slots and their effects changed while all that plays
 *   music   DirectMusic: songs loaded, played, changed and let go of by two threads
 *   a3d     A3D 2.0: sources, walls, lists, a Flush 60 times a second, sources let go of by another thread; A3D 1.x
 *   wave    three waveOut streams, reset, paused, closed and opened again
 *   midi    notes on two MIDI outputs, and a MIDI stream
 *
 * It goes round and round: everything is made, used for `cycle` seconds (12) and let go of; then, with nothing left of its
 * own, it looks at what the process still holds.  What grows from round to round is a leak.  Meanwhile it watches for:
 *   calls that fail         but for the answers that are right at that moment, each told once and counted
 *   hangs                   a thread that has not moved for 10 s: exit code 3, with where it is
 *   crashes                 exit code 4, with where
 *   the mixer stopping      the position of one long sound against the clock, 100 times a second
 *   what does not come back notifications, waveOut's and midiStream's buffers
 * soak: for long runs, a night's.  Beside the rounds some of each part is made once and plays from the beginning to the end, as in
 * a game that is left on: loops, a stream, a song that repeats for ever, A3D sources, a waveOut and a MIDI stream, each looked
 * at all the time (does it still play, and is it where the clock says?).  The clocks reAL reads are set so that they run over (the PC
 * on for 49.7 days) a minute after the start.  What is kept is told every ten minutes, and the longer the run, the
 * less may have grown in it.  Nobody takes the primary buffer then: it would stop what is to play on.
 * The last line is "realstress: ok" (exit code 0) or "realstress: FAILED (why)" (1).
 *
 * What it does is chosen by the seed, which it prints: the choices are made afresh from it for every thread, round and frame,
 * so that one thread running late does not change what the others choose.  When it all happens is the system's business. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <dsound.h>
#include <dmusici.h>
#include <dmerror.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "a3dcall.h"

typedef unsigned long long u64;
enum { DS = 1, EAX = 2, MUSIC = 4, A3D = 8, WAVE = 16, MIDI = 32, ALL = 63 };
static const char *const s_part[6] = { "ds", "eax", "music", "a3d", "wave", "midi" };
static int g_parts = ALL, g_served, g_voices = 96, g_workers = 4;
static double g_minutes = 5, g_cycle_s = 12;
static u64 g_seed;
static volatile LONG g_stop, g_quit;    /* this round ends; all of it does */
static volatile LONG g_end;             /* what plays from the beginning to the end ends */
static int g_soak;
static int g_round;
static HMODULE g_real;                  /* reAL's dsound.dll */
#define HANG_MS 10000

/* ------------------------------------------------------------------ the clock, and what is said */
static double s_hz;
static double ms_now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)t.QuadPart * 1000 / s_hz; }
static double g_t0;
static HANDLE s_out, s_log = INVALID_HANDLE_VALUE;
static volatile LONG s_over;            /* the end has been told: nothing is a hang any more, and nobody but the thread that */
static DWORD s_teller;                  /* told it says anything after it (a crash is not to be followed by "ok") */
/* (straight to the file: a thread that crashed or hangs may have the C library's lock) */
static void say(const char *fmt, ...)
{
    char b[1024];
    DWORD n;
    va_list ap;
    if (s_over && GetCurrentThreadId() != s_teller) Sleep(INFINITE);
    va_start(ap, fmt); int k = _vsnprintf(b, sizeof(b) - 1, fmt, ap); va_end(ap);
    if (k < 0) k = sizeof(b) - 1;
    WriteFile(s_out, b, k, &n, NULL);
    if (s_log != INVALID_HANDLE_VALUE) WriteFile(s_log, b, k, &n, NULL);
}
static const char *at_time(char *b) { const int s = (int)((ms_now() - g_t0) / 1000); sprintf(b, "[%2d:%02d]", s / 60, s % 60); return b; }

/* why it failed: the first few reasons */
static CRITICAL_SECTION s_cs;
static char s_why[6][200];
static int s_nwhy;
static void fail(const char *fmt, ...)
{
    char b[200], t[16];
    va_list ap;
    va_start(ap, fmt); _vsnprintf(b, sizeof(b) - 1, fmt, ap); va_end(ap);
    b[sizeof(b) - 1] = 0;
    EnterCriticalSection(&s_cs);
    int k = 0;
    while (k < s_nwhy && k < 6 && strcmp(s_why[k], b)) k++;
    const BOOL isnew = k == s_nwhy || k == 6;
    if (k < 6 && k == s_nwhy) strcpy(s_why[k], b);
    if (isnew) s_nwhy++;
    const BOOL tell = isnew && s_nwhy <= 40;
    LeaveCriticalSection(&s_cs);
    if (tell) say("%s FAULT: %s\n", at_time(t), b);
}

/* ------------------------------------------------------------------ the threads, and every call they make */
typedef struct thr {
    int part;
    const char *name;
    void (*fn)(struct thr *);
    int id;
    HANDLE h;
    volatile LONG alive;
    int lasts;                          /* from the beginning to the end (soak), not for a round */
    volatile DWORD beat;                /* when it last moved */
    const char *volatile call;          /* the call it is in, or NULL */
    const char *volatile last;          /* the one before */
    volatile LONG calls;
    u64 rng;
    unsigned frame;
    double next;
} thr;
static thr s_thr[80];
static int s_nthr, s_nlast;             /* (the main one, those that last, the round's) */
static DWORD s_tls;
static thr *self(void) { return TlsGetValue(s_tls); }
static const char *part_of(const thr *t)
{
    for (int k = 0; k < 6; k++) if (t->part == 1 << k) return s_part[k];
    return "base";
}

/* the choices */
static unsigned rnd(thr *t) { t->rng ^= t->rng << 13; t->rng ^= t->rng >> 7; t->rng ^= t->rng << 17; return (unsigned)(t->rng >> 16); }
static int rn(thr *t, int n) { return n > 0 ? (int)(rnd(t) % (unsigned)n) : 0; }
static float rf(thr *t, float lo, float hi) { return lo + (hi - lo) * (float)(rnd(t) % 10001) / 10000; }
#define ONE_IN(t, n) (rn(t, n) == 0)
#define PICK(t, a) ((a)[rn(t, sizeof(a) / sizeof((a)[0]))])
static void reseed(thr *t)
{
    u64 x = g_seed + 0x9e3779b97f4a7c15ull * (1 + t->frame) + 0xbf58476d1ce4e5b9ull * (u64)(t->id + 1) + 0x94d049bb133111ebull * (u64)(g_round + 1);
    x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ull; x ^= x >> 27; x *= 0x94d049bb133111ebull; x ^= x >> 31;
    t->rng = x ? x : 1;
}
static BOOL over(const thr *t) { return t->lasts ? g_end : g_stop; }
/* the next frame of a thread that does something every `ms`: FALSE when the round is over */
static BOOL next_frame(thr *t, double ms)
{
    const double now = ms_now();
    if (!t->frame) t->next = now;
    t->next += ms;
    if (t->next > now) Sleep((DWORD)(t->next - now)); else t->next = now;       /* (behind: no hurry to catch up) */
    t->beat = GetTickCount();
    t->frame++;
    reseed(t);
    return !over(t);
}

/* calls that failed: by name and answer */
typedef struct { const char *part, *fn; DWORD hr; BOOL mm, right; LONG n; } oops;
static oops s_oops[96];
static int s_noops;
static LONG s_wrong;
static double s_slowest;
static const char *s_slow_fn = "none";
static volatile LONG s_taken;           /* this round the primary buffer was taken: sounds may be lost */
static const char *hr_name(DWORD hr, BOOL mm)
{
    static const struct { DWORD hr; const char *n; } k[] = {
        { DSERR_BUFFERLOST, "buffer lost" }, { DSERR_INVALIDPARAM, "invalid parameter" }, { DSERR_INVALIDCALL, "invalid call" }, { DSERR_OUTOFMEMORY, "out of memory" },
        { DSERR_NODRIVER, "no driver" }, { DSERR_BADFORMAT, "bad format" }, { DSERR_CONTROLUNAVAIL, "control not available" }, { DSERR_UNINITIALIZED, "not initialised" },
        { DSERR_GENERIC, "generic failure" }, { DSERR_PRIOLEVELNEEDED, "priority level needed" }, { DSERR_UNSUPPORTED, "not supported" }, { E_NOINTERFACE, "no such interface" },
        { E_POINTER, "bad pointer" }, { REGDB_E_CLASSNOTREG, "class not registered" }, { DSERR_ALLOCATED, "already in use" }, { 0x80040041, "not while the source is native" }, { 0x80040042, "only while the source is native" }, { DMUS_E_LOADER_OBJECTNOTFOUND, "the loader has let go of it" }, { E_UNEXPECTED, "unexpected" } };
    static const char *const m[] = { "", "error", "bad device", "not enabled", "already in use", "invalid handle", "no driver", "out of memory", "not supported", "bad error number", "invalid flag", "invalid parameter" };
    if (mm) return hr < 12 ? m[hr] : hr == WAVERR_BADFORMAT ? "bad format" : hr == WAVERR_STILLPLAYING ? "still playing" : hr == WAVERR_UNPREPARED ? "not prepared" : hr == MIDIERR_STILLPLAYING ? "still playing" : "?";
    for (int i = 0; i < (int)(sizeof(k) / sizeof(k[0])); i++) if (k[i].hr == hr) return k[i].n;
    return "?";
}
static void note(const char *part, const char *fn, DWORD hr, BOOL mm, BOOL right)
{
    char t[16];
    EnterCriticalSection(&s_cs);
    int k = 0;
    while (k < s_noops && (s_oops[k].hr != hr || s_oops[k].right != right || strcmp(s_oops[k].fn, fn) || strcmp(s_oops[k].part, part))) k++;
    const BOOL first = k == s_noops && k < 96;
    if (first) { s_oops[k] = (oops){ part, fn, hr, mm, right, 0 }; s_noops++; }
    if (k < 96) s_oops[k].n++;
    if (!right) s_wrong++;
    LeaveCriticalSection(&s_cs);
    if (first && !right) say(mm ? "%s ERROR in %s: %s answered %lu (%s)\n" : "%s ERROR in %s: %s answered %08lx (%s)\n", at_time(t), part, fn, hr, hr_name(hr, mm));
}
static double enter(const char *fn)
{
    thr *t = self();
    if (t) { t->beat = GetTickCount(); t->call = fn; }
    return ms_now();
}
static DWORD leave(const char *fn, double t0, DWORD hr, BOOL mm, DWORD may)
{
    thr *t = self();
    const double ms = ms_now() - t0;
    if (t) { t->beat = GetTickCount(); t->last = fn; t->call = NULL; InterlockedIncrement(&t->calls); }
    if (ms > s_slowest) {
        EnterCriticalSection(&s_cs);
        if (ms > s_slowest) { s_slowest = ms; s_slow_fn = fn; }
        LeaveCriticalSection(&s_cs);
    }
    if (mm ? hr != 0 : (HRESULT)hr < 0) note(t ? part_of(t) : "a callback", fn, hr, mm, hr == may || (hr == (DWORD)DSERR_BUFFERLOST && !mm && s_taken));
    return hr;
}
/* a call that answers an HRESULT; one that may answer `may` as well; one of winmm's; one whose answer is a count */
#define CE(fn, may, x)  ({ const double t_ = enter(fn); (HRESULT)leave(fn, t_, (DWORD)(x), FALSE, (DWORD)(may)); })
#define C(fn, x)        CE(fn, S_OK, x)
#define WE(fn, may, x)  ({ const double t_ = enter(fn); leave(fn, t_, (DWORD)(x), TRUE, (DWORD)(may)); })
#define W(fn, x)        WE(fn, 0, x)
#define N(fn, x)        ({ const double t_ = enter(fn); const DWORD n_ = (DWORD)(x); leave(fn, t_, 0, FALSE, 0); n_; })
#define LET(p)          do { if (p) { N("Release", IUnknown_Release((IUnknown *)(p))); (p) = NULL; } } while (0)

/* what was done, for the report */
static volatile LONG n_made, n_played, n_refilled, n_songs, n_sources, n_waves, n_notes, n_eax;
#define COUNT(n) InterlockedIncrement(&(n))

/* ------------------------------------------------------------------ where a thread is */
static void where(DWORD_PTR a, char *out, int n)
{
    HMODULE m = NULL;
    char path[MAX_PATH] = "";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m) && m && GetModuleFileNameA(m, path, MAX_PATH)) {
        const char *b = strrchr(path, '\\');
        _snprintf(out, n, "%s+%lx", b ? b + 1 : path, (DWORD)(a - (DWORD_PTR)m));
    } else _snprintf(out, n, "%08lx", (DWORD)a);
    out[n - 1] = 0;
}
/* what on its stack looks like the return addresses of the calls it is in */
static void stack_of(const CONTEXT *c)
{
#ifdef __i386__
    char a[MAX_PATH + 16];
    int found = 0;
    for (const DWORD *sp = (const DWORD *)(c->Esp & ~3u); found < 14; sp++) {
        MEMORY_BASIC_INFORMATION m;
        if (sp - (const DWORD *)c->Esp > 1500 || !VirtualQuery(sp, &m, sizeof(m)) || m.State != MEM_COMMIT || (m.Protect & PAGE_GUARD)) break;
        const DWORD v = *sp;
        if (!VirtualQuery((void *)v, &m, sizeof(m)) || m.State != MEM_COMMIT || !(m.Protect & 0xf0) || m.Type != MEM_IMAGE) continue;
        where(v, a, sizeof(a));
        say("        %s\n", a);
        found++;
    }
#else
    (void)c;
#endif
}
static void who_is_where(void)
{
    for (int k = 0; k < s_nthr; k++) if (s_thr[k].alive) {
        const LONG ago = (LONG)(GetTickCount() - s_thr[k].beat);        /* (the others go on meanwhile: it can be below 0) */
        const char *in = s_thr[k].call, *last = s_thr[k].last;
        say("    %-5s %-22s %s %s, %.1f s\n", part_of(&s_thr[k]), s_thr[k].name, in ? "in" : "after", in ? in : last ? last : "nothing yet", ago > 0 ? ago / 1000.0 : 0.0);
    }
}
/* (started with a double click, its window would go with the answer in it.  Not getchar: a thread that crashed or hangs may
 * have the lock that takes) */
static void before_the_window_goes(void)
{
    DWORD ids[2], n;
    char c[16];
    s_teller = GetCurrentThreadId();
    s_over = 1;
    if (GetConsoleProcessList(ids, 2) != 1) return;
    say("Press Enter to close this window.\n");
    ReadFile(GetStdHandle(STD_INPUT_HANDLE), c, sizeof(c), &n, NULL);
}
static void the_end(DWORD code) { before_the_window_goes(); Sleep(50); TerminateProcess(GetCurrentProcess(), code); Sleep(INFINITE); }

static LONG WINAPI crashed(EXCEPTION_POINTERS *e)
{
    static LONG once;
    char a[MAX_PATH + 16], t[16];
    static DWORD who;
    if (InterlockedExchange(&once, 1)) {
        if (who != GetCurrentThreadId()) Sleep(INFINITE);       /* (another thread crashes as well: the first one is told) */
        say("\n    (and another while telling of it: no more to be had)\nrealstress: FAILED (crash)\n");
        the_end(4);
    }
    who = GetCurrentThreadId();
    const thr *me = self();
    where((DWORD_PTR)e->ExceptionRecord->ExceptionAddress, a, sizeof(a));
    say("\n%s CRASH: exception %08lx at %s", at_time(t), e->ExceptionRecord->ExceptionCode, a);
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters > 1)
        say(" (%s %08lx)", e->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading", (DWORD)e->ExceptionRecord->ExceptionInformation[1]);
    if (me) say("\n    in the thread \"%s\" of part %s, %s %s\n", me->name, part_of(me), me->call ? "in" : "after", me->call ? me->call : me->last ? me->last : "nothing yet");
    else say("\n    in a thread that is not realstress's own (a DLL's: the mixer, a callback)\n");
    say("    on its stack:\n"); stack_of(e->ContextRecord);
    say("    the others:\n"); who_is_where();
    say("realstress: FAILED (crash at %s, part %s)\n", a, me ? part_of(me) : "unknown, not in a thread of the tester's");
    the_end(4);
    return EXCEPTION_EXECUTE_HANDLER;
}
/* (Windows ends a program whose heap is damaged without asking the filter above, but does tell this) */
static LONG CALLBACK damaged(EXCEPTION_POINTERS *e)
{
    return e->ExceptionRecord->ExceptionCode == 0xc0000374 ? crashed(e) : EXCEPTION_CONTINUE_SEARCH;
}

static void hung(void)
{
    const DWORD now = GetTickCount();
    char t[16], a[MAX_PATH + 16];
    const thr *first = NULL;
    for (int k = 0; k < s_nthr; k++) {
        const thr *h = &s_thr[k];
        if (h->alive && (LONG)(now - h->beat) >= HANG_MS && (!first || (LONG)(h->beat - first->beat) < 0)) first = h;
    }
    if (!first) return;                     /* (it has moved just now, after all) */
    say("\n%s HANG: no move for %d s in\n", at_time(t), HANG_MS / 1000);
    for (int k = 0; k < s_nthr; k++) {
        thr *h = &s_thr[k];
        if (!h->alive || (LONG)(now - h->beat) < HANG_MS) continue;     /* (it may have moved since `now`) */
        say("    the thread \"%s\" of part %s, %s %s\n", h->name, part_of(h), h->call ? "in" : "after", h->call ? h->call : h->last ? h->last : "nothing yet");
        if (h->h && WaitForSingleObject(h->h, 0) == WAIT_OBJECT_0) { say("      it is gone: ended by the system or by a DLL (Wine does so to one that runs out of stack)\n"); continue; }
        CONTEXT c = { .ContextFlags = CONTEXT_FULL };
        if (h->h && SuspendThread(h->h) != (DWORD)-1) {
            const BOOL got = GetThreadContext(h->h, &c);
            ResumeThread(h->h);             /* (it is not going anywhere, and the names below may need a lock it has) */
#ifdef __i386__
            if (got) { where(c.Eip, a, sizeof(a)); say("      at %s, on its stack:\n", a); stack_of(&c); }
#else
            (void)got; (void)a;
#endif
        }
    }
    say("    all of them:\n"); who_is_where();
    say("realstress: FAILED (hang in part %s, thread \"%s\", %s %s)\n", part_of(first), first->name, first->call ? "in" : "after", first->call ? first->call : first->last ? first->last : "nothing");
    the_end(3);
}

/* ------------------------------------------------------------------ what the process holds */
typedef struct { double v[7]; int round; } held;               /* KB, heap KB, heap blocks, handles, threads, GDI, USER */
typedef BOOL (WINAPI *meminfo_t)(HANDLE, PROCESS_MEMORY_COUNTERS *, DWORD);
static double private_kb(void)
{
    static meminfo_t f;
    if (!f) f = (meminfo_t)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo");
    if (!f) f = (meminfo_t)(void *)GetProcAddress(LoadLibraryA("psapi.dll"), "GetProcessMemoryInfo");
    PROCESS_MEMORY_COUNTERS_EX m = { .cb = sizeof(m) };
    if (f && f(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&m, sizeof(m)) && m.PrivateUsage) return m.PrivateUsage / 1024.0;
    /* (Wine gives 0: added up from the address space) */
    MEMORY_BASIC_INFORMATION q;
    double kb = 0;
    for (DWORD_PTR p = 0; VirtualQuery((void *)p, &q, sizeof(q)); ) {
        if (q.State == MEM_COMMIT && q.Type == MEM_PRIVATE) kb += q.RegionSize / 1024.0;
        const DWORD_PTR next = (DWORD_PTR)q.BaseAddress + q.RegionSize;
        if (next <= p) break;
        p = next;
    }
    return kb;
}
static double s_handles;
static int thread_count(void)
{
    int n = 0;
    THREADENTRY32 e = { .dwSize = sizeof(e) };
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    for (BOOL ok = Thread32First(s, &e); ok; ok = Thread32Next(s, &e)) n += e.th32OwnerProcessID == GetCurrentProcessId();
    CloseHandle(s);
    return n;
}
/* the heap's blocks by size, after the second round and now: which size grows says what is forgotten */
enum { SIZES = 65536 };
static LONG s_size[2][SIZES];
/* (deep: the heaps gone through block by block, which tells a leak of a few bytes that the process's memory does not show;
 * only while nothing else runs) */
static held holds(BOOL deep)
{
    held h = { .round = g_round, .v = { private_kb(), 0, 0, 0, 0, GetGuiResources(GetCurrentProcess(), 0), GetGuiResources(GetCurrentProcess(), 1) } };
    DWORD n = 0;
    GetProcessHandleCount(GetCurrentProcess(), &n);
    h.v[4] = thread_count();
    if (deep && !n) for (DWORD k = 4; k < 0x10000; k += 4) { DWORD fl; n += GetHandleInformation((HANDLE)(DWORD_PTR)k, &fl); }    /* (Wine counts none) */
    if (n) s_handles = n;
    h.v[3] = s_handles;
    if (deep) {
        HANDLE heap[64];
        LONG *size = s_size[g_round > 1];
        memset(size, 0, sizeof(s_size[0]));
        const DWORD k = GetProcessHeaps(64, heap);
        for (DWORD i = 0; i < k && i < 64; i++) {
            PROCESS_HEAP_ENTRY e = { 0 };
            if (!HeapLock(heap[i])) continue;
            while (HeapWalk(heap[i], &e)) if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) { h.v[1] += e.cbData / 1024.0; h.v[2]++; size[e.cbData < SIZES ? e.cbData : SIZES - 1]++; }
            HeapUnlock(heap[i]);
        }
    }
    return h;
}

/* ------------------------------------------------------------------ DirectSound */
static IDirectSound8 *g_ds, *g_lds;     /* the round's, and the one that lasts */
static IDirectSoundBuffer *g_prim;
static IDirectSound3DListener *g_ear;
typedef struct {
    CRITICAL_SECTION cs;                /* (who the slot belongs to; calls are made outside it, on references of their own) */
    IDirectSoundBuffer *b;
    IDirectSound3DBuffer *b3;
    IDirectSoundBuffer8 *fx;            /* one with effects */
    DWORD bytes, block, rate, bits;
} voice;
static voice *g_voice;

/* a slot's voice, with references of the caller's: other threads may let go of it meanwhile */
static BOOL more_refs(const voice *v, voice *c)
{
    *c = *v;
    if (c->b) IDirectSoundBuffer_AddRef(c->b);
    if (c->b3) IDirectSound3DBuffer_AddRef(c->b3);
    if (c->fx) IDirectSoundBuffer8_AddRef(c->fx);
    return c->b != NULL;
}
static BOOL hold(voice *v, voice *c)
{
    EnterCriticalSection(&v->cs);
    const BOOL there = more_refs(v, c);
    LeaveCriticalSection(&v->cs);
    return there;
}
static void let(voice *c) { LET(c->fx); LET(c->b3); LET(c->b); }
/* n in the slot (or nothing), what was there let go of */
static void swap(voice *v, voice *n)
{
    voice old;
    EnterCriticalSection(&v->cs);
    old = *v;
    v->b = n ? n->b : NULL; v->b3 = n ? n->b3 : NULL; v->fx = n ? n->fx : NULL;
    if (n) { v->bytes = n->bytes; v->block = n->block; v->rate = n->rate; v->bits = n->bits; }
    LeaveCriticalSection(&v->cs);
    let(&old);
}
/* a tone, not loud */
static void tone(void *p, DWORD bytes, DWORD bits, unsigned pitch)
{
    if (bits == 8) for (DWORD k = 0; k < bytes; k++) ((BYTE *)p)[k] = (BYTE)(128 + (((k * pitch) >> 8) & 63) - 32);
    else if (bits == 16) for (DWORD k = 0; k < bytes / 2; k++) ((short *)p)[k] = (short)(((int)((k * pitch) & 0x3fff)) - 0x2000);
    else if (bits == 32) for (DWORD k = 0; k < bytes / 4; k++) ((float *)p)[k] = (float)((int)((k * pitch) & 0x3fff) - 0x2000) / 32768.0f;
    else memset(p, 0, bytes);
}
static WAVEFORMATEX pcm(DWORD rate, WORD ch, WORD bits)
{
    WAVEFORMATEX f = { bits == 32 ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM, ch, rate, rate * ch * bits / 8, (WORD)(ch * bits / 8), bits, 0 };
    return f;
}
static HRESULT write_part(IDirectSoundBuffer *b, DWORD at, DWORD bytes, DWORD bits, unsigned pitch)
{
    void *p1 = NULL, *p2 = NULL;
    DWORD n1 = 0, n2 = 0;
    const HRESULT hr = C("Lock", IDirectSoundBuffer_Lock(b, at, bytes, &p1, &n1, &p2, &n2, 0));
    if (FAILED(hr)) return hr;
    if (n1 + n2 != bytes) fail("Lock of %lu bytes gave %lu", bytes, n1 + n2);
    tone(p1, n1, bits, pitch);
    if (p2) tone(p2, n2, bits, pitch);
    return C("Unlock", IDirectSoundBuffer_Unlock(b, p1, n1, p2, n2));
}
/* a call answered "lost": what a game does then */
static BOOL restored(IDirectSoundBuffer *b, DWORD bytes, DWORD bits)
{
    if (FAILED(C("Restore", IDirectSoundBuffer_Restore(b)))) return FALSE;
    return SUCCEEDED(write_part(b, 0, bytes, bits, 70));
}
static const GUID *const s_fx[] = { &GUID_DSFX_STANDARD_GARGLE, &GUID_DSFX_STANDARD_CHORUS, &GUID_DSFX_STANDARD_FLANGER, &GUID_DSFX_STANDARD_ECHO, &GUID_DSFX_STANDARD_DISTORTION,
    &GUID_DSFX_STANDARD_COMPRESSOR, &GUID_DSFX_STANDARD_PARAMEQ, &GUID_DSFX_STANDARD_I3DL2REVERB, &GUID_DSFX_WAVES_REVERB };
static BOOL make_voice(thr *t, IDirectSound8 *ds, voice *v, BOOL fx)
{
    static const DWORD rates[] = { 8000, 11025, 11025, 16000, 22050, 22050, 22050, 32000, 44100, 44100, 48000 };
    static const WORD bits[] = { 8, 16, 16, 16, 16, 24, 32 };
    memset(v, 0, sizeof(*v));
    const BOOL three = !fx && rn(t, 100) < 50;
    WAVEFORMATEX f = pcm(PICK(t, rates), (WORD)(three ? 1 : 1 + rn(t, 2)), fx ? 16 : PICK(t, bits));
    v->bits = f.wBitsPerSample; v->block = f.nBlockAlign; v->rate = f.nSamplesPerSec;
    v->bytes = (f.nSamplesPerSec * (DWORD)(fx ? 200 + rn(t, 800) : 60 + rn(t, ONE_IN(t, 5) ? 2500 : 700)) / 1000) * f.nBlockAlign;
    DSBUFFERDESC d = { .dwSize = sizeof(d), .dwBufferBytes = v->bytes, .lpwfxFormat = &f };
    d.dwFlags = DSBCAPS_GLOBALFOCUS | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLFREQUENCY | (three ? DSBCAPS_CTRL3D : DSBCAPS_CTRLPAN);
    if (fx) d.dwFlags |= DSBCAPS_CTRLFX;
    else {
        if (ONE_IN(t, 3)) d.dwFlags |= DSBCAPS_GETCURRENTPOSITION2;
        if (three && ONE_IN(t, 3)) d.dwFlags |= DSBCAPS_MUTE3DATMAXDISTANCE;
        if (ONE_IN(t, 4)) d.dwFlags |= PICK(t, ((DWORD[]){ DSBCAPS_STATIC, DSBCAPS_LOCHARDWARE, DSBCAPS_LOCSOFTWARE }));
    }
    if (FAILED(C("CreateSoundBuffer", IDirectSound8_CreateSoundBuffer(ds, &d, &v->b, NULL)))) return FALSE;
    write_part(v->b, 0, v->bytes, v->bits, 20 + rn(t, 400));
    C("SetVolume", IDirectSoundBuffer_SetVolume(v->b, -2000 - rn(t, 2500)));
    if (three) C("QueryInterface", IDirectSoundBuffer_QueryInterface(v->b, &IID_IDirectSound3DBuffer, (void **)&v->b3));
    if (fx && SUCCEEDED(C("QueryInterface", IDirectSoundBuffer_QueryInterface(v->b, &IID_IDirectSoundBuffer8, (void **)&v->fx)))) {
        DSEFFECTDESC e[2] = { { .dwSize = sizeof(e[0]) }, { .dwSize = sizeof(e[0]) } };
        DWORD got[2];
        e[0].guidDSFXClass = *PICK(t, s_fx); e[1].guidDSFXClass = *PICK(t, s_fx);
        C("SetFX", IDirectSoundBuffer8_SetFX(v->fx, 1 + rn(t, 2), e, got));
    }
    COUNT(n_made);
    return TRUE;
}
static void place(thr *t, const voice *v, DWORD apply)
{
    C("SetPosition", IDirectSound3DBuffer_SetPosition(v->b3, rf(t, -30, 30), rf(t, -3, 3), rf(t, -30, 30), apply));
    C("SetVelocity", IDirectSound3DBuffer_SetVelocity(v->b3, rf(t, -20, 20), 0, rf(t, -20, 20), apply));
}
static void play(thr *t, const voice *v)
{
    HRESULT hr = C("Play", IDirectSoundBuffer_Play(v->b, 0, 0, ONE_IN(t, 2) ? DSBPLAY_LOOPING : 0));
    if (hr == DSERR_BUFFERLOST && restored(v->b, v->bytes, v->bits)) C("Play", IDirectSoundBuffer_Play(v->b, 0, 0, DSBPLAY_LOOPING));
    COUNT(n_played);
}
static void ds_op(thr *t)
{
    /* mostly voices of its own, now and then another thread's */
    const int share = g_voices / g_workers > 0 ? g_voices / g_workers : 1, w = t->id % g_workers;
    voice *slot = &g_voice[(ONE_IN(t, 5) ? rn(t, g_voices) : w * share + rn(t, share)) % g_voices], v, n;
    if (!hold(slot, &v)) {
        voice from = { 0 };
        if (ONE_IN(t, 3) && hold(&g_voice[rn(t, g_voices)], &from) && !from.fx) {
            memset(&n, 0, sizeof(n));
            n.bytes = from.bytes; n.block = from.block; n.rate = from.rate; n.bits = from.bits;
            const HRESULT hr = C("DuplicateSoundBuffer", IDirectSound8_DuplicateSoundBuffer(g_ds, from.b, &n.b));
            if (SUCCEEDED(hr) && from.b3) C("QueryInterface", IDirectSoundBuffer_QueryInterface(n.b, &IID_IDirectSound3DBuffer, (void **)&n.b3));
            let(&from);
            if (FAILED(hr)) return;
            COUNT(n_made);
        } else { let(&from); if (!make_voice(t, g_ds, &n, ONE_IN(t, 20))) return; }
        if (n.b3) place(t, &n, DS3D_IMMEDIATE);
        play(t, &n);
        swap(slot, &n);
        return;
    }
    DWORD a, b;
    switch (rn(t, 16)) {
    case 0: swap(slot, NULL); break;                                            /* let go of, playing or not */
    case 1: C("Stop", IDirectSoundBuffer_Stop(v.b)); break;
    case 2: case 3: play(t, &v); break;
    case 4: case 5: {                                                           /* written to as it plays */
        const DWORD at = rn(t, v.bytes / v.block) * v.block, len = (1 + rn(t, v.bytes / v.block)) * v.block;
        if (write_part(v.b, at, len, v.bits, 20 + rn(t, 400)) == DSERR_BUFFERLOST) restored(v.b, v.bytes, v.bits);
        break;
    }
    case 6: case 7: C("SetFrequency", IDirectSoundBuffer_SetFrequency(v.b, ONE_IN(t, 6) ? DSBFREQUENCY_ORIGINAL : v.rate / 2 + rn(t, v.rate * 2))); break;
    case 8: C("SetVolume", IDirectSoundBuffer_SetVolume(v.b, -2000 - rn(t, 4000))); break;
    case 9: if (!v.b3) C("SetPan", IDirectSoundBuffer_SetPan(v.b, rn(t, 20001) - 10000)); break;
    case 10: C("SetCurrentPosition", IDirectSoundBuffer_SetCurrentPosition(v.b, rn(t, v.bytes / v.block) * v.block)); break;
    case 11:
        if (SUCCEEDED(C("GetCurrentPosition", IDirectSoundBuffer_GetCurrentPosition(v.b, &a, &b))) && (a >= v.bytes || b >= v.bytes))
            fail("GetCurrentPosition gave %lu and %lu in a sound of %lu bytes", a, b, v.bytes);
        break;
    case 12: C("GetStatus", IDirectSoundBuffer_GetStatus(v.b, &a)); break;
    case 13:
        if (v.fx && !(t->frame & 1)) {
            IUnknown *u = NULL;
            C("GetObjectInPath", IDirectSoundBuffer8_GetObjectInPath(v.fx, &GUID_All_Objects, 0, &IID_IUnknown, (void **)&u));
            LET(u);
        } else if (v.b3) {
            C("SetMode", IDirectSound3DBuffer_SetMode(v.b3, PICK(t, ((DWORD[]){ DS3DMODE_NORMAL, DS3DMODE_NORMAL, DS3DMODE_HEADRELATIVE, DS3DMODE_DISABLE })), DS3D_IMMEDIATE));
            const DWORD in = rn(t, 361);
            C("SetConeAngles", IDirectSound3DBuffer_SetConeAngles(v.b3, in, in + rn(t, 361 - in), DS3D_IMMEDIATE));
            C("SetConeOrientation", IDirectSound3DBuffer_SetConeOrientation(v.b3, rf(t, -1, 1), 0, 1, DS3D_IMMEDIATE));
        }
        break;
    case 14:
        if (v.b3) {
            C("SetMinDistance", IDirectSound3DBuffer_SetMinDistance(v.b3, rf(t, 0.5f, 4), DS3D_DEFERRED));
            C("SetMaxDistance", IDirectSound3DBuffer_SetMaxDistance(v.b3, rf(t, 10, 100), DS3D_DEFERRED));
        }
        break;
    default: if (v.b3) place(t, &v, DS3D_IMMEDIATE); break;
    }
    let(&v);
}
static void ds_worker(thr *t)
{
    /* each voice is touched about four times a second */
    const int ops = 1 + g_voices * 4 / 60 / g_workers;
    while (next_frame(t, 1000.0 / 60)) for (int k = 0; k < ops && !g_stop; k++) ds_op(t);
}
/* the game's own frame: the listener and a third of the voices moved, all of it at once */
static void ds_frame(thr *t)
{
    while (next_frame(t, 1000.0 / 60)) {
        const float a = t->frame / 60.0f;
        C("listener SetPosition", IDirectSound3DListener_SetPosition(g_ear, 5 * sinf(a), 0, 5 * cosf(a), DS3D_DEFERRED));
        C("listener SetVelocity", IDirectSound3DListener_SetVelocity(g_ear, 5 * cosf(a), 0, -5 * sinf(a), DS3D_DEFERRED));
        C("listener SetOrientation", IDirectSound3DListener_SetOrientation(g_ear, sinf(a), 0, cosf(a), 0, 1, 0, DS3D_DEFERRED));
        if (ONE_IN(t, 60)) {
            C("SetRolloffFactor", IDirectSound3DListener_SetRolloffFactor(g_ear, rf(t, 0, 3), DS3D_DEFERRED));
            C("SetDopplerFactor", IDirectSound3DListener_SetDopplerFactor(g_ear, rf(t, 0, 3), DS3D_DEFERRED));
        }
        if (g_parts & DS) for (int k = t->frame % 3; k < g_voices; k += 3) {
            voice v;
            if (hold(&g_voice[k], &v) && v.b3) place(t, &v, DS3D_DEFERRED);
            let(&v);
        }
        C("CommitDeferredSettings", IDirectSound3DListener_CommitDeferredSettings(g_ear));
        if (ONE_IN(t, 90)) C("SetCooperativeLevel", IDirectSound8_SetCooperativeLevel(g_ds, g_w, PICK(t, ((DWORD[]){ DSSCL_NORMAL, DSSCL_PRIORITY, DSSCL_EXCLUSIVE }))));
        if (ONE_IN(t, 300)) {
            WAVEFORMATEX f = pcm(PICK(t, ((DWORD[]){ 22050, 44100, 48000 })), 2, 16);
            C("SetFormat", IDirectSoundBuffer_SetFormat(g_prim, &f));
        }
        if (ONE_IN(t, 60)) { DSCAPS c = { .dwSize = sizeof(c) }; C("GetCaps", IDirectSound8_GetCaps(g_ds, &c)); }
    }
}

/* streams: four blocks of a tenth of a second, each filled again when it has been played */
enum { BLOCKS = 4, BLOCK_MS = 100, STREAMS = 4 };
static double s_late_most;              /* the latest refill, in ms after its block was over */
static LONG s_late;                     /* those too late: the sound had come round to what was not yet written */
static volatile LONG s_ref_still;       /* the mixer stands still now (ds_reference) */
typedef struct { IDirectSoundBuffer *b; DWORD block, bits, ms_bytes; int next; double due, came; } stream;
static BOOL stream_open(thr *t, IDirectSound8 *ds, stream *s, HANDLE ev)
{
    WAVEFORMATEX f = pcm(PICK(t, ((DWORD[]){ 11025, 22050, 44100, 48000 })), (WORD)(1 + rn(t, 2)), 16);
    memset(s, 0, sizeof(*s));
    s->block = f.nSamplesPerSec * BLOCK_MS / 1000 * f.nBlockAlign; s->bits = 16;
    DSBUFFERDESC d = { .dwSize = sizeof(d), .dwBufferBytes = s->block * BLOCKS, .lpwfxFormat = &f,
        .dwFlags = DSBCAPS_GLOBALFOCUS | DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLVOLUME };
    IDirectSoundNotify *n = NULL;
    DSBPOSITIONNOTIFY at[BLOCKS];
    if (FAILED(C("CreateSoundBuffer", IDirectSound8_CreateSoundBuffer(ds, &d, &s->b, NULL)))) return FALSE;
    for (int k = 0; k < BLOCKS; k++) at[k] = (DSBPOSITIONNOTIFY){ (k + 1) * s->block - 1, ev };
    if (SUCCEEDED(C("QueryInterface", IDirectSoundBuffer_QueryInterface(s->b, &IID_IDirectSoundNotify, (void **)&n)))) {
        C("SetNotificationPositions", IDirectSoundNotify_SetNotificationPositions(n, BLOCKS, at));
        LET(n);
    }
    write_part(s->b, 0, s->block * BLOCKS, 16, 90);
    C("SetVolume", IDirectSoundBuffer_SetVolume(s->b, -3000));
    C("Play", IDirectSoundBuffer_Play(s->b, 0, 0, DSBPLAY_LOOPING));
    s->came = s->due = ms_now();
    return TRUE;
}
static void ds_streams(thr *t)
{
    HANDLE ev[STREAMS];
    stream s[STREAMS];
    memset(s, 0, sizeof(s));
    for (int k = 0; k < STREAMS; k++) ev[k] = CreateEventA(NULL, FALSE, FALSE, NULL);
    while (!over(t)) {
        t->frame++; reseed(t); t->beat = GetTickCount();
        const DWORD r = WaitForMultipleObjects(STREAMS, ev, FALSE, 50);
        for (int k = 0; k < STREAMS; k++) if (!s[k].b) stream_open(t, t->lasts ? g_lds : g_ds, &s[k], ev[k]);
        const double now = ms_now();
        for (int k = 0; k < STREAMS; k++) {
            stream *x = &s[k];
            if (!x->b) continue;
            /* no notification for two seconds, while the mixer runs */
            if (now - x->came > 2000 + (s_ref_still ? 1e9 : 0)) {
                DWORD st = 0;
                C("GetStatus", IDirectSoundBuffer_GetStatus(x->b, &st));
                if (!(st & DSBSTATUS_BUFFERLOST)) fail("a stream's notifications stopped coming (status %lx)", st);
                x->came = now;
            }
            DWORD st = 0;
            if (s_taken && SUCCEEDED(C("GetStatus", IDirectSoundBuffer_GetStatus(x->b, &st))) && st & DSBSTATUS_BUFFERLOST) {
                if (!restored(x->b, x->block * BLOCKS, 16)) continue;
                C("SetCurrentPosition", IDirectSoundBuffer_SetCurrentPosition(x->b, 0));
                C("Play", IDirectSoundBuffer_Play(x->b, 0, 0, DSBPLAY_LOOPING));
                x->next = 0; x->came = now;
            }
        }
        if (r >= WAIT_OBJECT_0 + STREAMS) continue;
        stream *x = &s[r - WAIT_OBJECT_0];
        DWORD at = 0;
        if (!x->b || FAILED(C("GetCurrentPosition", IDirectSoundBuffer_GetCurrentPosition(x->b, &at, NULL)))) continue;
        const int in = at / x->block % BLOCKS;
        double late = (double)(at % x->block) * BLOCK_MS / x->block + ((in - x->next - 1 + 2 * BLOCKS) % BLOCKS) * BLOCK_MS;
        if (in == x->next) late = at % x->block > x->block / 2 ? 0 : late;      /* (the word came a moment before the cursor is there) */
        if (now - x->came > BLOCK_MS * (BLOCKS - 1)) InterlockedIncrement(&s_late);
        if (late > s_late_most) s_late_most = late;
        x->came = now;
        while (x->next != in) {
            if (FAILED(write_part(x->b, x->next * x->block, x->block, 16, 60 + rn(t, 100)))) break;
            x->next = (x->next + 1) % BLOCKS;
            COUNT(n_refilled);
        }
        if (!t->lasts && ONE_IN(t, 150)) LET(x->b);                                          /* (made again next time) */
    }
    for (int k = 0; k < STREAMS; k++) { LET(s[k].b); CloseHandle(ev[k]); }
}

/* a second DirectSound object, made and let go of, before or after its sounds; and once a round it takes the primary buffer:
 * then every sound of every object is lost until it stops */
static void ds_second(thr *t)
{
    const double half = ms_now() + g_cycle_s * 400;
    BOOL took = FALSE;
    while (next_frame(t, 50)) {
        IDirectSound8 *ds = NULL;
        voice v[4];
        memset(v, 0, sizeof(v));
        if (FAILED(C("DirectSoundCreate", rn(t, 2) ? DirectSoundCreate8(NULL, &ds, NULL) : DirectSoundCreate(NULL, (IDirectSound **)&ds, NULL)))) continue;
        C("SetCooperativeLevel", IDirectSound8_SetCooperativeLevel(ds, g_w, DSSCL_PRIORITY));
        for (int k = 0; k < 4; k++) if (make_voice(t, ds, &v[k], FALSE)) play(t, &v[k]);
        if (!took && !g_soak && ms_now() > half) {
            took = TRUE;
            InterlockedExchange(&s_taken, 1);
            C("SetCooperativeLevel", IDirectSound8_SetCooperativeLevel(ds, g_w, DSSCL_WRITEPRIMARY));
            DSBUFFERDESC d = { .dwSize = sizeof(d), .dwFlags = DSBCAPS_PRIMARYBUFFER };
            IDirectSoundBuffer *p = NULL;
            if (SUCCEEDED(C("CreateSoundBuffer", IDirectSound8_CreateSoundBuffer(ds, &d, &p, NULL)))) {
                void *m = NULL; DWORD n = 0;
                C("Play", IDirectSoundBuffer_Play(p, 0, 0, DSBPLAY_LOOPING));
                for (int k = 0; k < 10; k++) {
                    if (SUCCEEDED(C("Lock", IDirectSoundBuffer_Lock(p, 0, 0, &m, &n, NULL, NULL, DSBLOCK_ENTIREBUFFER)))) {
                        memset(m, 0, n);
                        C("Unlock", IDirectSoundBuffer_Unlock(p, m, n, NULL, 0));
                    }
                    Sleep(20);
                }
                LET(p);
            }
            C("SetCooperativeLevel", IDirectSound8_SetCooperativeLevel(ds, g_w, DSSCL_NORMAL));
        } else Sleep(50 + rn(t, 400));
        if (ONE_IN(t, 2)) {                                                     /* the object first: its sounds stop, and are still there */
            LET(ds);
            DWORD st;
            for (int k = 0; k < 4; k++) if (v[k].b) { C("GetStatus", IDirectSoundBuffer_GetStatus(v[k].b, &st)); C("Stop", IDirectSoundBuffer_Stop(v[k].b)); }
        }
        for (int k = 0; k < 4; k++) let(&v[k]);
        LET(ds);
    }
}

/* soak: four loops that play from the beginning to the end, one with effects, one moving round.  How far they are from this
 * program's clock is told in the report: the output has a clock of its own, some 0.1 ms a second off (100 ms in a quarter of an hour) */
static double s_loop_off;                   /* ms from the clock now, the one furthest off */
static void ds_loops(thr *t)
{
    static const struct { DWORD rate, ch, bits, ms, flags; } is[4] = {
        { 44100, 2, 16, 3700, DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN }, { 22050, 1, 16, 2900, DSBCAPS_CTRLVOLUME | DSBCAPS_CTRL3D }, { 11025, 1, 8, 5300, DSBCAPS_CTRLVOLUME },
        { 48000, 2, 16, 4100, DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLFX } };
    IDirectSoundBuffer *b[4] = { NULL };
    IDirectSound3DBuffer *b3 = NULL;
    DWORD bytes[4], last[4] = { 0 }, a_sec[4];
    double played[4] = { 0 }, began[4], moved[4], base[4];
    BOOL based[4] = { FALSE }, told[4] = { FALSE };
    for (int k = 0; k < 4; k++) {
        WAVEFORMATEX f = pcm(is[k].rate, (WORD)is[k].ch, (WORD)is[k].bits);
        a_sec[k] = f.nAvgBytesPerSec; bytes[k] = is[k].rate / 100 * (is[k].ms / 10) * f.nBlockAlign;
        DSBUFFERDESC d = { .dwSize = sizeof(d), .dwBufferBytes = bytes[k], .lpwfxFormat = &f, .dwFlags = is[k].flags | DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2 };
        if (FAILED(C("CreateSoundBuffer", IDirectSound8_CreateSoundBuffer(g_lds, &d, &b[k], NULL)))) { fail("a sound for the whole run could not be made"); continue; }
        write_part(b[k], 0, bytes[k], (int)is[k].bits, 40 + 17 * k);
        C("SetVolume", IDirectSoundBuffer_SetVolume(b[k], -3500));
        if (is[k].flags & DSBCAPS_CTRL3D) C("QueryInterface", IDirectSoundBuffer_QueryInterface(b[k], &IID_IDirectSound3DBuffer, (void **)&b3));
        if (is[k].flags & DSBCAPS_CTRLFX) {
            IDirectSoundBuffer8 *b8 = NULL;
            DSEFFECTDESC e[2] = { { .dwSize = sizeof(DSEFFECTDESC), .guidDSFXClass = GUID_DSFX_STANDARD_CHORUS }, { .dwSize = sizeof(DSEFFECTDESC), .guidDSFXClass = GUID_DSFX_STANDARD_ECHO } };
            DWORD res[2];
            if (SUCCEEDED(C("QueryInterface", IDirectSoundBuffer_QueryInterface(b[k], &IID_IDirectSoundBuffer8, (void **)&b8)))) { C("SetFX", IDirectSoundBuffer8_SetFX(b8, 2, e, res)); LET(b8); }
        }
        C("Play", IDirectSoundBuffer_Play(b[k], 0, 0, DSBPLAY_LOOPING));
        began[k] = moved[k] = ms_now();
    }
    while (next_frame(t, 100)) {
        double worst = 0;
        if (b3) C("SetPosition", IDirectSound3DBuffer_SetPosition(b3, 6 * sinf(t->frame / 40.0f), 0, 6 * cosf(t->frame / 40.0f), DS3D_IMMEDIATE));
        if (b[0] && t->frame % 20 == 0) C("SetPan", IDirectSoundBuffer_SetPan(b[0], rn(t, 4000) - 2000));
        for (int k = 0; k < 4; k++) if (b[k]) {
            DWORD at = 0, st = 0;
            if (FAILED(C("GetCurrentPosition", IDirectSoundBuffer_GetCurrentPosition(b[k], &at, NULL))) || FAILED(C("GetStatus", IDirectSoundBuffer_GetStatus(b[k], &st)))) continue;
            const double now = ms_now();
            const DWORD step = (at + bytes[k] - last[k]) % bytes[k];
            if (step) { played[k] += step * 1000.0 / a_sec[k]; moved[k] = now; told[k] = FALSE; }
            last[k] = at;
            if (!told[k] && ((st & (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING)) != (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING) || now - moved[k] > 2000)) {
                told[k] = TRUE;
                fail("loop %d, played since the start, %s", k, st & DSBSTATUS_PLAYING ? "stands still" : "has stopped");
            }
            const double off = played[k] - (now - began[k]);
            if (now - began[k] < 3000 || is[k].flags & DSBCAPS_CTRL3D) continue;    /* (3D: the listener's speed, a round's, bends its pitch) */
            if (!based[k]) { based[k] = TRUE; base[k] = off; }
            if (fabs(off - base[k]) > fabs(worst)) worst = off - base[k];
        }
        s_loop_off = worst;
    }
    LET(b3);
    for (int k = 0; k < 4; k++) LET(b[k]);
}

/* one long sound, its position looked at 100 times a second: is the mixer in time? */
static double s_off_most, s_still_most;     /* ms */
static LONG s_stalls, s_slips, s_back, s_starved;
static void ds_reference(thr *t)
{
    WAVEFORMATEX f = pcm(22050, 1, 16);
    const DWORD bytes = 22050 * 2 * 10;
    DSBUFFERDESC d = { .dwSize = sizeof(d), .dwBufferBytes = bytes, .lpwfxFormat = &f, .dwFlags = DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLVOLUME };
    IDirectSoundBuffer *b = NULL;
    if (FAILED(C("CreateSoundBuffer", IDirectSound8_CreateSoundBuffer(g_ds, &d, &b, NULL)))) { fail("no reference sound: the mixer is not watched"); return; }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    write_part(b, 0, bytes, 16, 50);
    C("SetVolume", IDirectSoundBuffer_SetVolume(b, -4500));
    double began = 0, base = 0, played = 0, moved = 0, looked = 0, gap = 0;
    DWORD last = 0;
    BOOL going = FALSE, based = FALSE, told = FALSE;
    while (next_frame(t, 10)) {
        DWORD at = 0, st = 0;
        if (!going) {
            C("SetCurrentPosition", IDirectSoundBuffer_SetCurrentPosition(b, 0));
            if (FAILED(C("Play", IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING)))) { restored(b, bytes, 16); continue; }
            going = TRUE; based = FALSE; last = 0; played = 0; gap = 0;
            began = moved = looked = ms_now();
            continue;
        }
        const double before = ms_now();                         /* (time spent in the call is the mixer's, not this thread's) */
        HRESULT hr = C("GetCurrentPosition", IDirectSoundBuffer_GetCurrentPosition(b, &at, NULL));
        const double now = ms_now();
        if (s_taken && hr == DS_OK) hr = C("GetStatus", IDirectSoundBuffer_GetStatus(b, &st));
        if (hr == DSERR_BUFFERLOST || st & DSBSTATUS_BUFFERLOST) { going = FALSE; restored(b, bytes, 16); continue; }
        if (FAILED(hr)) continue;
        if (before - looked > gap) gap = before - looked;
        looked = now;
        const DWORD step = (at + bytes - last) % bytes;
        if (step > bytes / 2) { s_back++; last = at; based = FALSE; played -= (bytes - step) / 44.1; continue; }
        const double still = now - moved;
        if (step) {
            /* (this thread itself kept from running is the machine's doing, not the mixer's) */
            if (still > 100) { if (gap > 60) s_starved++; else { s_stalls++; if (still > s_still_most) s_still_most = still; } }
            moved = now; gap = 0; told = FALSE;
            s_ref_still = 0;
            played += step / 44.1;
            last = at;
        } else if (still > 300) s_ref_still = 1;
        if (still > 2000 && !told && gap < 500) { told = TRUE; if (still > s_still_most) s_still_most = still; fail("the mixer stood still: a playing sound's position did not move for 2 s"); }
        const double off = played - (now - began);
        if (now - began < 1500) continue;                       /* (an output takes a moment to get going) */
        if (!based) { based = TRUE; base = off; }
        if (step) {
            const double o = fabs(off - base);
            if (o > s_off_most) s_off_most = o;
            if (o > 100) { s_slips++; base = off; }             /* (counted once) */
        }
    }
    s_ref_still = 0;
    LET(b);
}

/* ------------------------------------------------------------------ EAX */
static const GUID s_set[] = {
    { 0x4a4e6fc1, 0xc341, 0x11d1, { 0xb7, 0x3a, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } }, { 0x4a4e6fc0, 0xc341, 0x11d1, { 0xb7, 0x3a, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } },   /* EAX 1: listener, buffer */
    { 0x0306a6a8, 0xb224, 0x11d2, { 0x99, 0xe5, 0x00, 0x00, 0xe8, 0xd8, 0xc7, 0x22 } }, { 0x0306a6a7, 0xb224, 0x11d2, { 0x99, 0xe5, 0x00, 0x00, 0xe8, 0xd8, 0xc7, 0x22 } },   /* EAX 2 */
    { 0xa8fa6882, 0xb476, 0x11d3, { 0xbd, 0xb9, 0x00, 0xc0, 0xf0, 0x2d, 0xdf, 0x87 } }, { 0xa8fa6881, 0xb476, 0x11d3, { 0xbd, 0xb9, 0x00, 0xc0, 0xf0, 0x2d, 0xdf, 0x87 } },   /* EAX 3 */
    { 0xc4d79f1e, 0xf1ac, 0x436b, { 0xa8, 0x1d, 0xa7, 0x38, 0xe7, 0x04, 0x54, 0x69 } }, { 0x1b86b823, 0x22df, 0x4eae, { 0x8b, 0x3c, 0x12, 0x78, 0xce, 0x54, 0x42, 0x27 } },   /* EAX 4: slot 0 (its reverb: EAX 3's numbers), source */
    { 0x1d433b88, 0xf0f6, 0x4637, { 0x91, 0x9f, 0x60, 0xe7, 0xe0, 0x6b, 0x5e, 0xdd } }, { 0xefff08ea, 0xc7d8, 0x44ab, { 0x93, 0xad, 0x6d, 0xbd, 0x5f, 0x91, 0x00, 0x64 } },   /* slots 2 and 3, the free ones */
    { 0x1d4870ad, 0x0def, 0x43c0, { 0xa4, 0x0c, 0x52, 0x36, 0x32, 0x29, 0x63, 0x42 } } };                                                                                     /* context */
static const GUID s_primary_slot = { 0xf317866d, 0x924c, 0x450c, { 0x86, 0x1b, 0xe6, 0xda, 0xa2, 0x5e, 0x7c, 0x20 } };
/* effects for a slot: reverb, echo, chorus, distortion, AGC compressor, pitch shifter */
static const GUID s_effect[] = {
    { 0x0cf95c8f, 0xa3cc, 0x4849, { 0xb0, 0xb6, 0x83, 0x2e, 0xcc, 0x18, 0x22, 0xdf } }, { 0x0e9f1bc0, 0xac82, 0x11d2, { 0x88, 0xdd, 0x00, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } },
    { 0xde6d6fe0, 0xac79, 0x11d2, { 0x88, 0xdd, 0x00, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } }, { 0x975a4ce0, 0xac7e, 0x11d2, { 0x88, 0xdd, 0x00, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } },
    { 0xbfb7a01e, 0x7825, 0x4039, { 0x92, 0x7f, 0x03, 0xaa, 0xbd, 0xa0, 0xc5, 0x60 } }, { 0xe7905100, 0xafb2, 0x11d2, { 0x88, 0xdd, 0x00, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } } };
/* the properties, a number each: its range as the SDKs have it, but not above 0 dB (this is played to people) */
typedef struct { BYTE id; char kind; float lo, hi; } prop;
static const prop s_l1[] = { { 1, 'i', 0, 25 }, { 2, 'f', 0, 1 }, { 3, 'f', 0.1f, 20 }, { 4, 'f', 0, 2 } }, s_b1[] = { { 1, 'f', 0, 1 } },
    s_l2[] = { { 2, 'i', -10000, 0 }, { 3, 'i', -10000, 0 }, { 4, 'f', 0, 10 }, { 5, 'f', 0.1f, 20 }, { 6, 'f', 0.1f, 2 }, { 7, 'i', -10000, 0 }, { 8, 'f', 0, 0.3f }, { 9, 'i', -10000, 0 },
               { 10, 'f', 0, 0.1f }, { 11, 'i', 0, 25 }, { 11, 'i', 0, 25 }, { 11, 'i', 0, 25 }, { 12, 'f', 1, 100 }, { 13, 'f', 0, 1 }, { 14, 'f', -100, 0 }, { 15, 'i', 0, 0x3f } },
    s_b2[] = { { 2, 'i', -10000, 0 }, { 3, 'i', -10000, 0 }, { 4, 'i', -10000, 0 }, { 5, 'i', -10000, 0 }, { 6, 'f', 0, 10 }, { 7, 'i', -10000, 0 }, { 8, 'f', 0, 1 }, { 9, 'i', -10000, 0 },
               { 10, 'f', 0, 1 }, { 11, 'f', 0, 10 }, { 12, 'i', -10000, 0 }, { 13, 'f', 0, 10 }, { 14, 'i', 0, 7 } },
    s_l3[] = { { 2, 'i', 0, 25 }, { 2, 'i', 0, 25 }, { 2, 'i', 0, 25 }, { 3, 'f', 1, 100 }, { 4, 'f', 0, 1 }, { 5, 'i', -10000, 0 }, { 6, 'i', -10000, 0 }, { 7, 'i', -10000, 0 }, { 8, 'f', 0.1f, 20 },
               { 9, 'f', 0.1f, 2 }, { 10, 'f', 0.1f, 2 }, { 11, 'i', -10000, 0 }, { 12, 'f', 0, 0.3f }, { 14, 'i', -10000, 0 }, { 15, 'f', 0, 0.1f }, { 17, 'f', 0.075f, 0.25f }, { 18, 'f', 0, 1 },
               { 19, 'f', 0.04f, 4 }, { 20, 'f', 0, 1 }, { 21, 'f', -100, 0 }, { 22, 'f', 1000, 20000 }, { 23, 'f', 20, 1000 }, { 24, 'f', 0, 10 }, { 25, 'i', 0, 0xff } },
    s_b3[] = { { 5, 'i', -10000, 0 }, { 6, 'i', -10000, 0 }, { 7, 'i', -10000, 0 }, { 8, 'i', -10000, 0 }, { 9, 'i', -10000, 0 }, { 10, 'f', 0, 1 }, { 11, 'i', -10000, 0 }, { 12, 'f', 0, 1 },
               { 13, 'f', 0, 10 }, { 14, 'f', 0, 10 }, { 15, 'i', -10000, 0 }, { 16, 'f', 0, 1 }, { 17, 'i', -10000, 0 }, { 18, 'f', 0, 10 }, { 19, 'f', 0, 10 }, { 20, 'f', 0, 10 }, { 21, 'f', 0, 10 },
               { 22, 'i', 0, 7 } };
static const struct { const prop *p; int n; const char *name; } s_props[8] = {
#define PROPS(a, name) { a, sizeof(a) / sizeof(a[0]), name }
    PROPS(s_l1, "EAX 1 listener"), PROPS(s_b1, "EAX 1 buffer"), PROPS(s_l2, "EAX 2 listener"), PROPS(s_b2, "EAX 2 buffer"),
    PROPS(s_l3, "EAX 3 listener"), PROPS(s_b3, "EAX 3 buffer"), PROPS(s_l3, "EAX 4 slot 0"), PROPS(s_b3, "EAX 4 source") };
static void eax_set(thr *t, IKsPropertySet *ks, int set)
{
    const prop *p = &s_props[set].p[rn(t, s_props[set].n)];
    union { float f; LONG i; } v, back = { .i = 0 };
    ULONG got = 0;
    if (p->kind == 'f') v.f = rf(t, p->lo, p->hi); else v.i = (LONG)p->lo + rn(t, (int)(p->hi - p->lo) + 1);
    const BOOL later = set > 1 && ONE_IN(t, 4);                 /* (EAX 1 has no deferred ones) */
    C(s_props[set].name, IKsPropertySet_Set(ks, &s_set[set], p->id | (later ? 0x80000000u : 0), NULL, 0, &v, 4));
    if (later && ONE_IN(t, 2)) C(s_props[set].name, IKsPropertySet_Set(ks, &s_set[set], 0, NULL, 0, NULL, 0));
    if (ONE_IN(t, 3)) C(s_props[set].name, IKsPropertySet_Get(ks, &s_set[set], p->id, NULL, 0, &back, 4, &got));
    COUNT(n_eax);
}
static void eax4_slots(thr *t, IKsPropertySet *ks)
{
    const GUID *slot = &s_set[8 + rn(t, 2)];
    LONG v = -rn(t, 3000);
    if (ONE_IN(t, 3)) {
        struct { GUID g; LONG volume, lock; DWORD flags; } all = { PICK(t, s_effect), v, 0, rn(t, 2) };
        C("EAX 4 slot, all", IKsPropertySet_Set(ks, slot, 0x10001, NULL, 0, &all, sizeof(all)));
    } else if (ONE_IN(t, 2)) C("EAX 4 slot, effect", IKsPropertySet_Set(ks, slot, 0x10002, NULL, 0, (void *)&PICK(t, s_effect), sizeof(GUID)));
    else C("EAX 4 slot, volume", IKsPropertySet_Set(ks, slot, 0x10003, NULL, 0, &v, 4));
}
static void eax_thread(thr *t)
{
    voice own[4];
    memset(own, 0, sizeof(own));
    for (int k = 0; k < 4; k++) {                               /* (so that there is something to hear it on without the ds part) */
        do { t->frame++; reseed(t); let(&own[k]); if (!make_voice(t, g_ds, &own[k], FALSE)) return; } while (!own[k].b3);
        C("Play", IDirectSoundBuffer_Play(own[k].b, 0, 0, DSBPLAY_LOOPING));
    }
    while (next_frame(t, 50)) {
        /* mostly one version at a time, as a game has it; another every two seconds */
        const int ver = ONE_IN(t, 40) ? rn(t, 4) : (int)(t->frame / 40 + g_seed + g_round) % 4;
        for (int k = 0; k < 6; k++) {
            voice v;
            IKsPropertySet *ks = NULL;
            if (k == 0 || !(g_parts & DS)) more_refs(&own[rn(t, 4)], &v);
            else if (!hold(&g_voice[rn(t, g_voices)], &v) || !v.b3) { let(&v); continue; }
            if (SUCCEEDED(C("QueryInterface", IDirectSoundBuffer_QueryInterface(v.b, &IID_IKsPropertySet, (void **)&ks)))) {
                if (k == 0) eax_set(t, ks, ver * 2);
                if (k == 0 && ver == 3 && ONE_IN(t, 3)) eax4_slots(t, ks);
                eax_set(t, ks, ver * 2 + 1);
                if (ver == 3 && ONE_IN(t, 4)) {
                    const GUID to[2] = { ONE_IN(t, 2) ? s_primary_slot : s_set[6], s_set[8 + rn(t, 2)] };
                    C("EAX 4 source, slots", IKsPropertySet_Set(ks, &s_set[7], 27, NULL, 0, (void *)to, sizeof(to)));
                    struct { GUID g; LONG room, hf; } send = { to[1], -rn(t, 5000), -rn(t, 5000) };
                    C("EAX 4 source, send", IKsPropertySet_Set(ks, &s_set[7], 23, NULL, 0, &send, sizeof(send)));
                }
                LET(ks);
            }
            let(&v);
        }
        if (s_taken) for (int k = 0; k < 4; k++) {
            DWORD st = 0;
            if (SUCCEEDED(IDirectSoundBuffer_GetStatus(own[k].b, &st)) && st & DSBSTATUS_BUFFERLOST && restored(own[k].b, own[k].bytes, own[k].bits))
                C("Play", IDirectSoundBuffer_Play(own[k].b, 0, 0, DSBPLAY_LOOPING));
        }
    }
    for (int k = 0; k < 4; k++) let(&own[k]);
}

/* ------------------------------------------------------------------ DirectMusic */
enum { SONGS = 6, IN_MEMORY = 3 };          /* the first in files, the others in memory */
static BYTE s_song[SONGS][4096];
static DWORD s_song_n[SONGS];
static WCHAR s_song_file[SONGS][MAX_PATH];
static IDirectMusicLoader8 *g_loader;
static IDirectMusicPerformance8 *g_perf;
static struct { CRITICAL_SECTION cs; IDirectMusicSegment8 *s; } g_song[6];
/* a MIDI file: some bars of notes on four channels and the drums, soft */
static DWORD make_song(u64 seed, BYTE *b)
{
    thr r = { .rng = seed | 1 };
    BYTE *p = b;
#define PUT(...) do { const BYTE x_[] = { __VA_ARGS__ }; memcpy(p, x_, sizeof(x_)); p += sizeof(x_); } while (0)
    PUT('M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 1, 0xe0, 'M', 'T', 'r', 'k', 0, 0, 0, 0);
    BYTE *track = p;
    for (int k = 0; k < 8; k++) rnd(&r);
    PUT(0, 0xff, 0x51, 3, 6 + rn(&r, 4), 0, 0);
    for (int c = 0; c < 4; c++) { PUT(0, 0xc0 | c, rn(&r, 128)); PUT(0, 0xb0 | c, 10, rn(&r, 128)); }
    for (int k = 0, bars = 4 + rn(&r, 16); k < bars * 4; k++) {
        const int c = ONE_IN(&r, 4) ? 9 : rn(&r, 4), n = c == 9 ? 35 + rn(&r, 30) : 40 + rn(&r, 40);
        PUT(0, 0x90 | c, n, 20 + rn(&r, 40));
        if (ONE_IN(&r, 6)) PUT(0, 0xe0 | c, rn(&r, 128), 32 + rn(&r, 64));
        PUT(0x81, 0x70, 0x80 | c, n, 0);                        /* (240 ticks: half a beat) */
    }
    PUT(0, 0xff, 0x2f, 0);
    const DWORD n = (DWORD)(p - track);
    track[-2] = (BYTE)(n >> 8); track[-1] = (BYTE)n;
    return (DWORD)(p - b);
}
static void make_songs(void)
{
    WCHAR dir[MAX_PATH] = L"";
    GetTempPathW(MAX_PATH - 40, dir);
    for (int k = 0; k < SONGS; k++) {
        s_song_n[k] = make_song(g_seed * 977 + k * 0x9e3779b9u, s_song[k]);
        if (k >= IN_MEMORY) continue;
        DWORD n = 0;
        wsprintfW(s_song_file[k], L"%srealstress%lu_%d.mid", dir, GetCurrentProcessId(), k);
        HANDLE f = CreateFileW(s_song_file[k], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) { WriteFile(f, s_song[k], s_song_n[k], &n, NULL); CloseHandle(f); }
        if (n != s_song_n[k]) { say("(no room for a song in %%TEMP%%: played from memory)\n"); s_song_file[k][0] = 0; }
    }
}
static IDirectMusicSegment8 *load_song(int k)
{
    IDirectMusicSegment8 *s = NULL;
    if (k < IN_MEMORY && s_song_file[k][0]) {
        C("LoadObjectFromFile", IDirectMusicLoader8_LoadObjectFromFile(g_loader, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, s_song_file[k], (void **)&s));
        return s;
    }
    DMUS_OBJECTDESC d = { .dwSize = sizeof(d), .dwValidData = DMUS_OBJ_CLASS | DMUS_OBJ_MEMORY, .guidClass = CLSID_DirectMusicSegment };
    d.llMemLength = s_song_n[k]; d.pbMemData = s_song[k];
    C("GetObject", IDirectMusicLoader8_GetObject(g_loader, &d, &IID_IDirectMusicSegment8, (void **)&s));
    return s;
}
static IDirectMusicSegment8 *hold_song(int k)
{
    EnterCriticalSection(&g_song[k].cs);
    IDirectMusicSegment8 *s = g_song[k].s;
    if (s) IDirectMusicSegment8_AddRef(s);
    LeaveCriticalSection(&g_song[k].cs);
    return s;
}
static void put_song(int k, IDirectMusicSegment8 *s)
{
    EnterCriticalSection(&g_song[k].cs);
    IDirectMusicSegment8 *old = g_song[k].s;
    g_song[k].s = s;
    LeaveCriticalSection(&g_song[k].cs);
    LET(old);
}
static void music_open(void)
{
    if (FAILED(C("make the loader", CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicLoader8, (void **)&g_loader))) ||
        FAILED(C("make the performance", CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicPerformance8, (void **)&g_perf)))) return;
    if (FAILED(C("InitAudio", IDirectMusicPerformance8_InitAudio(g_perf, NULL, NULL, g_w, DMUS_APATH_SHARED_STEREOPLUSREVERB, 64, DMUS_AUDIOF_ALL, NULL)))) { LET(g_perf); return; }
    long v = -1200;
    C("SetGlobalParam", IDirectMusicPerformance8_SetGlobalParam(g_perf, &GUID_PerfMasterVolume, &v, sizeof(v)));
}
static void music_close(void)
{
    for (int k = 0; k < 6; k++) put_song(k, NULL);
    if (g_perf) C("CloseDown", IDirectMusicPerformance8_CloseDown(g_perf));
    LET(g_perf); LET(g_loader);
}
static void music_player(thr *t)
{
    while (g_perf && next_frame(t, 100)) {
        const int k = rn(t, 6);
        IDirectMusicSegment8 *s = hold_song(k);
        IDirectMusicSegmentState *st = NULL;
        IDirectMusicAudioPath *path = NULL;
        switch (rn(t, 8)) {
        case 0: case 1: case 2:                                 /* a song (another than it had) */
            LET(s);
            if (!(s = load_song(rn(t, SONGS)))) break;
            C("Download", IDirectMusicSegment8_Download(s, (IUnknown *)g_perf));
            C("PlaySegmentEx", IDirectMusicPerformance8_PlaySegmentEx(g_perf, (IUnknown *)s, NULL, NULL, PICK(t, ((DWORD[]){ 0, DMUS_SEGF_SECONDARY, DMUS_SEGF_SECONDARY | DMUS_SEGF_BEAT, DMUS_SEGF_QUEUE })), 0, &st, NULL, NULL));
            IDirectMusicSegment8_AddRef(s);
            put_song(k, s);
            COUNT(n_songs);
            break;
        case 3: if (s) C("StopEx", IDirectMusicPerformance8_StopEx(g_perf, (IUnknown *)s, 0, ONE_IN(t, 2) ? DMUS_SEGF_BEAT : 0)); break;
        case 4:                                                 /* let go of, playing or not */
            if (s) C("Unload", IDirectMusicSegment8_Unload(s, (IUnknown *)g_perf));
            put_song(k, NULL);
            break;
        case 5:                                                 /* on a path of its own, in space */
            if (!s || FAILED(C("CreateStandardAudioPath", IDirectMusicPerformance8_CreateStandardAudioPath(g_perf, ONE_IN(t, 2) ? DMUS_APATH_DYNAMIC_3D : DMUS_APATH_DYNAMIC_STEREO, 16, TRUE, &path)))) break;
            C("audiopath SetVolume", IDirectMusicAudioPath_SetVolume(path, -600 - rn(t, 2000), rn(t, 200)));
            C("PlaySegmentEx", IDirectMusicPerformance8_PlaySegmentEx(g_perf, (IUnknown *)s, NULL, NULL, DMUS_SEGF_SECONDARY, 0, &st, NULL, (IUnknown *)path));
            break;
        case 6: if (s) (void)N("IsPlaying", IDirectMusicPerformance8_IsPlaying(g_perf, (IDirectMusicSegment *)s, NULL)); break;
        default: if (ONE_IN(t, 6)) C("Stop", IDirectMusicPerformance8_Stop(g_perf, NULL, NULL, 0, 0)); break;
        }
        LET(path); LET(st); LET(s);
    }
}
static void music_changer(thr *t)
{
    while (g_perf && next_frame(t, 40)) {
        IDirectMusicSegment8 *s = hold_song(rn(t, 6)), *twin = NULL;
        MUSIC_TIME len = 0, now = 0;
        REFERENCE_TIME rt = 0;
        float tempo = rf(t, 0.5f, 2);
        switch (rn(t, 9)) {
        case 0: if (s) C("SetRepeats", IDirectMusicSegment8_SetRepeats(s, rn(t, 5))); break;
        case 1: if (s && SUCCEEDED(C("GetLength", IDirectMusicSegment8_GetLength(s, &len))) && len > 8) C("SetLoopPoints", IDirectMusicSegment8_SetLoopPoints(s, rn(t, len / 4), len / 2 + rn(t, len / 4))); break;
        case 2: if (s && SUCCEEDED(C("GetLength", IDirectMusicSegment8_GetLength(s, &len))) && len > 8) C("SetStartPoint", IDirectMusicSegment8_SetStartPoint(s, rn(t, len / 2))); break;
        case 3: C("SetGlobalParam", IDirectMusicPerformance8_SetGlobalParam(g_perf, &GUID_PerfMasterTempo, &tempo, sizeof(tempo))); break;
        case 4: C("GetTime", IDirectMusicPerformance8_GetTime(g_perf, &rt, &now)); break;
        case 5: if (s && SUCCEEDED(C("Clone", IDirectMusicSegment8_Clone(s, 0, 0, (IDirectMusicSegment **)&twin)))) C("PlaySegment", IDirectMusicPerformance8_PlaySegment(g_perf, (IDirectMusicSegment *)twin, DMUS_SEGF_SECONDARY, 0, NULL)); break;
        case 6: if (ONE_IN(t, 4)) C("ClearCache", IDirectMusicLoader8_ClearCache(g_loader, ONE_IN(t, 2) ? &GUID_DirectMusicAllTypes : &CLSID_DirectMusicSegment)); break;
        case 7: if (ONE_IN(t, 4)) N("CollectGarbage", (IDirectMusicLoader8_CollectGarbage(g_loader), 0)); break;
        default: if (s && ONE_IN(t, 4)) CE("ReleaseObjectByUnknown", DMUS_E_LOADER_OBJECTNOTFOUND, IDirectMusicLoader8_ReleaseObjectByUnknown(g_loader, (IUnknown *)s)); break;
        }
        LET(twin); LET(s);
    }
}

/* soak: a song that repeats for ever, on a loader and a performance of its own */
static void music_forever(thr *t)
{
    IDirectMusicLoader8 *l = NULL;
    IDirectMusicPerformance8 *p = NULL;
    IDirectMusicSegment8 *s = NULL;
    long v = -1800;
    DMUS_OBJECTDESC d = { .dwSize = sizeof(d), .dwValidData = DMUS_OBJ_CLASS | DMUS_OBJ_MEMORY, .guidClass = CLSID_DirectMusicSegment };
    d.llMemLength = s_song_n[0]; d.pbMemData = s_song[0];
    BOOL ok = SUCCEEDED(C("make the loader", CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicLoader8, (void **)&l))) &&
              SUCCEEDED(C("make the performance", CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicPerformance8, (void **)&p))) &&
              SUCCEEDED(C("InitAudio", IDirectMusicPerformance8_InitAudio(p, NULL, NULL, g_w, DMUS_APATH_SHARED_STEREOPLUSREVERB, 64, DMUS_AUDIOF_ALL, NULL))) &&
              SUCCEEDED(C("SetGlobalParam", IDirectMusicPerformance8_SetGlobalParam(p, &GUID_PerfMasterVolume, &v, sizeof(v)))) &&
              SUCCEEDED(C("GetObject", IDirectMusicLoader8_GetObject(l, &d, &IID_IDirectMusicSegment8, (void **)&s))) &&
              SUCCEEDED(C("Download", IDirectMusicSegment8_Download(s, (IUnknown *)p))) &&
              SUCCEEDED(C("SetRepeats", IDirectMusicSegment8_SetRepeats(s, DMUS_SEG_REPEAT_INFINITE))) &&
              SUCCEEDED(C("PlaySegmentEx", IDirectMusicPerformance8_PlaySegmentEx(p, (IUnknown *)s, NULL, NULL, 0, 0, NULL, NULL, NULL)));
    if (!ok) fail("a song for the whole run could not be played");
    MUSIC_TIME was = 0, first = 0;
    REFERENCE_TIME rt = 0, rfirst = 0;
    double began = ms_now();
    while (ok && next_frame(t, 1000)) {
        MUSIC_TIME now = 0;
        if (FAILED(C("GetTime", IDirectMusicPerformance8_GetTime(p, &rt, &now)))) continue;
        if (t->frame == 4) { first = now; rfirst = rt; began = ms_now(); }
        if (t->frame > 5 && now <= was) { fail("the music's time stood still or went back (%ld after %ld)", now, was); ok = FALSE; }
        if (t->frame > 5 && fabs((double)(rt - rfirst) / 10000 - (ms_now() - began)) > 1000) { fail("the music's clock is over a second off after %.0f s", (ms_now() - began) / 1000); ok = FALSE; }
        was = now;
        if (t->frame > 5 && (HRESULT)N("IsPlaying", IDirectMusicPerformance8_IsPlaying(p, (IDirectMusicSegment *)s, NULL)) != S_OK) { fail("the song that repeats for ever has stopped (%ld ticks after its start)", now - first); ok = FALSE; }
    }
    if (s && p) C("Unload", IDirectMusicSegment8_Unload(s, (IUnknown *)p));
    LET(s);
    if (p) C("CloseDown", IDirectMusicPerformance8_CloseDown(p));
    LET(p); LET(l);
}

/* ------------------------------------------------------------------ A3D */
DEFINE_GUID(C_A3dApi, 0x92fa2c24, 0x253c, 0x11d2, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
DEFINE_GUID(I_A3d4, 0xe4c40280, 0xccba, 0x11d2, 0x9d, 0xcf, 0x00, 0x50, 0x04, 0x11, 0x58, 0x2f);
DEFINE_GUID(I_Geom, 0xc398e561, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
DEFINE_GUID(I_Listener, 0xc398e563, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
DEFINE_GUID(C_A3d, 0xd8f1eee0, 0xf634, 0x11cf, 0x87, 0x00, 0x00, 0xa0, 0x24, 0x5d, 0x91, 0x8b);
DEFINE_GUID(I_A3d, 0xd8f1eee1, 0xf634, 0x11cf, 0x87, 0x00, 0x00, 0xa0, 0x24, 0x5d, 0x91, 0x8b);
/* the methods called here, by their place in the interface (tests/a3dtest.c has them all) */
enum { ROOT_Clear = 12, ROOT_Flush = 13, ROOT_Init = 15, ROOT_NewSource = 17, ROOT_DuplicateSource = 18, ROOT_SetCooperativeLevel = 19, ROOT_SetMaxReflectionDelayTime = 21,
       ROOT_SetCoordinateSystem = 23, ROOT_SetOutputGain = 25, ROOT_SetEq = 38 };
enum { SRC_AllocateWaveData = 5, SRC_SetWaveFormat = 7, SRC_Lock = 11, SRC_Unlock = 12, SRC_Play = 13, SRC_Stop = 14, SRC_Rewind = 15, SRC_SetWavePosition = 18, SRC_SetPosition3f = 20,
       SRC_SetVelocity3f = 32, SRC_SetCone = 36, SRC_SetMinMaxDistance = 38, SRC_SetGain = 40, SRC_SetPitch = 42, SRC_SetEq = 48, SRC_SetRenderMode = 52, SRC_GetAudibility = 54,
       SRC_GetOcclusionFactor = 55, SRC_GetStatus = 56, SRC_SetPanValues = 57, SRC_SetWaveEvent = 59, SRC_ClearWaveEvents = 60 };
enum { LST_SetPosition3f = 3, LST_SetOrientation6f = 11, LST_SetVelocity3f = 15 };
enum { GEOM_Enable = 3, GEOM_PushMatrix = 14, GEOM_PopMatrix = 15, GEOM_Translate3f = 20, GEOM_Begin = 26, GEOM_End = 27, GEOM_Vertex3f = 28, GEOM_Tag = 32, GEOM_SetOpeningFactorf = 33,
       GEOM_NewMaterial = 35, GEOM_BindMaterial = 36, GEOM_NewList = 37 };
enum { MAT_SetReflectance = 12, MAT_SetTransmittance = 14 };
enum { LIST_Begin = 3, LIST_End, LIST_Call };
#define A3(o, m, ...)       A3E(o, m, S_OK, ##__VA_ARGS__)
#define A3E(o, m, may, ...) CE(#m, may, call_raw(o, m, sizeof((arg[]){ D(0), ##__VA_ARGS__ }) / sizeof(arg) - 1, (arg[]){ D(0), ##__VA_ARGS__ } + 1))
#define NATIVE 0x80040041u                  /* what a source's 3D calls answer while it is native */
#define NOT_NATIVE 0x80040042u              /* and its pan while it is not */
enum { SOURCES = 24, LISTS = 4 };
static void *volatile s_give[32];           /* for the other thread to let go of */
static void give(thr *t, void *o) { void *old = InterlockedExchangePointer((void *volatile *)&s_give[rn(t, 32)], o); LET(old); }
static void wall(void *g, float x, float z, float half, int across)
{
    A3(g, GEOM_Begin, D(4));
    for (int k = 0; k < 4; k++) {
        const float a = k == 1 || k == 2 ? half : -half, b = k > 1 ? 3 : -3;
        A3(g, GEOM_Vertex3f, F(across ? x : x + a), F(b), F(across ? z + a : z));
    }
    A3(g, GEOM_End);
}
static void *a3d_source(thr *t, void *r, HANDLE ev)
{
    void *s = NULL, *p = NULL;
    DWORD n = 0;
    WAVEFORMATEX f = pcm(PICK(t, ((DWORD[]){ 11025, 22050, 44100 })), 1, (WORD)(ONE_IN(t, 4) ? 8 : 16));
    if (FAILED(A3(r, ROOT_NewSource, D(ONE_IN(t, 6)), P(&s)))) return NULL;
    A3(s, SRC_SetWaveFormat, P(&f));
    const DWORD bytes = f.nAvgBytesPerSec / 100 * (10 + rn(t, 150)) / f.nBlockAlign * f.nBlockAlign;
    if (FAILED(A3(s, SRC_AllocateWaveData, D(bytes)))) { LET(s); return NULL; }
    if (SUCCEEDED(A3(s, SRC_Lock, D(0), D(0), P(&p), P(&n), P(NULL), P(NULL), D(DSBLOCK_ENTIREBUFFER)))) { tone(p, n, f.wBitsPerSample, 20 + rn(t, 300)); A3(s, SRC_Unlock, P(p), D(n), P(NULL), D(0)); }
    A3(s, SRC_SetGain, F(rf(t, 0.02f, 0.2f)));
    if (ev && ONE_IN(t, 2)) A3(s, SRC_SetWaveEvent, D(ONE_IN(t, 2) ? 0xffffffffu : bytes / 2), P(ev));
    COUNT(n_sources);
    return s;
}
static void a3d_two(thr *t)
{
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    while (!g_stop) {
        void *r = NULL, *lst = NULL, *g = NULL, *mat[3] = { NULL }, *s[SOURCES] = { NULL }, *l[LISTS] = { NULL };
        if (FAILED(C("make A3D 2.0", CoCreateInstance(&C_A3dApi, NULL, CLSCTX_INPROC_SERVER, &I_A3d4, &r))) || !r) break;
        BOOL ok = SUCCEEDED(A3(r, ROOT_Init, P(NULL), D(0xc2), D(0)));
        ok &= SUCCEEDED(A3(r, ROOT_SetCooperativeLevel, P(g_w), D(1)));
        A3(r, ROOT_SetCoordinateSystem, D(1));
        ok &= SUCCEEDED(A3(r, 0, P(&I_Listener), P(&lst)));
        ok &= SUCCEEDED(A3(r, 0, P(&I_Geom), P(&g)));
        if (ok) {
            A3(g, GEOM_Enable, D(0x40)); A3(g, GEOM_Enable, D(2));
            A3(r, ROOT_SetMaxReflectionDelayTime, F(1)); A3(r, ROOT_SetOutputGain, F(0.5f));
            for (int k = 0; k < 3; k++) if (SUCCEEDED(A3(g, GEOM_NewMaterial, P(&mat[k])))) { A3(mat[k], MAT_SetReflectance, F(0.4f * k), F(0.3f * k)); A3(mat[k], MAT_SetTransmittance, F(0.2f * (2 - k)), F(0.1f)); }
        }
        /* a level lasts a third of a round */
        const double end = ms_now() + g_cycle_s * 340;
        while (ok && next_frame(t, 1000.0 / 60) && ms_now() < end) {
            const float a = t->frame / 90.0f;
            WaitForSingleObject(ev, 0);
            A3(lst, LST_SetPosition3f, F(4 * sinf(a)), F(0), F(4 * cosf(a)));
            A3(lst, LST_SetOrientation6f, F(sinf(a)), F(0), F(cosf(a)), F(0), F(1), F(0));
            A3(lst, LST_SetVelocity3f, F(4 * cosf(a)), F(0), F(-4 * sinf(a)));
            for (int k = 0; k < 4; k++) {
                const int n = rn(t, SOURCES);
                if (!s[n]) {
                    if (ONE_IN(t, 4) && s[(n + 1) % SOURCES]) { if (SUCCEEDED(A3(r, ROOT_DuplicateSource, P(s[(n + 1) % SOURCES]), P(&s[n])))) COUNT(n_sources); }
                    else s[n] = a3d_source(t, r, ev);
                    if (s[n]) A3(s[n], SRC_Play, D(rn(t, 2)));
                    continue;
                }
                float v[2] = { rf(t, 0, 1), rf(t, 0, 1) }, o = 0;
                DWORD st = 0;
                switch (rn(t, 14)) {
                case 0: give(t, s[n]); s[n] = NULL; break;
                case 1: A3(s[n], SRC_Stop); break;
                case 2: case 3: A3(s[n], SRC_Play, D(rn(t, 2))); break;
                case 4: A3(s[n], SRC_SetRenderMode, D(ONE_IN(t, 2) ? 0x20 : 0xc)); break;
                case 5: A3(s[n], SRC_SetPitch, F(rf(t, 0.25f, 4))); break;
                case 6: A3E(s[n], SRC_SetEq, NATIVE, F(v[0])); break;
                case 7: A3(s[n], SRC_GetStatus, P(&st)); A3E(s[n], SRC_GetOcclusionFactor, NATIVE, P(&o)); A3(s[n], SRC_GetAudibility, P(&o)); break;
                case 8: A3E(s[n], SRC_SetPanValues, NOT_NATIVE, D(2), P(v)); break;
                case 9: A3E(s[n], SRC_SetCone, NATIVE, F(v[0] * 60), F(60 + v[1] * 120), F(v[0])); break;
                case 10: if (ONE_IN(t, 2)) A3(s[n], SRC_ClearWaveEvents); else A3(s[n], SRC_SetWaveEvent, D(rn(t, 1000) * 2), P(ev)); break;
                case 11: A3(s[n], SRC_Rewind); break;
                default:
                    A3E(s[n], SRC_SetPosition3f, NATIVE, F(rf(t, -15, 15)), F(rf(t, -2, 2)), F(rf(t, -15, 15)));
                    A3E(s[n], SRC_SetVelocity3f, NATIVE, F(rf(t, -10, 10)), F(0), F(rf(t, -10, 10)));
                }
            }
            /* the level, handed over again each frame: a room, walls in it, and lists */
            A3(r, ROOT_Clear);
            A3(g, GEOM_BindMaterial, P(mat[2]));
            A3(g, GEOM_Tag, D(1)); wall(g, 0, 18, 18, 0); A3(g, GEOM_Tag, D(2)); wall(g, 0, -18, 18, 0);
            A3(g, GEOM_Tag, D(3)); wall(g, 18, 0, 18, 1); A3(g, GEOM_Tag, D(4)); wall(g, -18, 0, 18, 1);
            A3(g, GEOM_Tag, D(0));
            A3(g, GEOM_PushMatrix);
            A3(g, GEOM_Translate3f, F(3 * sinf(a * 2)), F(0), F(0));
            A3(g, GEOM_BindMaterial, P(mat[rn(t, 3)]));
            wall(g, 0, 7, 4, 0);
            A3(g, GEOM_PopMatrix);
            if (ONE_IN(t, 30)) {                                /* a list made, the old one let go of elsewhere, perhaps while it is called */
                const int n = rn(t, LISTS);
                if (l[n]) { give(t, l[n]); l[n] = NULL; }
                if (SUCCEEDED(A3(g, GEOM_NewList, P(&l[n])))) {
                    A3(l[n], LIST_Begin);
                    A3(g, GEOM_BindMaterial, P(mat[rn(t, 3)]));
                    for (int k = 0; k < 10; k++) wall(g, rf(t, -15, 15), rf(t, -15, 15), rf(t, 0.5f, 5), rn(t, 2));
                    A3(l[n], LIST_End);
                }
            }
            for (int k = 0; k < LISTS; k++) if (l[k]) A3(l[k], LIST_Call);
            A3(r, ROOT_Flush);
        }
        for (int k = 0; k < SOURCES; k++) if (s[k]) { if (ONE_IN(t, 2)) give(t, s[k]); else LET(s[k]); }
        for (int k = 0; k < 3; k++) LET(mat[k]);
        for (int k = 0; k < LISTS / 2; k++) LET(l[k]);
        LET(g); LET(lst); LET(r);                               /* (with sources and lists of its own still to be let go of) */
        for (int k = 0; k < LISTS; k++) LET(l[k]);
        t->frame++;
        if (!ok) break;
    }
    for (int k = 0; k < 32; k++) { void *o = InterlockedExchangePointer((void *volatile *)&s_give[k], NULL); LET(o); }
    CloseHandle(ev);
}
/* soak: a room with four sources that play from the beginning to the end */
static void a3d_forever(thr *t)
{
    void *r = NULL, *lst = NULL, *g = NULL, *mat = NULL, *s[4] = { NULL };
    BOOL told = FALSE;
    if (SUCCEEDED(C("make A3D 2.0", CoCreateInstance(&C_A3dApi, NULL, CLSCTX_INPROC_SERVER, &I_A3d4, &r))) && r && SUCCEEDED(A3(r, ROOT_Init, P(NULL), D(0xc2), D(0))) &&
        SUCCEEDED(A3(r, ROOT_SetCooperativeLevel, P(g_w), D(1))) && SUCCEEDED(A3(r, 0, P(&I_Listener), P(&lst))) && SUCCEEDED(A3(r, 0, P(&I_Geom), P(&g)))) {
        A3(g, GEOM_Enable, D(0x40)); A3(g, GEOM_Enable, D(2));
        if (SUCCEEDED(A3(g, GEOM_NewMaterial, P(&mat)))) { A3(mat, MAT_SetReflectance, F(0.6f), F(0.4f)); A3(mat, MAT_SetTransmittance, F(0.3f), F(0.1f)); }
        for (int k = 0; k < 4; k++) if ((s[k] = a3d_source(t, r, NULL))) { A3(s[k], SRC_ClearWaveEvents); A3(s[k], SRC_SetRenderMode, D(0xc)); A3(s[k], SRC_SetGain, F(0.05f)); A3(s[k], SRC_Play, D(1)); }
        while (next_frame(t, 1000.0 / 30)) {
            const float a = t->frame / 60.0f;
            A3(lst, LST_SetPosition3f, F(3 * sinf(a)), F(0), F(3 * cosf(a)));
            for (int k = 0; k < 4; k++) if (s[k]) {
                DWORD st = 0;
                A3(s[k], SRC_SetPosition3f, F(8 * sinf(a / 3 + k)), F(0), F(8 * cosf(a / 3 + k)));
                if (t->frame > 30 && t->frame % 30 == 0 && SUCCEEDED(A3(s[k], SRC_GetStatus, P(&st))) && !(st & 1) && !told) { told = TRUE; fail("an A3D source played since the start has stopped (status %lx)", st); }
            }
            A3(r, ROOT_Clear);
            A3(g, GEOM_BindMaterial, P(mat));
            A3(g, GEOM_Tag, D(1)); wall(g, 0, 12, 12, 0); A3(g, GEOM_Tag, D(2)); wall(g, 12, 0, 12, 1); A3(g, GEOM_Tag, D(0)); wall(g, 0, 4, 2, 0);
            A3(r, ROOT_Flush);
        }
    } else fail("A3D for the whole run could not be made");
    for (int k = 0; k < 4; k++) LET(s[k]);
    LET(mat); LET(g); LET(lst); LET(r);
}
static void a3d_releaser(thr *t)
{
    while (next_frame(t, 3)) { void *o = InterlockedExchangePointer((void *volatile *)&s_give[t->frame % 32], NULL); LET(o); }
}
/* A3D 1.x: a DirectSound of A3D's */
static void a3d_one(thr *t)
{
    while (next_frame(t, 100)) {
        IDirectSound8 *ds = NULL;
        void *a = NULL;
        IDirectSoundBuffer *prim = NULL;
        IDirectSound3DListener *l = NULL;
        voice v[8];
        memset(v, 0, sizeof(v));
        if (FAILED(C("make A3D 1.x", CoCreateInstance(&C_A3d, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectSound, (void **)&ds)))) break;
        DSBUFFERDESC d = { .dwSize = sizeof(d), .dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D };
        if (SUCCEEDED(C("Initialize", IDirectSound_Initialize((IDirectSound *)ds, NULL))) && SUCCEEDED(C("SetCooperativeLevel", IDirectSound8_SetCooperativeLevel(ds, g_w, DSSCL_PRIORITY))) &&
            SUCCEEDED(C("CreateSoundBuffer", IDirectSound8_CreateSoundBuffer(ds, &d, &prim, NULL))) &&
            SUCCEEDED(C("QueryInterface", IDirectSoundBuffer_QueryInterface(prim, &IID_IDirectSound3DListener, (void **)&l)))) {
            C("QueryInterface", IDirectSound8_QueryInterface(ds, &I_A3d, &a));
            for (int k = 0; k < 8; k++) if (make_voice(t, ds, &v[k], FALSE)) play(t, &v[k]);
            const int frames = 60 + rn(t, 120);
            for (int n = 0; n < frames && next_frame(t, 1000.0 / 30); n++) {
                C("listener SetPosition", IDirectSound3DListener_SetPosition(l, rf(t, -3, 3), 0, rf(t, -3, 3), DS3D_DEFERRED));
                for (int k = 0; k < 8; k++) if (v[k].b3) place(t, &v[k], DS3D_DEFERRED);
                C("CommitDeferredSettings", IDirectSound3DListener_CommitDeferredSettings(l));
                if (a && ONE_IN(t, 20)) CE("SetHFAbsorbFactor", S_OK, call_raw(a, 7, 1, (arg[]){ F(rf(t, 0, 4)) }));
                if (ONE_IN(t, 10)) play(t, &v[rn(t, 8)]);
            }
        }
        for (int k = 0; k < 8; k++) let(&v[k]);
        LET(a); LET(l); LET(prim); LET(ds);
    }
}

/* ------------------------------------------------------------------ waveOut */
enum { WAVES = 3, HEADERS = 4 };
typedef struct { HWAVEOUT h; WAVEHDR hd[HEADERS]; BYTE *data; volatile LONG back; LONG given; double came, paused; int how; DWORD frames; } wave;
static void CALLBACK wave_cb(HWAVEOUT h, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
    wave *w = (wave *)inst;
    (void)h; (void)p2;
    if (msg != WOM_DONE) return;
    (void)p1;
    InterlockedIncrement(&w->back);
}
static void wave_open(thr *t, wave *w)
{
    WAVEFORMATEX f = pcm(PICK(t, ((DWORD[]){ 8000, 11025, 22050, 44100, 48000 })), (WORD)(1 + rn(t, 2)), (WORD)(ONE_IN(t, 2) ? 8 : 16));
    IMAADPCMWAVEFORMAT ima = { { WAVE_FORMAT_IMA_ADPCM, 1, 22050, 11100, 256, 4, 2 }, 505 };
    const BOOL coded = ONE_IN(t, 6);
    DWORD len = f.nSamplesPerSec / 20 * f.nBlockAlign;
    if (coded) len = 1024;
    w->frames = coded ? len / 256 * 505 : len / f.nBlockAlign;
    w->how = coded || rn(t, 2);
    if (coded ? WE("waveOutOpen, ADPCM", WAVERR_BADFORMAT, waveOutOpen(&w->h, WAVE_MAPPER, &ima.wfx, (DWORD_PTR)wave_cb, (DWORD_PTR)w, CALLBACK_FUNCTION))   /* (no codec on this machine) */
              : W("waveOutOpen", waveOutOpen(&w->h, WAVE_MAPPER, &f, w->how ? (DWORD_PTR)wave_cb : 0, (DWORD_PTR)w, w->how ? CALLBACK_FUNCTION : CALLBACK_NULL))) { w->h = NULL; return; }
    w->data = malloc(len * HEADERS);
    memset(w->hd, 0, sizeof(w->hd));
    if (coded) memset(w->data, 0, len * HEADERS); else tone(w->data, len * HEADERS, f.wBitsPerSample, 60 + rn(t, 100));
    for (int k = 0; k < HEADERS; k++) {
        w->hd[k].lpData = (LPSTR)w->data + k * len; w->hd[k].dwBufferLength = len;
        W("waveOutPrepareHeader", waveOutPrepareHeader(w->h, &w->hd[k], sizeof(WAVEHDR)));
        w->hd[k].dwFlags |= WHDR_DONE;
    }
    W("waveOutSetVolume", waveOutSetVolume(w->h, 0x10001000));
    w->came = ms_now(); w->paused = 0; w->back = w->given = 0;
}
static void wave_all_back(wave *w, const char *after)
{
    for (int k = 0; k < HEADERS; k++) if (!(w->hd[k].dwFlags & WHDR_DONE)) fail("a waveOut buffer was still queued after %s", after);
    if (g_served & WAVE && w->how && w->back != w->given) fail("after %s waveOut had called back for %ld buffers of %ld", after, w->back, w->given);    /* (reAL's come before it returns) */
}
static void wave_close(wave *w)
{
    W("waveOutReset", waveOutReset(w->h));
    wave_all_back(w, "waveOutReset");
    for (int k = 0; k < HEADERS; k++) W("waveOutUnprepareHeader", waveOutUnprepareHeader(w->h, &w->hd[k], sizeof(WAVEHDR)));
    W("waveOutClose", waveOutClose(w->h));
    free(w->data);
    w->h = NULL;
}
static void wave_thread(thr *t)
{
    wave *w = calloc(WAVES, sizeof(*w));
    BOOL told = FALSE;
    if (!w) return;
    while (next_frame(t, 10)) {
        const double now = ms_now();
        for (int n = 0; n < WAVES; n++) {
            wave *x = &w[n];
            if (!x->h) { if (t->lasts || ONE_IN(t, 20)) wave_open(t, x); continue; }
            for (int k = 0; k < HEADERS; k++) if (x->hd[k].dwFlags & WHDR_DONE) {
                x->hd[k].dwFlags &= ~WHDR_DONE;
                if (!W("waveOutWrite", waveOutWrite(x->h, &x->hd[k], sizeof(WAVEHDR)))) x->given++;
                x->came = now;
                COUNT(n_waves);
            }
            if (s_ref_still || x->paused) x->came = now;
            if (now - x->came > 1000) { fail("a waveOut stream gave no buffer back for 1 s"); x->came = now; }
            if (x->paused && now > x->paused) { x->paused = 0; W("waveOutRestart", waveOutRestart(x->h)); }
            MMTIME m = { .wType = TIME_SAMPLES };
            if (ONE_IN(t, 4)) {
                const DWORD given = (DWORD)x->given * x->frames;
                W("waveOutGetPosition", waveOutGetPosition(x->h, &m, sizeof(m)));
                /* (never reset: what has been given, but for what is still queued) */
                if (t->lasts && g_served & WAVE && m.wType == TIME_SAMPLES && given - m.u.sample > (HEADERS + 1) * x->frames && !told) { told = TRUE; fail("a waveOut stream played since the start is at %lu of the %lu samples it was given", m.u.sample, given); }
            }
            if (t->lasts) continue;
            if (ONE_IN(t, 400)) { W("waveOutReset", waveOutReset(x->h)); x->paused = 0; wave_all_back(x, "waveOutReset"); }
            else if (ONE_IN(t, 200)) { W("waveOutPause", waveOutPause(x->h)); x->paused = now + 20 + rn(t, 300); }
            else if (ONE_IN(t, 400)) wave_close(x);
        }
    }
    for (int n = 0; n < WAVES; n++) if (w[n].h) wave_close(&w[n]);
    free(w);
}

/* ------------------------------------------------------------------ MIDI */
static volatile LONG s_mback;
static void CALLBACK midi_cb(HMIDIOUT h, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2) { (void)h; (void)inst; (void)p1; (void)p2; if (msg == MOM_DONE) InterlockedIncrement(&s_mback); }
#define MIDI_BUSY (g_served & MIDI ? 0 : MMSYSERR_ALLOCATED)        /* (Windows' own synth plays for one at a time) */
static void midi_notes(thr *t)
{
    HMIDIOUT h[2] = { NULL, NULL };
    static BYTE gm_on[] = { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7 };
    while (next_frame(t, 25)) for (int k = 0; k < 2; k++) {
        if (!h[k]) { if (ONE_IN(t, 10) && WE("midiOutOpen", MIDI_BUSY, midiOutOpen(&h[k], MIDI_MAPPER, 0, 0, CALLBACK_NULL))) h[k] = NULL; continue; }
        const DWORD c = rn(t, 16), note_ = 30 + rn(t, 60);
        for (int j = rn(t, 4); j > 0; j--) {
            const DWORD msg = PICK(t, ((DWORD[]){ 0x90 | c | note_ << 8 | (DWORD)(15 + rn(t, 40)) << 16, 0x80 | c | note_ << 8, 0x90 | c | note_ << 8, 0xc0 | c | (DWORD)rn(t, 128) << 8,
                                                 0xe0 | c | (DWORD)rn(t, 128) << 16, 0xb0 | c | 10 << 8 | (DWORD)rn(t, 128) << 16, 0xb0 | c | 123 << 8, 0xb0 | c | 64 << 8 | (DWORD)rn(t, 128) << 16 }));
            W("midiOutShortMsg", midiOutShortMsg(h[k], msg));
            COUNT(n_notes);
        }
        if (ONE_IN(t, 100)) {
            MIDIHDR m = { .lpData = (LPSTR)gm_on, .dwBufferLength = sizeof(gm_on), .dwBytesRecorded = sizeof(gm_on) };
            W("midiOutPrepareHeader", midiOutPrepareHeader(h[k], &m, sizeof(m)));
            W("midiOutLongMsg", midiOutLongMsg(h[k], &m, sizeof(m)));
            for (int j = 0; j < 200 && !(m.dwFlags & MHDR_DONE); j++) Sleep(5);
            if (!(m.dwFlags & MHDR_DONE)) { fail("midiOutLongMsg did not give its buffer back in a second"); W("midiOutReset", midiOutReset(h[k])); }
            W("midiOutUnprepareHeader", midiOutUnprepareHeader(h[k], &m, sizeof(m)));
        }
        if (ONE_IN(t, 200)) W("midiOutReset", midiOutReset(h[k]));
        if (ONE_IN(t, 300)) { W("midiOutReset", midiOutReset(h[k])); W("midiOutClose", midiOutClose(h[k])); h[k] = NULL; }
    }
    for (int k = 0; k < 2; k++) if (h[k]) { W("midiOutReset", midiOutReset(h[k])); W("midiOutClose", midiOutClose(h[k])); }
}
static void midi_stream(thr *t)
{
    static DWORD both[2][2][3 * 32];
    DWORD (*const ev)[3 * 32] = both[t->lasts];
    DWORD tick = 0;
    MIDIHDR m[2];
    HMIDISTRM h = NULL;
    double came = 0;
    while (next_frame(t, 30)) {
        if (!h) {
            UINT dev = MIDI_MAPPER;
            if (!t->lasts && !ONE_IN(t, 10)) continue;
            if (WE("midiStreamOpen", MIDI_BUSY, midiStreamOpen(&h, &dev, 1, (DWORD_PTR)midi_cb, 0, CALLBACK_FUNCTION))) { h = NULL; continue; }
            for (int k = 0; k < 2; k++) {
                m[k] = (MIDIHDR){ .lpData = (LPSTR)ev[k], .dwBufferLength = sizeof(ev[k]), .dwBytesRecorded = sizeof(ev[k]) };
                W("midiOutPrepareHeader", midiOutPrepareHeader((HMIDIOUT)h, &m[k], sizeof(m[k])));
                m[k].dwFlags |= MHDR_DONE;
            }
            W("midiStreamRestart", midiStreamRestart(h));
            came = ms_now();
        }
        for (int k = 0; k < 2; k++) if (m[k].dwFlags & MHDR_DONE) {
            for (int j = 0; j < 32; j++) {                      /* 32 events, a note or its end every 30 ms or so */
                ev[k][j * 3] = 4 + rn(t, 6); ev[k][j * 3 + 1] = 0;
                ev[k][j * 3 + 2] = (MEVT_SHORTMSG << 24) | (j & 1 ? 0x80 : 0x90) | (DWORD)(40 + j / 2 * 2) << 8 | (DWORD)(j & 1 ? 0 : 30) << 16;
            }
            m[k].dwFlags &= ~MHDR_DONE;
            W("midiStreamOut", midiStreamOut(h, &m[k], sizeof(m[k])));
            came = ms_now();
            COUNT(n_notes);
        }
        if (ms_now() - came > 3000) { fail("a midiStream gave no buffer back for 3 s"); came = ms_now(); }
        MMTIME at = { .wType = TIME_TICKS };
        if (ONE_IN(t, 5) && !W("midiStreamPosition", midiStreamPosition(h, &at, sizeof(at))) && t->lasts && at.wType == TIME_TICKS) {
            if (at.u.ticks < tick) fail("the MIDI stream played since the start went back from tick %lu to %lu", tick, at.u.ticks);
            tick = at.u.ticks;
        }
        if (t->lasts) continue;
        if (ONE_IN(t, 80)) { W("midiStreamPause", midiStreamPause(h)); Sleep(rn(t, 100)); W("midiStreamRestart", midiStreamRestart(h)); }
        const BOOL shut = ONE_IN(t, 150);
        if (shut || ONE_IN(t, 200)) {
            W("midiStreamStop", midiStreamStop(h));
            for (int j = 0; j < 200 && !(m[0].dwFlags & m[1].dwFlags & MHDR_DONE); j++) Sleep(5);
            if (!(m[0].dwFlags & m[1].dwFlags & MHDR_DONE)) fail("midiStreamStop did not give the buffers back in a second");
            if (!shut) W("midiStreamRestart", midiStreamRestart(h));
        }
        if (shut) {
            for (int k = 0; k < 2; k++) W("midiOutUnprepareHeader", midiOutUnprepareHeader((HMIDIOUT)h, &m[k], sizeof(m[k])));
            W("midiStreamClose", midiStreamClose(h));
            h = NULL;
        }
    }
    if (h) {
        W("midiStreamStop", midiStreamStop(h));
        for (int j = 0; j < 200 && !(m[0].dwFlags & m[1].dwFlags & MHDR_DONE); j++) Sleep(5);
        for (int k = 0; k < 2; k++) W("midiOutUnprepareHeader", midiOutUnprepareHeader((HMIDIOUT)h, &m[k], sizeof(m[k])));
        W("midiStreamClose", midiStreamClose(h));
    }
}

/* ------------------------------------------------------------------ a round */
static DWORD WINAPI run_thread(void *p)
{
    thr *t = p;
    ULONG room = 32768;
    SetThreadStackGuarantee(&room);         /* (for `crashed`, after a stack overflow) */
    TlsSetValue(s_tls, t);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    reseed(t);
    t->fn(t);
    CoUninitialize();
    t->alive = 0;
    return 0;
}
static BOOL g_lasting;                  /* the threads started now last */
static void start(int part, const char *name, void (*fn)(thr *))
{
    if (part && !(g_parts & part)) return;
    if (s_nthr == 80) return;
    thr *t = &s_thr[s_nthr];
    const LONG calls = t->calls;                    /* (the same thread's of the round before) */
    memset(t, 0, sizeof(*t));
    t->lasts = g_lasting; t->calls = calls; t->part = part; t->name = name; t->fn = fn; t->id = s_nthr; t->beat = GetTickCount(); t->alive = 1;
    s_nthr++;
    t->h = CreateThread(NULL, 0, run_thread, t, 0, NULL);
    if (!t->h) { t->alive = 0; fail("no thread for %s (%lu)", name, GetLastError()); }
}
/* the main thread's wait, which is no hang */
static void idle(DWORD ms) { const double end = ms_now() + ms; do { s_thr[0].beat = GetTickCount(); Sleep(ms > 100 ? 100 : ms); } while (ms_now() < end); }
static void wait_for(int from, int to)
{
    for (int k = from; k < to; k++) if (s_thr[k].h) {
        while (WaitForSingleObject(s_thr[k].h, 100) == WAIT_TIMEOUT) s_thr[0].beat = GetTickCount();
        CloseHandle(s_thr[k].h);
        s_thr[k].h = NULL;
    }
}
/* soak: what plays from the beginning to the end */
static BOOL begin_lasting(void)
{
    if (FAILED(C("DirectSoundCreate8", DirectSoundCreate8(NULL, &g_lds, NULL)))) { fail("no DirectSound: is there a sound output?"); return FALSE; }
    C("SetCooperativeLevel", IDirectSound8_SetCooperativeLevel(g_lds, g_w, DSSCL_PRIORITY));
    g_lasting = TRUE;
    start(DS, "loops, lasting", ds_loops);
    start(DS, "streams, lasting", ds_streams);
    start(MUSIC, "song, lasting", music_forever);
    start(A3D, "A3D 2.0, lasting", a3d_forever);
    start(WAVE, "waveOut, lasting", wave_thread);
    start(MIDI, "midiStream, lasting", midi_stream);
    g_lasting = FALSE;
    s_nlast = s_nthr - 1;
    return TRUE;
}
static void end_lasting(void)
{
    g_end = 1;
    wait_for(1, 1 + s_nlast);
    LET(g_lds);
}
static BOOL a_round(double seconds)
{
    g_stop = 0; s_taken = 0;
    s_nthr = 1 + s_nlast;
    if (FAILED(C("DirectSoundCreate8", DirectSoundCreate8(NULL, &g_ds, NULL)))) { fail("no DirectSound: is there a sound output?"); return FALSE; }
    C("SetCooperativeLevel", IDirectSound8_SetCooperativeLevel(g_ds, g_w, DSSCL_PRIORITY));
    DSBUFFERDESC d = { .dwSize = sizeof(d), .dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D };
    if (SUCCEEDED(C("CreateSoundBuffer", IDirectSound8_CreateSoundBuffer(g_ds, &d, &g_prim, NULL)))) C("QueryInterface", IDirectSoundBuffer_QueryInterface(g_prim, &IID_IDirectSound3DListener, (void **)&g_ear));
    if (g_parts & MUSIC) music_open();
    start(0, "reference sound", ds_reference);
    if (g_ear) start(DS, "game frame", ds_frame);
    for (int k = 0; k < g_workers; k++) start(DS, "worker", ds_worker);
    start(DS, "streams", ds_streams);
    start(DS, "second DirectSound", ds_second);
    start(EAX, "rooms and sources", eax_thread);
    start(MUSIC, "player", music_player);
    start(MUSIC, "changer", music_changer);
    start(A3D, "A3D 2.0", a3d_two);
    start(A3D, "A3D 2.0, letting go", a3d_releaser);
    start(A3D, "A3D 1.x", a3d_one);
    start(WAVE, "waveOut", wave_thread);
    start(MIDI, "notes", midi_notes);
    start(MIDI, "midiStream", midi_stream);
    for (const double end = ms_now() + seconds * 1000; ms_now() < end && !g_quit;) idle(100);
    g_stop = 1;
    wait_for(1 + s_nlast, s_nthr);
    /* nothing of it is left after this */
    for (int k = 0; k < g_voices; k++) swap(&g_voice[k], NULL);
    for (int k = 0; k < 32; k++) { void *o = InterlockedExchangePointer((void *volatile *)&s_give[k], NULL); LET(o); }
    if (g_parts & MUSIC) music_close();
    LET(g_ear); LET(g_prim); LET(g_ds);
    idle(400);                                      /* (threads that are told to end have ended by then) */
    return TRUE;
}

/* ------------------------------------------------------------------ leaks */
/* A leak grows all the time: so what is asked is the slope, the middle one of those between every two rounds (one jump, a cache
 * that fills up late or a bad reading do not move it), of all the rounds after the first ones and of their second half as well.
 * The limits, for one round.  Handles, threads, GDI and USER objects do not move at all without a leak, so half of one, or a
 * quarter, is one that is forgotten every second round.  The heap's blocks grow by a few a round at first and by less and less
 * (caches filling up, and the groups that Wine's heap keeps small blocks in): the first eight rounds are not looked at; then it
 * is 1 or 2, and 0.1 to 0.3 after a hundred; and one voice forgotten is three blocks or more: 2.5.  Its bytes grew by up to 6 KB: 32.  The process's memory comes in pages and moves about by
 * itself, by up to 40 KB: 200, for what is not in a heap at all.
 * That is what 64 rounds can tell.  In more of them less will do: 64 rounds' worth is what a run may grow by in all, however long
 * (13 MB, 2 MB in the heap, 160 blocks) */
enum { HELD = 7, ROUNDS = 4000 };
static const struct { const char *what, *unit; double a_round; } s_limit[HELD] = {
    { "memory", " KB", 200 }, { "in the heap", " KB", 32 }, { "heap blocks", "", 2.5 }, { "handles", "", 0.5 }, { "threads", "", 0.25 }, { "GDI objects", "", 0.25 }, { "USER objects", "", 0.25 } };
static held s_held[ROUNDS];
static int s_nheld;
static int by_size(const void *a, const void *b) { const double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double slope(int what, int from, int to)
{
    static double d[20000];
    int n = 0;
    const int count = to - from, step = 1 + count / 190;         /* (every so many of a long run's) */
    for (int i = from; i < to; i += step) for (int j = i + step; j < to; j += step) if (n < 20000) d[n++] = (s_held[j].v[what] - s_held[i].v[what]) / (s_held[j].round - s_held[i].round);
    if (!n) return 0;
    qsort(d, n, sizeof(d[0]), by_size);
    return n & 1 ? d[n / 2] : (d[n / 2 - 1] + d[n / 2]) / 2;
}
/* soak: what is kept so far, an hour's worth of it */
static void so_far(void)
{
    char t[16];
    const int warm = s_nheld / 4 > 8 ? s_nheld / 4 : 8;
    if (s_nheld - warm < 8) return;
    const double hour = (g_round + 1) / ((ms_now() - g_t0) / 3600000);
    say("%s kept after round %d: %.1f MB, %.1f MB in %.0f blocks of the heap; growing by %+.2f MB, %+.2f MB and %+.0f blocks an hour, handles %+.1f, threads %+.1f\n", at_time(t), g_round + 1,
        s_held[s_nheld - 1].v[0] / 1024, s_held[s_nheld - 1].v[1] / 1024, s_held[s_nheld - 1].v[2], slope(0, warm, s_nheld) * hour / 1024, slope(1, warm, s_nheld) * hour / 1024,
        slope(2, warm, s_nheld) * hour, slope(3, warm, s_nheld) * hour, slope(4, warm, s_nheld) * hour);
}
static void leaks(void)
{
    const int warm = s_nheld / 4 > 8 ? s_nheld / 4 : 8, n = s_nheld - warm;
    if (n < 8) { say("Leaks: too short a run to tell (%d rounds; it takes 16: %.0f minutes or more)\n", s_nheld, 16 * (g_cycle_s + 1) / 60 + 1); return; }
    const int rounds = s_held[s_nheld - 1].round - s_held[warm].round;
    const double fewer = rounds > 64 ? 64.0 / rounds : 1;
    say("What was left when %s had been let go of, from round %d to round %d:\n", g_soak ? "each round's" : "everything", s_held[warm].round + 1, s_held[s_nheld - 1].round + 1);
    for (int k = 0; k < HELD; k++) {
        const double all = slope(k, warm, s_nheld), late = slope(k, warm + n / 2, s_nheld);
        const double most = s_limit[k].a_round * fewer;
        const BOOL grows = all > most && late > most;
        say("    %-13s %9.0f -> %9.0f%-3s %+8.2f a round%s\n", s_limit[k].what, s_held[warm].v[k], s_held[s_nheld - 1].v[k], s_limit[k].unit, all, grows ? "   GROWING" : k > 4 && !s_held[s_nheld - 1].v[k] ? "   (none, or not counted: Wine does not)" : "");
        if (grows && k == 2) {
            say("        round by round:");
            for (int j = 0; j < s_nheld; j += 1 + s_nheld / 100) say(" %.0f", s_held[j].v[k]);
            say("\n        more blocks of (after round 2, now):");
            for (int j = 0, told = 0; j < SIZES && told < 12; j++) if (s_size[1][j] - s_size[0][j] >= (rounds > 64 ? 32 : (g_round - 2) / 2)) { say(" %d bytes %ld %ld;", j, s_size[0][j], s_size[1][j]); told++; }
            say("\n");
        }
        if (grows) fail("leak: %s grows by %.1f%s a round", s_limit[k].what, all, s_limit[k].unit);
    }
}

/* reAL keeps a little of the last 4096 sounds let go of (src/buffer.c, zombify): so many made and let go of first, or it would
 * look like a leak until there have been that many */
static void prepare(void)
{
    WAVEFORMATEX f = pcm(22050, 1, 16);
    DSBUFFERDESC d = { .dwSize = sizeof(d), .dwBufferBytes = 200, .lpwfxFormat = &f, .dwFlags = DSBCAPS_GLOBALFOCUS };
    IDirectSound8 *ds = NULL;
    if (FAILED(C("DirectSoundCreate8", DirectSoundCreate8(NULL, &ds, NULL)))) return;
    for (int k = 0; k < 4200; k++) { IDirectSoundBuffer *b = NULL; C("CreateSoundBuffer", IDirectSound8_CreateSoundBuffer(ds, &d, &b, NULL)); LET(b); }
    LET(ds);
}

/* ------------------------------------------------------------------ the watch, and the report */
static double cpu_ms(void)
{
    FILETIME a, b, k, u;
    GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
    return ((double)((u64)k.dwHighDateTime << 32 | k.dwLowDateTime) + (double)((u64)u.dwHighDateTime << 32 | u.dwLowDateTime)) / 10000;
}
static double total_calls(void) { double n = 0; for (int k = 0; k < 80; k++) n += (DWORD)s_thr[k].calls; return n; }
static double s_cpu_most;
static void report(double cpu)
{
    char t[16];
    int voices = 0;
    const held h = holds(FALSE);
    for (int k = 0; k < g_voices; k++) voices += g_voice[k].b != NULL;
    say("%s round %d: %.0f calls so far, %ld wrong answers.  %d sounds there, %ld made, %ld played; %ld blocks streamed, %ld EAX settings,\n"
        "        %ld songs, %ld A3D sources, %ld waveOut buffers, %ld MIDI messages\n", at_time(t), g_round + 1, total_calls(), s_wrong, voices, n_made, n_played, n_refilled, n_eax, n_songs, n_sources, n_waves, n_notes);
    say("        the mixer: %.0f ms off the clock at most, %ld standstills over 0.1 s (longest %.0f ms); streams: refilled %.0f ms late at most, %ld too late\n",
        s_off_most, s_stalls, s_still_most, s_late_most, s_late);
    if (g_soak) say("        what plays since the start: its loops are %+.0f ms off the clock\n", s_loop_off);
    say("        processor: %.0f%% of one; memory %.1f MB, %.0f handles, %.0f threads; slowest call: %s, %.0f ms\n", cpu, h.v[0] / 1024, h.v[3], h.v[4], s_slow_fn, s_slowest);
}
static DWORD WINAPI watch(void *x)
{
    double said = ms_now(), cpu = cpu_ms();
    DWORD last = GetTickCount();
    (void)x;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    for (;;) {
        Sleep(250);
        if (s_over) return 0;
        const DWORD now = GetTickCount();
        /* (the machine slept, or this thread did not run either: nobody's hang) */
        if (now - last > 3000) for (int k = 0; k < s_nthr; k++) s_thr[k].beat = now;
        last = now;
        for (int k = 0; k < s_nthr; k++) if (s_thr[k].alive && (LONG)(now - s_thr[k].beat) > HANG_MS) hung();
        const double ms = ms_now();
        if (ms - said >= 30000) {
            const double c = cpu_ms(), p = 100 * (c - cpu) / (ms - said);
            if (p > s_cpu_most) s_cpu_most = p;
            report(p);
            said = ms; cpu = c;
        }
    }
}
static BOOL WINAPI on_ctrl(DWORD type) { (void)type; if (s_over || InterlockedExchange(&g_quit, 1)) return FALSE; say("(stopping: once more to stop at once)\n"); return TRUE; }

/* ------------------------------------------------------------------ whose DLLs are these? */
static BOOL is_reals(void *object)         /* made by reAL: its methods are in reAL's DLL */
{
    HMODULE m = NULL;
    return object && g_real && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, **(LPCSTR **)object, &m) && m == g_real;
}
static BOOL com_reals(REFCLSID c, REFIID i)
{
    IUnknown *u = NULL;
    const BOOL ours = SUCCEEDED(CoCreateInstance(c, NULL, CLSCTX_INPROC_SERVER, i, (void **)&u)) && is_reals(u);
    if (u) IUnknown_Release(u);
    return ours;
}
static BOOL look(void)
{
    char path[MAX_PATH] = "?";
    HMODULE ds = GetModuleHandleA("dsound.dll"), mm = GetModuleHandleA("winmm.dll");
    if (ds) GetModuleFileNameA(ds, path, MAX_PATH);
    if (ds && GetProcAddress(ds, "reAL_winmm_bind")) g_real = ds;
    say("dsound.dll: %s, %s\n", path, g_real ? "reAL's" : "NOT reAL's");
    strcpy(path, "?");
    if (mm) GetModuleFileNameA(mm, path, MAX_PATH);
    const BOOL proxy = mm && GetProcAddress(mm, "reAL_winmm_proxy");
    say("winmm.dll:  %s, %s\n", path, proxy ? "reAL's" : "not reAL's");
    if (!g_real) return FALSE;
    g_served = DS | EAX;
    if (com_reals(&CLSID_DirectMusicPerformance, &IID_IDirectMusicPerformance8) && com_reals(&CLSID_DirectMusicLoader, &IID_IDirectMusicLoader8)) g_served |= MUSIC;
    if (com_reals(&C_A3dApi, &I_A3d4) && com_reals(&C_A3d, &IID_IDirectSound)) g_served |= A3D;
    WAVEOUTCAPSA wc = { .szPname = "none" };
    MIDIOUTCAPSA mc = { .szPname = "none" };
    waveOutGetDevCapsA(0, &wc, sizeof(wc));
    midiOutGetDevCapsA((UINT_PTR)MIDI_MAPPER, &mc, sizeof(mc));
    if (!strcmp(wc.szPname, "reAL")) g_served |= WAVE;
    if (strstr(mc.szPname, "reDM")) g_served |= MIDI;
    static const char *const how[6] = { "", "", "redm=true in reAL.ini", "a3d=true in reAL.ini, and reAL's winmm.dll beside it", "reAL's winmm.dll beside it", "midi=true in reAL.ini" };
    say("reAL serves:");
    for (int k = 0; k < 6; k++) if (g_served >> k & 1) say(" %s", s_part[k]);
    say("\n");
    for (int k = 0; k < 6; k++) if (g_parts & ~g_served & 1 << k) say("    not %s: left out (it takes %s)\n", s_part[k], how[k]);
    return TRUE;
}

/* soak: the clocks reAL reads (its imports of them) as on a PC that has been on for 49.7 days but one minute: GetTickCount and timeGetTime go
 * from 4294967295 to 0 a minute from now, and the performance counter is as far on.  This program's own stay as they are */
static LONGLONG s_ahead;                /* of the performance counter */
static DWORD s_ahead_ms;
static DWORD WINAPI late_ticks(void) { return GetTickCount() + s_ahead_ms; }
static DWORD WINAPI late_time(void) { return timeGetTime() + s_ahead_ms; }
static BOOL WINAPI late_counter(LARGE_INTEGER *t) { const BOOL ok = QueryPerformanceCounter(t); t->QuadPart += s_ahead; return ok; }
static int run_over_in(HMODULE m)
{
    static const struct { const char *name; void *fn; } to[] = { { "GetTickCount", late_ticks }, { "timeGetTime", late_time }, { "QueryPerformanceCounter", late_counter } };
    BYTE *b = (BYTE *)m;
    int n = 0;
    if (!b) return 0;
    const IMAGE_NT_HEADERS *h = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    const DWORD at = h->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + at); at && d->Name; d++) {
        const IMAGE_THUNK_DATA *o = (IMAGE_THUNK_DATA *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        for (IMAGE_THUNK_DATA *f = (IMAGE_THUNK_DATA *)(b + d->FirstThunk); o->u1.AddressOfData; o++, f++) {
            if (IMAGE_SNAP_BY_ORDINAL(o->u1.Ordinal)) continue;
            for (int k = 0; k < 3; k++) if (!strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(b + o->u1.AddressOfData))->Name, to[k].name)) {
                DWORD was;
                if (!VirtualProtect(&f->u1.Function, sizeof(void *), PAGE_READWRITE, &was)) continue;
                f->u1.Function = (DWORD_PTR)to[k].fn;
                VirtualProtect(&f->u1.Function, sizeof(void *), was, &was);
                n++;
            }
        }
    }
    return n;
}
static void run_over(void)
{
    s_ahead_ms = 0u - 60000 - GetTickCount();
    s_ahead = (LONGLONG)(s_ahead_ms / 1000.0 * s_hz);
    const int n = run_over_in(g_real) + (g_served & WAVE ? run_over_in(GetModuleHandleA("winmm.dll")) : 0);
    say("soak: some of it plays from the beginning to the end; reAL's clocks (%d of its imports) run over in a minute\n", n);
}

static int usage(void)
{
    say("realstress.exe [minutes] [soak] [seed=N] [voices=N] [threads=N] [only=ds,eax,music,a3d,wave,midi] [cycle=SECONDS] [log:file]\n");
    return 2;
}
int main(int argc, char **argv)
{
    LARGE_INTEGER hz;
    QueryPerformanceFrequency(&hz); s_hz = (double)hz.QuadPart;
    s_out = GetStdHandle(STD_OUTPUT_HANDLE);
    /* (a click in the window selects text, and whatever writes to it waits until that ends: the whole run would) */
    DWORD mode;
    if (GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), (mode & ~ENABLE_QUICK_EDIT_MODE) | ENABLE_EXTENDED_FLAGS);
    InitializeCriticalSection(&s_cs);
    s_tls = TlsAlloc();
    g_t0 = ms_now();
    g_seed = GetTickCount() ^ GetCurrentProcessId() << 8;
    for (int k = 1; k < argc; k++) {
        const char *a = argv[k];
        if (!strncmp(a, "seed=", 5)) g_seed = strtoul(a + 5, NULL, 0);
        else if (!strncmp(a, "voices=", 7)) g_voices = atoi(a + 7);
        else if (!strncmp(a, "threads=", 8)) g_workers = atoi(a + 8);
        else if (!strncmp(a, "cycle=", 6)) g_cycle_s = atof(a + 6);
        else if (!strcmp(a, "soak")) g_soak = 1;
        else if (!strncmp(a, "log:", 4)) s_log = CreateFileA(a + 4, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
        else if (!strncmp(a, "only=", 5)) {
            g_parts = 0;
            char b[64] = "";
            strncpy(b, a + 5, 63);
            for (char *p = strtok(b, ","); p; p = strtok(NULL, ",")) {
                int j = 0;
                while (j < 6 && strcmp(p, s_part[j])) j++;
                if (j == 6) return usage();
                g_parts |= 1 << j;
            }
        } else if (atof(a) > 0) g_minutes = atof(a);
        else return usage();
    }
    if (g_voices < 1 || g_voices > 4000 || g_workers < 1 || g_workers > 60 || g_cycle_s < 2 || !g_parts) return usage();
    say("realstress: %.1f minutes, seed=%lu voices=%d threads=%d, rounds of %.0f s\n", g_minutes, (DWORD)g_seed, g_voices, g_workers, g_cycle_s);
    HeapSetInformation(NULL, HeapEnableTerminationOnCorruption, NULL, 0);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    const int asked = g_parts;
    int code = 1;
    s_thr[0] = (thr){ .name = "main", .alive = 1, .beat = GetTickCount() };
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_thr[0].h, 0, FALSE, DUPLICATE_SAME_ACCESS);
    s_nthr = 1;
    TlsSetValue(s_tls, &s_thr[0]);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(crashed);
    AddVectoredExceptionHandler(1, damaged);
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    CloseHandle(CreateThread(NULL, 0, watch, NULL, 0, NULL));
    if (!look()) { say("realstress: FAILED (the dsound.dll loaded is not reAL's: put reAL's beside this program)\n"); goto done; }
    g_parts &= g_served;
    if (!g_parts) { say("realstress: FAILED (reAL serves none of the parts asked for)\n"); goto done; }
    if (g_soak) run_over();
    timeBeginPeriod(1);
    open_window();
    make_songs();
    g_voice = calloc(g_voices, sizeof(*g_voice));
    for (int k = 0; k < g_voices; k++) InitializeCriticalSection(&g_voice[k].cs);
    for (int k = 0; k < 6; k++) InitializeCriticalSection(&g_song[k].cs);
    prepare();
    const double began = ms_now(), end = began + g_minutes * 60000, cpu0 = cpu_ms();
    double told = began;
    if (g_soak && !begin_lasting()) goto done;
    while (!g_quit && ms_now() < end - 1000) {
        const double rest = (end - ms_now()) / 1000;
        if (!a_round(rest < g_cycle_s ? rest : g_cycle_s)) break;
        /* (a round cut short holds as little as any other) */
        if (s_nheld == ROUNDS) { s_nheld = ROUNDS / 2; for (int k = 0; k < s_nheld; k++) s_held[k] = s_held[2 * k + 1]; }     /* (every other one goes) */
        s_held[s_nheld++] = holds(TRUE);
        if (g_soak && ms_now() - told > 600000) { so_far(); told = ms_now(); }
        g_round++;
    }
    if (g_soak) end_lasting();
    for (int k = 0; k < IN_MEMORY; k++) if (s_song_file[k][0]) DeleteFileW(s_song_file[k]);
    say("\n");
    report(100 * (cpu_ms() - cpu0) / (ms_now() - began));
    if (s_slips || s_back || s_starved) say("        (the position slipped by over 0.1 s %ld times and went back %ld times; the watching thread itself was held up %ld times)\n", s_slips, s_back, s_starved);
    leaks();
    for (int right = 0; right < 2; right++) {
        BOOL any = FALSE;
        for (int k = 0; k < s_noops; k++) if (s_oops[k].right == right) {
            if (!any) say(right ? "Calls that failed as they should at that moment:\n" : "Calls that failed and should not have:\n");
            any = TRUE;
            say(s_oops[k].mm ? "    %-6s %-26s %8lu (%s), %ld times\n" : "    %-6s %-26s %08lx (%s), %ld times\n", s_oops[k].part, s_oops[k].fn, s_oops[k].hr, hr_name(s_oops[k].hr, s_oops[k].mm), s_oops[k].n);
        }
    }
    if (s_wrong) for (int k = 0; k < s_noops; k++) if (!s_oops[k].right) { fail("%ld calls failed, the first %s in part %s", s_wrong, s_oops[k].fn, s_oops[k].part); break; }
    if (s_nwhy) {
        if (s_nwhy > 1) { say("What went wrong:\n"); for (int k = 0; k < s_nwhy && k < 6; k++) say("    %s\n", s_why[k]); }
        say("realstress: FAILED (%s)\n", s_why[0]);
    } else {
        code = 0;
        if (asked == g_parts) say("realstress: ok\n");
        else {
            say("realstress: ok (but not tried:");
            for (int k = 0; k < 6; k++) if (asked & ~g_parts & 1 << k) say(" %s", s_part[k]);
            say(")\n");
        }
    }
done:;
    before_the_window_goes();
    if (s_log != INVALID_HANDLE_VALUE) CloseHandle(s_log);
    ExitProcess(code);
}
