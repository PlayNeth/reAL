"""A small x86-32 emulator (unicorn) for running functions of ALchemy's 32-bit dsound.dll on given state.

   e = Emu(dll_path())        the DLL mapped at its image base, its imports stubbed
   p = e.alloc(n)             n zeroed bytes (16-aligned) of heap
   r = e.call(addr, *stack_args, ecx=..., esi=...)   runs the function to its return; EAX back
   e.w32 / e.r32 / e.wf / e.rf / e.wfa / e.rfa        32-bit words and floats

Imports are stubbed: the heap functions and the interlocked/critical-section ones work, a few others answer
trivially; any other import stops the run with its name (so a generator never runs on a wrong answer).

The DLL is not part of reAL: give its path with ALCHEMY_DSOUND (default ~/re/bin/dsound.dll).  Every address in
these tools is ALchemy 2.4.2.1's, so dll_path() refuses any other build (ALCHEMY_ANY=1 to try anyway).
Needs: pip install unicorn pefile capstone"""
import hashlib, os, struct
import pefile
from unicorn import Uc, UcError, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_PROT_ALL
from unicorn.x86_const import *

STUB_BASE = 0x7f000000
HEAP_BASE, HEAP_SIZE = 0x20000000, 0x10000000
STACK_TOP, STACK_SIZE = 0x0ff00000, 0x00800000
RET_MAGIC = 0x7ef00000
TEB_BASE = 0x7ee00000

ALCHEMY_2421_SHA256 = '6f9dfbe9b3cba7d80f6b10d251f72d5a58a15fb2417359272cd0b3a2e58a52e6'

def dll_path():
    """ALchemy's dsound.dll (2.4.2.1): $ALCHEMY_DSOUND, else ~/re/bin/dsound.dll"""
    p = os.environ.get('ALCHEMY_DSOUND') or os.path.expanduser('~/re/bin/dsound.dll')
    if not os.path.isfile(p):
        raise SystemExit('ALchemy dsound.dll not found at %s (set ALCHEMY_DSOUND)' % p)
    h = hashlib.sha256(open(p, 'rb').read()).hexdigest()
    if h != ALCHEMY_2421_SHA256 and not os.environ.get('ALCHEMY_ANY'):
        raise SystemExit('%s is not ALchemy 2.4.2.1 (sha256 %s); these tools use its addresses' % (p, h))
    return p

# stdcall imports: argument bytes popped, and what they do
def _ret(v): return lambda e, a: v

