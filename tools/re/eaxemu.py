"""ALchemy 2.4.2.1's EAX 2.0 / 3.0 property path in the emulator: the listener property handlers (as a
Set request reaches them), the listener -> reverb property conversions, the source conversions into a voice's
four gains and the voice low-pass coefficient."""
import struct
from rvemu import Reverb

L_HANDLER = {2: 0x10025b30, 3: 0x10026980}      # EAX 2 / 3 listener property set handlers (ebx = request)
L_OFFSET = {2: 0x2284, 3: 0x22f0}               # the listener block in the reverb effect
L_RESET = {2: 0x1004bb40, 3: 0x100456b0}         # eax = block
L_APPLY = {2: 0x1004bba0, 3: 0x10045740}         # eax = properties, edi = block
PROPS_DEFAULT = 0x10043f40                       # eax = properties
S_GAINS = {2: 0x1004a8a0, 3: 0x1004c890}         # edi = voice block, stack: listener block
SLOT_HANDLER = 0x10028540                        # EAX 4 FX slots (stack: request)
SLOT0_GUID = 0x100b3b2c                          # EAXPROPERTYID_EAX40_FXSlot0
LP_COEF = 0x10031000                             # esi = filter (Q15 coefficient at +4), stack: gain, f/fs

class Eax:
    def __init__(self, e):
        self.e = e
        self.rv = Reverb(e, 48000)
        fx = self.fx = self.rv.o
        e.w32(fx + 4, 1000)                       # a reference that the handler's AddRef / Release keep alive
        stub = e.alloc(16); e.wbytes(stub, b'\x31\xc0\xc3')                  # xor eax, eax; ret
        vt = e.alloc(16); e.w32(vt, stub); e.w32(vt + 4, stub)
        slot = self.slot = e.alloc(0x60); e.w32(slot + 8, vt); e.w32(slot + 0x14, fx)    # FX slot 0: its lock, the reverb
        mixer = e.alloc(0x600); e.w32(mixer + 0x598, slot)
        self.ctx = e.alloc(0x40)
        dev = self.dev = e.alloc(0x600); e.w32(dev + 0x38, self.ctx); e.w32(dev + 0x56c, mixer)
        self.req = e.alloc(0x40); self.data = e.alloc(0x80)

    def block(self, ver): return self.fx + L_OFFSET[ver]

    def reset(self, ver, env_copy=None):
        e = self.e; b = self.block(ver)
        if ver == 3 and env_copy is not None: e.w32(b + 0x70, env_copy)
        e.call(L_RESET[ver], eax=b)
        e.w32(self.ctx + 0x28, ver); e.w32(self.ctx + 0x2c, 0xff)            # this version in use, slots loaded

    def set(self, ver, pid, payload):
        """a listener Set (not deferred); True when ALchemy returns S_OK"""
        e = self.e; r = self.req
        e.wbytes(self.data, payload)
        for off, w in ((0, self.dev), (0x14, 2), (0x18, pid), (0x1c, len(payload)), (0x20, self.data)): e.w32(r + off, w)
        return e.call(L_HANDLER[ver], r, ebx=r) == 0      # (EAX 3: ebx; EAX 2: the stack)

    def apply(self, ver):
        """the conversion into a default reverb property block: (listener block 0xc0 bytes, properties 0x60)"""
        e = self.e; p = e.alloc(0x60)
        e.call(PROPS_DEFAULT, eax=p)
        e.call(L_APPLY[ver], eax=p, edi=self.block(ver))
        return e.rbytes(self.block(ver), 0xc0), e.rbytes(p, 0x60)

    def source(self, ver, lstate, buf, geom):
        """the four voice gains from a listener block, a buffer block and the geometry
        (x, cone factor, cone inside, outside, outside volume, distance factor, rolloff factor)"""
        e = self.e
        x, cf, inner, outer, ov, df, ro = geom
        lb = e.alloc(0xc0); e.wbytes(lb, lstate)
        ds3d = e.alloc(0x80); e.wf(ds3d + 0x30, df); e.wf(ds3d + 0x34, ro)
        v = e.alloc(0x100); e.w32(v, ds3d)
        e.w32(v + 0x1c, inner); e.w32(v + 0x20, outer); e.w32(v + 0x30, ov & 0xffffffff)
        e.wf(v + 0x78, cf); e.wf(v + 0x7c, x)
        blk = e.alloc(0x80); e.w32(blk, v); e.wbytes(blk + 4, buf)
        dirty, out = (0x38, 0x40) if ver == 2 else (0x4c, 0x54)
        e.w32(blk + dirty, 0xffffffff)
        e.call(S_GAINS[ver], lb, edi=blk)
        return e.rbytes(blk + out, 16)

    def source1(self, mix, dist, mn, df, ro, dg, cg):
        """EAX 1's direct path and reverb send (0x10049c30) of a source at dist (its minimum distance mn), with
        DirectSound3D's factors and its gains for distance and cone"""
        e = self.e
        src = e.alloc(0x100); lis = e.alloc(0x80); b = e.alloc(0x40)
        e.w32(src, lis); e.wf(src + 0x58, dist); e.wf(src + 0x34, mn); e.wf(src + 0x84, dg); e.wf(src + 0x80, cg)
        e.wf(lis + 0x30, df); e.wf(lis + 0x34, ro)
        e.w32(b, src); e.wf(b + 4, mix); e.w32(b + 8, 1)
        e.call(0x10049c30, esi=b)
        return e.rbytes(b + 0x10, 8)

    def lp_coef(self, g, r):
        """as the voice update calls it (0x100341eb): f/fs limited to 0.5 first"""
        e = self.e; f = e.alloc(16)
        e.call(LP_COEF, ('f', g), ('f', min(r, 0.5)), 0, esi=f)
        return struct.unpack('<i', e.rbytes(f + 4, 4))[0]

    def load(self, o):
        """put an effect object (fxemu.Fx(...).o) in slot 0 and give it its EAX 4 defaults, as LOADEFFECT does"""
        e = self.e
        e.w32(o + 4, 1000); e.w32(self.slot + 0x14, o)
        e.call(e.r32(e.r32(o) + 4), 4, ecx=o)
        e.w32(self.ctx + 0x28, 4); e.w32(self.ctx + 0x2c, 0xff)

    def slot_op(self, flags, pid, payload, length):
        """a request to FX slot 0 (flags 1 get, 2 set): (ok, the length handed back, the data buffer)"""
        e = self.e; r = self.req
        e.wbytes(self.data, payload.ljust(0x80, b'\0'))
        e.wbytes(r + 4, e.rbytes(SLOT0_GUID, 16))
        for off, w in ((0, self.dev), (0x14, flags), (0x18, pid), (0x1c, length), (0x20, self.data)): e.w32(r + off, w)
        ok = e.call(SLOT_HANDLER, r) == 0
        return ok, e.r32(r + 0x1c), e.rbytes(self.data, 0x80)

