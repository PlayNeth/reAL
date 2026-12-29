/* Shared by the winmm MIDI / MCI hooks: midihook.c (reDM's MIDI device, midiOut), midistream.c, midimci.c. */
#ifndef REAL_MIDIHOOK_INT_H
#define REAL_MIDIHOOK_INT_H
#include "real.h"
#include <mmsystem.h>

/* how deep in winmm's calls this thread is: a call winmm makes inside another one is passed on, and indented in the trace */
extern __thread int rl_midi_depth;
#define IND (_d ? "    " : "")
#define ENTER() int _d = rl_midi_depth++
#define LEAVE() (rl_midi_depth--)
#define TRACE(...) do { if (g_cfg.midi_trace) LOG_INFO(__VA_ARGS__); } while (0)
/* (mm: the system's winmm) */
#define HOOK(name, var, fn) do { void *f = (void *)GetProcAddress(mm, name); \
        if (f) rl_hotpatch(f, (void *)(fn), name, (void **)&(var)); } while (0)
void rl_midi_hexs(char *out, int n, const BYTE *p, DWORD len);

/* an open handle on reDM's device: the game's HMIDIOUT or HMIDISTRM points to it */
typedef struct rm_stream rm_stream;
typedef struct {
    DWORD_PTR cb, inst;
    DWORD flags;
    DWORD volume;
    BYTE running;               /* running status */
    rm_stream *st;              /* a midiStream handle */
    volatile LONG refs;         /* the handle, a stream's thread and the calls in progress, its opening too: the last frees */
} rm_midiout;

/* a handle's use: held from the look-up (NULL: not reDM's) until dropped; its place among the open ones */
rm_midiout *rl_midi_hold(HMIDIOUT h);
void rl_midi_drop(rm_midiout *o);
MMRESULT rl_midi_add(rm_midiout *o);
void rl_midi_remove(rm_midiout *o);
void rl_midi_callback(rm_midiout *o, UINT msg, DWORD_PTR p1);

/* the device's id: reDM's (the mapper too), and the number of the system's devices before it */
int rl_midi_is_ours(UINT_PTR id);
UINT rl_midi_real_devs(void);

/* to the synth: a message; a long one's bytes (running: where the last status goes, or NULL); silence; a reset's controllers */
void rl_midi_send(const BYTE *m, uint32_t len);
void rl_midi_send_long(const BYTE *d, DWORD n, BYTE *running);
void rl_midi_all_off(void);
void rl_midi_controllers_off(void);

/* midistream.c */
void rl_midistream_stop(rm_stream *st, int reset);      /* (held) */
void rl_midistream_free(rm_stream *st);
void rl_midistream_hook(HMODULE mm);
/* midimci.c */
void rl_midimci_hook(HMODULE mm);
#endif
