/* reAL: Aureal A3D: 2.0 (a3d.c) and 1.x (a3d1.c) */
#ifndef REAL_A3D_H
#define REAL_A3D_H
#include "real.h"

BOOL rl_a3d_handles(REFCLSID clsid);            /* CLSID_A3dApi, with a3d=on */
HRESULT rl_a3d_create(REFIID iid, void **out);

BOOL rl_a3d1_handles(REFCLSID clsid);           /* CLSID_A3d, with a3d=on */
HRESULT rl_a3d1_create(REFIID iid, void **out);
BOOL rl_a3d1_query(rl_dsound *ds, REFIID iid, void **out);     /* IA3d and IA3d2 of an A3D 1.x object (not yet referenced) */
HRESULT WINAPI A3dCreate(LPGUID dev, LPDIRECTSOUND *out, LPUNKNOWN outer);       /* exported as _A3dCreate@12 (dllmain.c) */
void rl_a3d1_watch(void);                       /* the a3d.dll of the game's own, taken over as it is loaded */
void rl_a3d1_rolloff(float roll);               /* (the device's lock held, both) */
float rl_a3d1_absorb(void);
BOOL rl_a3d1_old(const rl_buffer *b);           /* made by a game that did not say its version */

#endif
