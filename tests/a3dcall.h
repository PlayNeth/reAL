/* What a3dtest.c (A3D 2.0) and a3d1test.c (A3D 1.x) call A3D with: a method by its place in the interface, a fault inside
 * told as an answer, and a window.  Both run on Windows 98 too (tools/a3d-kit). */
/* every argument of A3D's is four bytes */
#include <io.h>
#define fflush(f) (fflush(f), _commit(_fileno(f)))
typedef union { DWORD d; float f; void *p; } arg;
#define F(x) ((arg){ .f = (x) })
#define D(x) ((arg){ .d = (DWORD)(x) })
#define P(x) ((arg){ .p = (void *)(x) })
static DWORD call_raw(void *o, int m, int n, const arg *a)
{
    void *f = (*(void ***)o)[m];
#define A(k) a[k].d
    switch (n) {
    case 0: return ((DWORD (WINAPI *)(void *))f)(o);
    case 1: return ((DWORD (WINAPI *)(void *, DWORD))f)(o, A(0));
    case 2: return ((DWORD (WINAPI *)(void *, DWORD, DWORD))f)(o, A(0), A(1));
    case 3: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2));
    case 4: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2), A(3));
    case 5: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2), A(3), A(4));
    case 6: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2), A(3), A(4), A(5));
    default: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2), A(3), A(4), A(5), A(6));
    }
}
/* a fault inside is an answer as well (Aureal's reads a NULL of its own in GetOutputMode before Init) */
static void *s_jb[5];
static volatile int s_in;
static DWORD s_main;
static void *s_frames;              /* the handlers in place before the call: those set up in it are gone with its stack */
static HANDLE thread(DWORD (WINAPI *f)(void *), void *x)
{
    DWORD id;                       /* (Windows 98 makes none without a place for it) */
    return CreateThread(NULL, 0, f, x, 0, &id);
}
static DWORD WINAPI watchdog(void *ms)
{
    Sleep((DWORD)(ULONG_PTR)ms);
    printf("\nhung: stopped after %lu s\n", (DWORD)(ULONG_PTR)ms / 1000);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 3);
    return 0;
}
/* a handler of the call's own, the innermost but for those the called set up (as __try does it, and as Windows 98 has it) */
typedef struct frame { struct frame *up; void *handler; } frame;
static int __cdecl fault(EXCEPTION_RECORD *e, void *f, CONTEXT *c, void *d)
{
    const DWORD x = e->ExceptionCode;
    (void)f; (void)c; (void)d;
    if ((e->ExceptionFlags & 6) || !s_in || GetCurrentThreadId() != s_main || (x != EXCEPTION_ACCESS_VIOLATION &&   /* (6: unwinding) */
        x != EXCEPTION_ILLEGAL_INSTRUCTION && x != EXCEPTION_PRIV_INSTRUCTION && x != EXCEPTION_INT_DIVIDE_BY_ZERO)) return 1;
    s_in = 0;
    __asm__ volatile ("movl %0, %%fs:0" :: "r"(s_frames));
    __builtin_longjmp(s_jb, 1);
}
static __attribute__((noinline)) DWORD calln(void *o, int m, int n, const arg *a)
{
    volatile frame here;
    if (!s_main) s_main = GetCurrentThreadId();
    if (__builtin_setjmp(s_jb)) return 0xc0000005;
    __asm__ volatile ("movl %%fs:0, %0" : "=r"(s_frames));
    here.up = s_frames; here.handler = (void *)fault;
    __asm__ volatile ("movl %0, %%fs:0" :: "r"(&here) : "memory");
    s_in = 1;
    const DWORD r = call_raw(o, m, n, a);
    s_in = 0;
    __asm__ volatile ("movl %0, %%fs:0" :: "r"(s_frames) : "memory");
    return r;
}
#define CALL(o, m, ...) calln(o, m, sizeof((arg[]){ D(0), ##__VA_ARGS__ }) / sizeof(arg) - 1, (arg[]){ D(0), ##__VA_ARGS__ } + 1)
#define T(o, m, ...) do { printf("%s: ", #m " " #__VA_ARGS__); fflush(stdout); printf("%08lx\n", CALL(o, m, ##__VA_ARGS__)); fflush(stdout); } while (0)

static HWND g_w;
static BOOL s_seen;
/* the window, on a thread of its own that answers its messages, as a game's does (Aureal's 3.02 did not come back
 * from SetCooperativeLevel on Windows 11 with one that did not) */
static DWORD WINAPI window(void *ready)
{
    MSG m;
    if (s_seen) {
        WNDCLASSA c = { .lpfnWndProc = DefWindowProcA, .lpszClassName = "a3dtest", .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1) };
        c.hInstance = GetModuleHandleA(NULL); c.hCursor = LoadCursorA(NULL, (const char *)IDC_ARROW);
        RegisterClassA(&c);
        g_w = CreateWindowA("a3dtest", "A3D test: click in here once, then leave it", WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE, 60, 60, 420, 120, NULL, NULL, c.hInstance, NULL);
    } else g_w = CreateWindowA("STATIC", "a3dtest", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    if (!g_w) printf("no window (%lu)\n", GetLastError());
    SetEvent(ready);
    while (GetMessageA(&m, NULL, 0, 0) > 0) DispatchMessageA(&m);
    return 0;
}
static void open_window(void)
{
    HANDLE ready = CreateEventA(NULL, TRUE, FALSE, NULL);
    CloseHandle(thread(window, ready));
    if (WaitForSingleObject(ready, 30000)) printf("the window took too long\n");
}
/* "to:<file>" as the last argument: written there, and kept up to the last line whatever happens (Windows 98's command
 * line loses what a program that crashes had written) */
static int output_to(int argc, char **argv)
{
    if (argc > 1 && !strncmp(argv[argc - 1], "to:", 3)) { if (!freopen(argv[argc - 1] + 3, "w", stdout)) return argc; argc--; }
    return argc;
}
/* a window to be seen, for what is to be heard: a sound may be muted while its program is not the one in front */
static BOOL in_front(void) { return GetForegroundWindow() == g_w; }
static void come_to_front(void)
{
    SystemParametersInfoA(0x2001 /* SPI_SETFOREGROUNDLOCKTIMEOUT */, 0, NULL, 0);
    keybd_event(VK_MENU, 0, 0, 0); keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);     /* (who had the last key may) */
    SetForegroundWindow(g_w);
    for (int k = 0; k < 600 && !in_front(); k++) Sleep(100);                        /* (or it is clicked: a minute for that) */
    printf("the window is %s\n", in_front() ? "in front" : "NOT in front"); fflush(stdout);
    Sleep(500);
}
