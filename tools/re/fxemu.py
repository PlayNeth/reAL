"""ALchemy 2.4.2.1's EAX 4 effects (CFx objects and their CPlug DSP) run in the emulator, one at a time, as a slot
would: constructed, activated at a rate, properties written through the CFx update, blocks processed in place."""
import struct
import capstone

# name: (size of the object, its constructor (esi = object, eax = host), the CFx update (ecx = object + 8), number of
# properties).  (The reverb is rvemu.py's.)
FX = {'agc':        (0x4b178, 0x10052520, 0x10052620, 1),
      'autowah':    (0xf4,    0x100526a0, 0x10052800, 4),
      'chorus':     (0x3304,  0x10051c10, 0x10051db0, 6),
      'distortion': (0x100,   0x10050f90, 0x10051100, 5),
      'echo':       (0xf0,    0x100515a0, 0x10051730, 5),
      'eq':         (0x2a0,   0x10052c60, 0x10052d60, 10),
      'flanger':    (0x1b7c,  0x10051fa0, 0x10052120, 6),
      'fshift':     (0xc4,    0x10052320, 0x10052460, 3),
      'pshift':     (0x21a0,  0x10052a60, 0x10052ba0, 2),
      'ringmod':    (0x168,   0x10051350, 0x10051480, 3),
      'vmorph':     (0x154,   0x100518c0, 0x10051a50, 6)}

STEREO = ('chorus', 'echo')

class Fx:
    def __init__(self, e, name, rate, started=True):
        self.e = e
        size, ctor, upd, nprops = FX[name]
        self.upd, self.nprops = upd, nprops
        stub = e.alloc(16); e.wbytes(stub, b'\x31\xc0\xc2\x04\x00')        # xor eax, eax; ret 4 (host methods)
        vt = e.alloc(64)
        for i in range(16): e.w32(vt + 4 * i, stub)
        host = self.host = e.alloc(0x40)        # what the slot hands a new plug: its format
        # made at the slot's format: a slot's submix has one channel whatever the speakers (0x1002e3c0).  The graph asks
        # for the output at the device's channels: the chorus and the echo (0x10056dd0) give two, the others can't tell
        # the two sides apart and give the one, which the mixer copies to every speaker (0x1002c430)
        e.w32(host, vt); e.w32(host + 0xc, rate); e.w32(host + 0x10, 5); e.w32(host + 0x14, 1); e.w32(host + 0x18, 0)
        o = self.o = e.alloc(size + 64)
        e.call(ctor, esi=o, eax=host)
        p = self.plug = o + 0x10
        conn = e.alloc(0x40); e.w32(conn, vt)
        e.w32(p + 0x1c, conn)
        pvt = e.r32(p)
        for i in range(4): e.w32(p + 0x24 + 4 * i, e.r32(p + 8 + 4 * i))
        self.stereo = name in STEREO
        if self.stereo: e.w32(p + 0x2c, 2)
        self.name = name
        if started: self.set_state(3)
        # the property block (EAX order) and its dirty word, as the CFx update reads them (this = object + 8)
        self.dirty = self._dirty_offset()
        self.props = self.dirty - 4 * nprops
        self.desc = e.alloc(0x40)

    def set_state(self, n):
        """3: a sound is sent to the slot; 2: none is any more (each state's handler on the way)"""
        r = self.e.call(self.e.r32(self.e.r32(self.plug) + 4), n, ecx=self.plug)
        if r & 0x80000000: raise RuntimeError('%s: SetState failed %08x' % (self.name, r))
        self.state = n

    def tail(self):
        """the frames an effect with a delay line still plays when stopped (0: none, or all of them)"""
        at = {'echo': 0x88, 'chorus': 0x32b0, 'flanger': 0x1b28}.get(self.name)
        return struct.unpack('<i', self.e.rbytes(self.plug + at, 4))[0] if at else 0

    def _dirty_offset(self):
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        code = self.e.rbytes(self.upd, 64)
        for i in md.disasm(code, self.upd):
            if i.mnemonic == 'lea' and i.op_str.startswith('e') and '+ 0x' in i.op_str:
                return int(i.op_str.split('+ ')[1].rstrip(']'), 16)
        raise RuntimeError('no dirty word in the update at %x' % self.upd)

    def set(self, words, mask):
        """properties (EAX order, 32-bit words) for the dirty bits in mask, through the CFx update"""
        e = self.e
        this = self.o + 8
        for i, w in enumerate(words[:self.nprops]): e.w32(this + self.props + 4 * i, w)
        e.w32(this + self.dirty, mask)
        e.call(self.upd, ecx=this)

    def process(self, L):
        """one block (a whole number of 8-frame steps) processed in place; the output's two sides (one of an effect with
        one side: twice the same)"""
        e = self.e
        n = len(L)
        if getattr(self, 'n', 0) < n:
            self.n = n; self.bl = e.alloc(4 * n); self.br = e.alloc(4 * n)
        e.wfa(self.bl, L); e.wfa(self.br, [0.0] * n)
        e.w32(self.desc + 4, n); e.w32(self.desc + 8, self.bl); e.w32(self.desc + 0xc, self.br)
        ivt = e.r32(self.o + 0x28)
        e.call(e.r32(ivt + 4), self.desc, ecx=self.o + 0x28)
        l = e.rfa(self.bl, n)
        return l, e.rfa(self.br, n) if self.stereo else l