class Emu:
    def __init__(self, path, fpucw=0x27f, init='crt'):
        self.pe = pe = pefile.PE(path)
        self.base = base = pe.OPTIONAL_HEADER.ImageBase
        size = (pe.OPTIONAL_HEADER.SizeOfImage + 0xfff) & ~0xfff
        uc = self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        uc.mem_map(base, size, UC_PROT_ALL)
        uc.mem_write(base, pe.get_memory_mapped_image(ImageBase=base)[:size])
        uc.mem_map(HEAP_BASE, HEAP_SIZE, UC_PROT_ALL)
        uc.mem_map(STACK_TOP - STACK_SIZE, STACK_SIZE, UC_PROT_ALL)
        uc.mem_map(STUB_BASE, 0x10000, UC_PROT_ALL)
        uc.mem_map(RET_MAGIC, 0x1000, UC_PROT_ALL)
        uc.mem_map(TEB_BASE, 0x2000, UC_PROT_ALL)
        uc.mem_write(RET_MAGIC, b'\xf4' * 16)          # hlt: the return address of every call
        self.heap = HEAP_BASE + 0x1000
        self.blocks = {}
        self.tls = {}
        self.slots = 0
        # a TEB for fs: (SEH chain, stack limits, TLS slots)
        teb = TEB_BASE
        uc.mem_write(teb, struct.pack('<IIII', 0xffffffff, STACK_TOP, STACK_TOP - STACK_SIZE, 0))
        uc.mem_write(teb + 0x18, struct.pack('<I', teb))
        self._gdt(teb)
        self.stubs = {}
        self._imports()
        self.fpucw = fpucw
        uc.hook_add(UC_HOOK_CODE, self._stub_hook, begin=STUB_BASE, end=STUB_BASE + 0xffff)
        # SSE on
        cr0 = uc.reg_read(UC_X86_REG_CR0); uc.reg_write(UC_X86_REG_CR0, (cr0 & ~4) | 2)
        cr4 = uc.reg_read(UC_X86_REG_CR4); uc.reg_write(UC_X86_REG_CR4, cr4 | 0x600)
        # init: 'crt' the C runtime's start-up alone (ALchemy 2.4.2.1: the security cookie 0x1008f721, _CRT_INIT
        # 0x10087540), as a DLL's code finds it before DllMain; 'all' the whole entry point (DllMain too: ALchemy's
        # own start-up, which reads its settings and the CPU's speed); None nothing
        if init == 'all':
            self.call(base + pe.OPTIONAL_HEADER.AddressOfEntryPoint, base, 1, 0)
        elif init:
            self.call(0x1008f721)
            self.call(0x10087540, base, 1, 0)

    def _gdt(self, teb):
        uc = self.uc
        gdt = TEB_BASE + 0x1000
        def desc(base, limit, access, flags):
            return struct.pack('<HHBBBB', limit & 0xffff, base & 0xffff, (base >> 16) & 0xff, access,
                               ((limit >> 16) & 0xf) | (flags << 4), (base >> 24) & 0xff)
        entries = [b'\0' * 8,
                   desc(0, 0xfffff, 0x9b, 0xc),      # 1: code
                   desc(0, 0xfffff, 0x93, 0xc),      # 2: data
                   desc(teb, 0xfff, 0x93, 0x4),      # 3: fs (TEB)
                   desc(0, 0xfffff, 0x93, 0xc)]      # 4: stack (ring 0 for ss)
        uc.mem_write(gdt, b''.join(entries))
        uc.reg_write(UC_X86_REG_GDTR, (0, gdt, len(entries) * 8 - 1, 0))
        uc.reg_write(UC_X86_REG_CS, 1 << 3)
        uc.reg_write(UC_X86_REG_DS, 2 << 3); uc.reg_write(UC_X86_REG_ES, 2 << 3)
        uc.reg_write(UC_X86_REG_SS, 4 << 3)
        uc.reg_write(UC_X86_REG_FS, 3 << 3)

    # ------------------------------------------------------------------ imports
    def _imports(self):
        known = {
            'HeapAlloc': (12, lambda e, a: e._halloc(a[2])),
            'HeapFree': (12, lambda e, a: 1),
            'HeapReAlloc': (16, lambda e, a: e._hrealloc(a[2], a[3])),
            'HeapSize': (12, lambda e, a: e.blocks.get(a[2], 0)),
            'GetProcessHeap': (0, _ret(0x1000)),
            'HeapCreate': (12, _ret(0x1000)),
            'InterlockedExchange': (8, lambda e, a: e._xchg(a[0], a[1])),
            'InterlockedIncrement': (4, lambda e, a: e._add(a[0], 1)),
            'InterlockedDecrement': (4, lambda e, a: e._add(a[0], -1)),
            'InterlockedCompareExchange': (12, lambda e, a: e._cmpxchg(a[0], a[1], a[2])),
            'EnterCriticalSection': (4, _ret(0)), 'LeaveCriticalSection': (4, _ret(0)),
            'InitializeCriticalSection': (4, _ret(0)), 'DeleteCriticalSection': (4, _ret(0)),
            'GetLastError': (0, _ret(0)), 'SetLastError': (4, _ret(0)),
            'QueryPerformanceCounter': (4, lambda e, a: e._qpc(a[0])),
            'QueryPerformanceFrequency': (4, lambda e, a: (e.w32(a[0], 10000000), e.w32(a[0] + 4, 0), 1)[2]),
            'timeGetTime': (0, lambda e, a: getattr(e, 'clock', 0) // 10000), 'GetTickCount': (0, lambda e, a: getattr(e, 'clock', 0) // 10000),
            'OutputDebugStringA': (4, _ret(0)), 'SetEvent': (4, _ret(1)), 'ResetEvent': (4, _ret(1)),
            'CreateMutexA': (12, _ret(0x4444)), 'CreateMutexW': (12, _ret(0x4444)), 'ReleaseMutex': (4, _ret(1)),
            'CreateEventA': (16, _ret(0x4448)), 'CreateEventW': (16, _ret(0x4448)),
            'WaitForSingleObject': (8, _ret(0)),
            'TlsGetValue': (4, lambda e, a: e._tlsget(a[0])), 'TlsSetValue': (8, lambda e, a: e._tlsset(a[0], a[1])),
            'TlsAlloc': (0, lambda e, a: e._slot()), 'TlsFree': (4, _ret(1)),
            'GetCurrentThreadId': (0, _ret(1)), 'Sleep': (4, _ret(0)),
            'GetModuleFileNameA': (12, lambda e, a: e._wstr(a[1], a[2], b'C:\\alchemy\\dsound.dll')),
            'GetModuleHandleA': (4, _ret(0x10000000)), 'GetModuleHandleW': (4, _ret(0x10000000)),
            'GetModuleHandleExA': (12, lambda e, a: (e.w32(a[2], 0x10000000) if a[2] else 0, 1)[1]),
            'GetProcAddress': (8, lambda e, a: e._procaddr(a[1])), 'LoadLibraryA': (4, _ret(0)), 'LoadLibraryW': (4, _ret(0)),
            'FreeLibrary': (4, _ret(1)), 'GetSystemDirectoryA': (8, lambda e, a: e._wstr(a[0], a[1], b'C:\\windows\\system32')),
            'GetVersionExA': (4, lambda e, a: e._version(a[0])), 'GetForegroundWindow': (0, _ret(0)),
            'CreateFileA': (28, _ret(0xffffffff)), 'CreateFileW': (28, _ret(0xffffffff)), 'CloseHandle': (4, _ret(1)),
            'GetLocalTime': (4, _ret(0)), 'GetSystemTime': (4, _ret(0)),
            # (the C runtime's start-up, run by the DLL's entry point)
            'GetSystemTimeAsFileTime': (4, lambda e, a: (e.w32(a[0], 0), e.w32(a[0] + 4, 0), 0)[2]),
            'GetCurrentProcessId': (0, _ret(1)), 'GetCurrentProcess': (0, _ret(0xffffffff)),
            'GetCurrentThread': (0, _ret(0xfffffffe)),
            'GetCommandLineA': (0, lambda e, a: e._cstr(b'game.exe')), 'GetCommandLineW': (0, lambda e, a: e._cstr('game.exe'.encode('utf-16le') + b'\0')),
            'GetEnvironmentStringsW': (0, lambda e, a: e._cstr(b'\0\0\0\0')), 'GetEnvironmentStrings': (0, lambda e, a: e._cstr(b'\0\0')),
            'FreeEnvironmentStringsW': (4, _ret(1)), 'FreeEnvironmentStringsA': (4, _ret(1)),
            'GetStartupInfoA': (4, _ret(0)), 'GetStartupInfoW': (4, _ret(0)),
            'GetStdHandle': (4, _ret(0xffffffff)), 'GetFileType': (4, _ret(0)), 'SetHandleCount': (4, lambda e, a: a[0]),
            'GetACP': (0, _ret(1252)), 'GetOEMCP': (0, _ret(437)),
            'GetCPInfo': (8, lambda e, a: (e.w32(a[1], 1), e.w32(a[1] + 4, 0x3f), 1)[2]),
            'IsValidCodePage': (4, _ret(1)),
            'InitializeCriticalSectionAndSpinCount': (8, _ret(1)),
            'SetUnhandledExceptionFilter': (4, _ret(0)), 'IsDebuggerPresent': (0, _ret(0)),
            'IsProcessorFeaturePresent': (4, lambda e, a: 0),   # (only the CRT asks; ALchemy picks its kernels by CPUID,
                                                                #  which reports SSE2 here as on any real machine)
            'DisableThreadLibraryCalls': (4, _ret(1)),
            'VirtualAlloc': (16, lambda e, a: e.alloc(a[1])), 'VirtualFree': (12, _ret(1)),
            'HeapDestroy': (4, _ret(1)), 'GetVersion': (0, _ret(0x0a280105)),
            'FlsAlloc': (4, lambda e, a: e._slot()), 'FlsGetValue': (4, lambda e, a: e._tlsget(0x1000 + a[0])),
            'FlsSetValue': (8, lambda e, a: e._tlsset(0x1000 + a[0], a[1])),
            'WideCharToMultiByte': (32, lambda e, a: e._w2mb(a)), 'MultiByteToWideChar': (24, lambda e, a: e._mb2w(a)),
            'GetStringTypeW': (16, _ret(0)), 'GetStringTypeA': (20, _ret(0)), 'LCMapStringW': (24, _ret(0)), 'LCMapStringA': (24, _ret(0)),
            'GetLocaleInfoA': (16, _ret(0)), 'GetUserDefaultLCID': (0, _ret(0x409)),
            'EncodePointer': (4, lambda e, a: a[0]), 'DecodePointer': (4, lambda e, a: a[0]),
        }
        self.known = known
        addr = STUB_BASE
        for imp in self.pe.DIRECTORY_ENTRY_IMPORT:
            for i in imp.imports:
                name = (i.name or b'#%d' % i.ordinal).decode()
                self.uc.mem_write(i.address, struct.pack('<I', addr))
                self.uc.mem_write(addr, b'\xc3')
                self.stubs[addr] = (name, known.get(name))
                addr += 16
        self.next_stub = addr

    def _stub_hook(self, uc, address, size, _):
        name, k = self.stubs.get(address, ('?', None))
        if getattr(self, 'trace', False):
            esp = uc.reg_read(UC_X86_REG_ESP)
            print('import', name, 'from %08x' % self.r32(esp), [hex(self.r32(esp + 4 + 4 * j)) for j in range(4)])
        if k is None:
            self.stop_reason = 'import ' + name
            uc.emu_stop()
            return
        popb, fn = k
        esp = uc.reg_read(UC_X86_REG_ESP)
        ret = self.r32(esp)
        args = [self.r32(esp + 4 + 4 * j) for j in range(popb // 4)]
        r = fn(self, args)
        uc.reg_write(UC_X86_REG_EAX, (r or 0) & 0xffffffff)
        uc.reg_write(UC_X86_REG_ESP, esp + 4 + popb)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def _halloc(self, n):
        return self.alloc(max(n, 1))
    def _hrealloc(self, p, n):
        q = self.alloc(max(n, 1))
        old = self.blocks.get(p, 0)
        if p and old: self.uc.mem_write(q, bytes(self.uc.mem_read(p, min(old, n))))
        return q
    def _wstr(self, buf, n, s):
        s = s[:max(n - 1, 0)]
        if n: self.uc.mem_write(buf, s + b'\0')
        return len(s)
    def _procaddr(self, name):
        if name < 0x10000: return 0
        n = bytes(self.uc.mem_read(name, 64)).split(b'\0')[0].decode('latin-1')
        if n not in self.known: return 0         # (what the caller then does without it, as on an older Windows)
        for a, (nm, k) in self.stubs.items():
            if nm == n: return a
        a = self.next_stub; self.next_stub += 16
        self.uc.mem_write(a, b'\xc3'); self.stubs[a] = (n, self.known[n])
        return a
    def _version(self, p):     # (Windows XP SP3, as an OSVERSIONINFOA)
        self.uc.mem_write(p + 4, struct.pack('<IIII', 5, 1, 2600, 2))
        return 1
    def _rws(self, p, n):     # a UTF-16 string, n units or to its NUL (n = -1, NUL included)
        out = []
        while n < 0 or len(out) < n:
            c = struct.unpack('<H', self.uc.mem_read(p + 2 * len(out), 2))[0]
            out.append(c)
            if n < 0 and c == 0: break
        return out
    def _w2mb(self, a):
        u = self._rws(a[2], a[3] if a[3] != 0xffffffff else -1)
        b = bytes(c if c < 256 else 0x3f for c in u)
        if a[5] == 0: return len(b)
        b = b[:a[5]]; self.uc.mem_write(a[4], b); return len(b)
    def _mb2w(self, a):
        n = a[3] if a[3] != 0xffffffff else -1
        b = bytes(self.uc.mem_read(a[2], n)) if n >= 0 else bytes(self.uc.mem_read(a[2], 4096)).split(b'\0')[0] + b'\0'
        if a[5] == 0: return len(b)
        b = b[:a[5]]; self.uc.mem_write(a[4], b''.join(struct.pack('<H', c) for c in b)); return len(b)
    def _cstr(self, b):
        p = self.alloc(len(b) + 2); self.uc.mem_write(p, b); return p
    def _tlsget(self, i):
        # (the CRT's per-thread data: one zeroed block per slot, there from the start, as after its _getptd)
        return self.tls.get(i, 0)
    def _qpc(self, p):     # (a clock that moves: 1 ms a reading)
        self.clock = getattr(self, 'clock', 0) + 10000
        self.w32(p, self.clock & 0xffffffff); self.w32(p + 4, self.clock >> 32); return 1
    def _slot(self): self.slots += 1; return self.slots
    def _tlsset(self, i, v): self.tls[i] = v; return 1
    def _xchg(self, p, v): o = self.r32(p); self.w32(p, v); return o
    def _add(self, p, d): v = (self.r32(p) + d) & 0xffffffff; self.w32(p, v); return v
    def _cmpxchg(self, p, x, c):
        o = self.r32(p)
        if o == c: self.w32(p, x)
        return o

    # ------------------------------------------------------------------ memory
    def alloc(self, n):
        p = (self.heap + 15) & ~15
        self.heap = p + n + 16
        if self.heap > HEAP_BASE + HEAP_SIZE: raise MemoryError('emulator heap')
        self.uc.mem_write(p, b'\0' * n)
        self.blocks[p] = n
        return p
    def w32(self, a, v): self.uc.mem_write(a, struct.pack('<I', v & 0xffffffff))
    def r32(self, a): return struct.unpack('<I', self.uc.mem_read(a, 4))[0]
    def wf(self, a, v): self.uc.mem_write(a, struct.pack('<f', v))
    def rf(self, a): return struct.unpack('<f', self.uc.mem_read(a, 4))[0]
    def wfa(self, a, vs): self.uc.mem_write(a, struct.pack('<%df' % len(vs), *vs))
    def rfa(self, a, n): return list(struct.unpack('<%df' % n, self.uc.mem_read(a, 4 * n)))
    def wbytes(self, a, b): self.uc.mem_write(a, bytes(b))
    def rbytes(self, a, n): return bytes(self.uc.mem_read(a, n))

    # ------------------------------------------------------------------ calls
    def call(self, addr, *args, **regs):
        uc = self.uc
        esp = STACK_TOP - 0x100
        for v in reversed(args):     # an int, ('f', x) a float, ('d', x) a double (two slots)
            if isinstance(v, tuple) and v[0] == 'd':
                esp -= 8; self.uc.mem_write(esp, struct.pack('<d', v[1]))
            else:
                if isinstance(v, tuple): v = struct.unpack('<I', struct.pack('<f', v[1]))[0]
                esp -= 4; self.w32(esp, v)
        esp -= 4; self.w32(esp, RET_MAGIC)
        for r in ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp'):
            uc.reg_write(globals()['UC_X86_REG_' + r.upper()], regs.get(r, 0) & 0xffffffff)
        uc.reg_write(UC_X86_REG_ESP, esp)
        uc.reg_write(UC_X86_REG_FPCW, self.fpucw)
        uc.reg_write(UC_X86_REG_MXCSR, 0x1f80)
        self.stop_reason = None
        try:
            uc.emu_start(addr, RET_MAGIC)
        except UcError as ex:
            eip = uc.reg_read(UC_X86_REG_EIP)
            if eip != RET_MAGIC:
                raise RuntimeError('emulation fault at %08x: %s' % (eip, ex))
        if self.stop_reason: raise RuntimeError('stopped: ' + self.stop_reason)
        return uc.reg_read(UC_X86_REG_EAX)