# ---------------------------------------------------------------- EAX 4.0 context and sources
C4_HANDLER, S4_HANDLER = 0x10028260, 0x10027400   # stack: request; request[0] = the buffer
C4_RESET = 0x1004f670                              # eax = context block (ctx + 0x8c)
S4_GAINS = 0x1004e7e0                              # ebx = source block (buffer + 0x218), stack: the slot table
SLOT_GUIDS = 0x100b3b2c                            # EAXPROPERTYID_EAX40_FXSlot0..3, 16 bytes apart
PRIMARY_GUID = 0x100aef4c                          # EAX_PrimaryFXSlotID
S4_DEFAULTS, SEND_DEFAULTS = 0x100b4590, 0x100b4780

class Eax4:
    """a buffer whose EAX 4 source block (buffer + 0x218: +0 the context block, +4 the voice, +8 the source
    properties, +0x50 the sends, +0xd0 the active slots, +0xf0 / +0xf4 dirty) and context (+0x38; its EAX 4
    block at +0x8c) the handlers and the conversion use"""
    def __init__(self, e):
        self.e = e
        self.ctx = e.alloc(0x100); e.w32(self.ctx + 0x28, 4); e.w32(self.ctx + 0x2c, 0xff)
        self.buf = e.alloc(0x600); e.w32(self.buf + 0x38, self.ctx)
        self.src = self.buf + 0x218
        e.w32(self.src, self.ctx + 0x8c)
        self.req = e.alloc(0x40); self.data = e.alloc(0x110)
        self.reset()

    def guid(self, i): return self.e.rbytes(SLOT_GUIDS + 16 * i, 16)
    def primary(self): return self.e.rbytes(PRIMARY_GUID, 16)

    def reset(self):
        """the context block from ALchemy's reset (0x1004f670); the source block from ALchemy's per-buffer default
        tables (0x100b4590 properties, 0x100b4780 sends), active slots {NULL, primary}, everything dirty"""
        e = self.e; s = self.src
        e.call(C4_RESET, eax=self.ctx + 0x8c)
        e.wbytes(s + 8, e.rbytes(S4_DEFAULTS, 0x48))
        for i in range(4): e.wbytes(s + 0x50 + 0x20 * i, e.rbytes(SEND_DEFAULTS, 0x20))
        e.wbytes(s + 0xd0, bytes(16) + self.primary())
        e.w32(s + 0xf0, 0x7ffff)
        for i in range(4): e.w32(s + 0xf4 + 4 * i, 0xff)

    def state(self): return self.e.rbytes(self.ctx + 0x8c, 0x24), self.e.rbytes(self.src + 8, 0xfc)

    def op(self, kind, flags, pid, payload, length):
        """kind 1 context, 2 source: (ok, the length handed back, the data buffer)"""
        e = self.e; r = self.req
        e.wbytes(self.data, payload.ljust(0x110, b'\0'))
        for off, w in ((0, self.buf), (0x14, flags), (0x18, pid), (0x1c, length), (0x20, self.data)): e.w32(r + off, w)
        ok = e.call(C4_HANDLER if kind == 1 else S4_HANDLER, r) == 0
        return ok, e.r32(r + 0x1c), e.rbytes(self.data, 0x100)

    def gains(self, ctxb, srcb, slots, geom, doppler):
        """the voice's gains: [direct, direct HF, send 0..3, send HF 0..3].  slots: 4 x (flags, effect type,
        reverb decay, HF ratio, air absorption HF, HF reference, room roll-off, reverb flags)"""
        e = self.e; s = self.src
        e.wbytes(self.ctx + 0x8c, ctxb); e.wbytes(s + 8, srcb)
        e.w32(s + 0xf0, 0xffffffff)
        for i in range(4): e.w32(s + 0xf4 + 4 * i, 0xffffffff)
        x, cf, inner, outer, ov, df, ro = geom
        ds3d = e.alloc(0x80); e.wf(ds3d + 0x30, df); e.wf(ds3d + 0x34, ro); e.wf(ds3d + 0x38, doppler)
        v = e.alloc(0x100); e.w32(v, ds3d)
        e.w32(v + 0x1c, inner); e.w32(v + 0x20, outer); e.w32(v + 0x30, ov & 0xffffffff)
        e.wf(v + 0x78, cf); e.wf(v + 0x7c, x)
        e.w32(s + 4, v)
        stub = e.alloc(16); e.wbytes(stub, b'\x31\xc0\xc3')               # the slot lock: lock / unlock, no arguments
        vt = e.alloc(16); e.w32(vt, stub); e.w32(vt + 4, stub)
        table = e.alloc(0x20)
        for i, (fl, typ, decay, hfr, air, hfref, rro, rvf) in enumerate(slots):
            slot = e.alloc(0x60); e.w32(slot + 8, vt); e.w32(slot + 0x44, fl)
            if typ:
                fx = e.alloc(0x2560); e.w32(fx, vt); e.w32(fx + 4, 1000); e.w32(fx + 0xc, typ)
                rv = fx + 0x23a8
                e.call(L_RESET[3], eax=rv)
                e.wf(rv + 0x18, decay); e.wf(rv + 0x1c, hfr); e.wf(rv + 0x5c, air); e.wf(rv + 0x60, hfref)
                e.wf(rv + 0x68, rro); e.w32(rv + 0x6c, rvf)
                e.w32(slot + 0x14, fx)
            e.w32(table + 4 + 4 * i, slot)
        e.call(S4_GAINS, table, ebx=s)
        return e.rbytes(s + 0x11c, 40)
