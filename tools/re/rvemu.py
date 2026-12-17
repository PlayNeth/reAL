"""ALchemy 2.4.2.1's reverb (CFxReverb + CPlugReverb + CHRvbReverb) run in the emulator as a slot runs it:
EAX 1.0 properties (or a property block) in, the parameter block CHRvbParamUpdate makes (fn 0x10060c50) and the
engine's eight raw outputs (FL FR FC BL BR Cx SL SR, before the plug folds Cx into BL/BR) out."""
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EBP

CTOR, UPDATE, PARAMS = 0x10050ca0, 0x10050e90, 0x10060c50
AFTER_ENGINE = 0x10053893          # CPlugReverb process, back from 0x1005c1b0 (the engine), before the fold
SLOTS = (0, 1, 2, 4, 5, 8, 9, 10)  # the out descriptor's speaker slots (+0xc + 4k) of FL FR FC BL BR Cx SL SR
BLOCK = 128                        # the engine's buffers are 128 frames

class Reverb:
    def __init__(self, e, rate):
        self.e = e
        stub = e.alloc(16); e.wbytes(stub, b'\x31\xc0\xc2\x04\x00')        # xor eax, eax; ret 4
        vt = e.alloc(64)
        for i in range(16): e.w32(vt + 4 * i, stub)
        def fmt(ch, mask):
            h = e.alloc(0x40); e.w32(h, vt)
            for i, w in enumerate((rate, 5, ch, mask)): e.w32(h + 0xc + 4 * i, w)
            return h
        src, dst = fmt(1, 0), fmt(8, 0x63f)            # mono send bus in, the 8-speaker layout out
        o = self.o = e.alloc(0x2550 + 64)
        e.call(CTOR, src, esi=o, eax=dst)
        p = self.plug = o + 0x10
        conn = e.alloc(0x40); e.w32(conn, vt); e.w32(p + 0x1c, conn)
        r = e.call(e.r32(e.r32(p) + 4), 3, ecx=p)       # SetState: running
        if r & 0x80000000: raise RuntimeError('reverb: SetState failed %08x' % r)
        self.iface = o + 0x28                          # plug + 0x18: the process interface (this of 0x100537b0)
        self.inbuf = e.alloc(4 * BLOCK)
        self.out = [e.alloc(4 * BLOCK) for _ in range(12)]
        self.desc = e.alloc(0x40)
        self.params = None; self.props = None; self._pending = None; self.snap = None
        e.uc.hook_add(UC_HOOK_CODE, self._on_params, begin=PARAMS, end=PARAMS)
        e.uc.hook_add(UC_HOOK_CODE, self._on_engine, begin=AFTER_ENGINE, end=AFTER_ENGINE)

    # the first parameter computation with something dirty: its property block and, when it returns, the parameters
    def _on_params(self, uc, addr, size, _):
        e = self.e; esp = uc.reg_read(UC_X86_REG_ESP)
        params, props = e.r32(esp + 4), e.r32(esp + 8)
        if e.r32(props + 0x5c) and self.params is None:
            self.props = e.rbytes(props, 0x60)
            ret = e.r32(esp)
            self._pending = params
            def back(uc2, a2, s2, __):
                if self._pending is not None:
                    self.params = e.rbytes(self._pending, 0x15c); self._pending = None
            uc.hook_add(UC_HOOK_CODE, back, begin=ret, end=ret)

    def _on_engine(self, uc, addr, size, _):
        e = self.e; ebp = uc.reg_read(UC_X86_REG_EBP)
        n = self.n
        self.snap = [e.rfa(e.r32(ebp + 0x1080 + 0xc + 4 * k), n) if e.r32(ebp + 0x1080 + 0xc + 4 * k) else [0.0] * n
                     for k in SLOTS]

    def eax1(self, env, vol, decay, damp):
        """EAX 1.0 listener (environment, volume, decay, damping), all set at once, then the CFx update"""
        e = self.e; b = self.o + 8 + 0x2264
        e.w32(b, env); e.wf(b + 4, vol); e.wf(b + 8, decay); e.wf(b + 0xc, damp)
        e.w32(b + 0x10, 0xf)
        e.call(UPDATE, ecx=self.o + 8)
        return e.rbytes(self.o + 8 + 0x2204, 0x60)

    def set_props(self, words):
        """a property block (23 words; 0x5c, the dirty mask, all set) straight into the plug's copy"""
        e = self.e; b = self.o + 8 + 0x10f0
        for i, w in enumerate(words): e.w32(b + 4 * i, w)
        e.w32(b + 0x5c, 0xffffffff)

    def process(self, x):
        """one block of mono input (at most 128 frames) -> the 8 raw outputs"""
        e = self.e; n = len(x)
        assert n <= BLOCK
        e.wfa(self.inbuf, x)
        e.w32(self.iface + 0x3c, self.inbuf)           # the pulled input's channel pointer
        e.w32(self.desc + 4, n)
        for i, b in enumerate(self.out):
            e.wfa(b, [0.0] * n); e.w32(self.desc + 8 + 4 * i, b)
        self.snap = None; self.n = n
        e.call(e.r32(e.r32(self.iface) + 4), self.desc, ecx=self.iface)
        if self.snap is None: raise RuntimeError('reverb: the engine did not run')
        return self.snap
