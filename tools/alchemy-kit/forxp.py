#!/usr/bin/env python3
"""forxp.py <program.exe...>: marks 32-bit test programs, where they are, as Windows XP's (subsystem and system version 5.1:
the compiler's own mark, 6.0, has XP refuse them), and says which functions of kernel32 they ask for that XP hasn't.  For the
programs of runxp.bat."""
import struct, sys

# what these programs have been seen to ask for that came after XP (SP3)
LATER = {"GetModuleInformation", "K32GetModuleInformation", "GetTickCount64", "InitializeCriticalSectionEx", "InitOnceExecuteOnce",
         "InitializeConditionVariable", "SleepConditionVariableCS", "WakeConditionVariable", "WakeAllConditionVariable",
         "AcquireSRWLockExclusive", "ReleaseSRWLockExclusive", "InitializeSRWLock", "CreateEventExW", "GetFinalPathNameByHandleW",
         "FlsAlloc", "FlsGetValue", "FlsSetValue", "FlsFree", "GetSystemTimePreciseAsFileTime"}
bad = 0
for name in sys.argv[1:]:
    b = bytearray(open(name, "rb").read())
    pe = struct.unpack_from("<I", b, 0x3c)[0]
    if b[pe:pe + 4] != b"PE\0\0" or struct.unpack_from("<H", b, pe + 24)[0] != 0x10b:
        sys.exit(name + ": not a 32-bit program")
    struct.pack_into("<HH", b, pe + 24 + 40, 5, 1)      # the system's version
    struct.pack_into("<HH", b, pe + 24 + 48, 5, 1)      # the subsystem's
    struct.pack_into("<I", b, pe + 24 + 64, 0)          # (no checksum)
    open(name, "wb").write(b)
    asks = sorted(f for f in LATER if b"\0" + f.encode() + b"\0" in b)
    if asks:
        bad = 1
        print(name + ": XP has no " + ", ".join(asks))
sys.exit(bad)
