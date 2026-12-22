/* reAL: Aureal A3D 2.0 (a3d.c) */
#ifndef REAL_A3D_H
#define REAL_A3D_H
#include <windows.h>

BOOL rl_a3d_handles(REFCLSID clsid);            /* CLSID_A3dApi, with a3d=on */
HRESULT rl_a3d_create(REFIID iid, void **out);

#endif
