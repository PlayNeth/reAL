# tools/re: ALchemy ground truth in an emulator

reAL's ports of ALchemy are checked against ALchemy's own code, run function by function in a small x86
emulator (unicorn).  These scripts make the captures the native tests read; nothing of ALchemy is in the repo.

You need ALchemy's `dsound.dll`, version 2.4.2.1 (sha256 `6f9dfbe9…e58a52e6`; `emu.py` refuses any other
build, since every address here is that build's), and `pip install unicorn pefile capstone`.

    ALCHEMY_DSOUND=/path/to/dsound.dll sh tools/re/gen_all.sh ../re/gt
    REAL_GT=../re/gt sh tests/san.sh

| script | what of ALchemy it runs | test |
|---|---|---|
| `emu.py` | the loader: the DLL at its image base, the C runtime started, imports stubbed (an unknown one stops the run) | |
| `fxemu.py`, `gen_fx_gt.py` | the 11 EAX 4 effects (CFx + CPlug): properties through the CFx update, blocks in place | `test_fx` |
| `rvemu.py`, `gen_rv_gt.py` | the reverb (CFxReverb, CPlugReverb, CHRvbReverb) at 48 kHz: EAX 1 in, parameter block and the engine's 8 raw outputs out | `test_alrv -p` |
| `gen_params_gt.py` | EAX 1 -> reverb properties (0x1004a050) and the parameter computation (0x10060c50) | `test_alrv_params` |
| `eaxemu.py`, `gen_eax_gt.py` | EAX 2 / 3 listener requests, the listener and source conversions, the voice low-pass coefficient | `test_eax` |
| `gen_eax4_gt.py` | EAX 4 context and source requests, the source conversion | `test_eax4` |
| `gen_eax4fx_gt.py` | EAX 4 effect properties and defaults through the FX slot handler | `test_eax4` (second file) |
| `../gen_speakers_gt.py`, `../gen_virt_gt.py`, `../gen_cmss3_gt.py` | speaker maps, virtualiser, CMSS-3D upmixer | `test_speakers`, `test_virt`, `test_cmss3` |
| `disx.py`, `fxdump.py` | a disassembler at an address; a listing of an effect capture | |

The tests compare with the fixes off (`eax_fixes = 0`, `eax4dsp_fixes = 0`): that is ALchemy, bugs included.
Two inputs ALchemy never takes are left out of the captures: blocks that are not whole 8-frame steps (its
mixer never gives them) and chorus / flanger / pitch shifter above 48 kHz (their plugs refuse the format).
The EAX 4 source's starting state is written from ALchemy's default tables (0x100b4590, 0x100b4780); the
per-buffer routine that copies them is EAX 5's.

Notes on the objects (offsets, calling conventions) are in docs/alchemy-re-notes.md.
