#!/usr/bin/env python3
"""Disassemble ALchemy's dsound.dll (2.4.2.1) at an address: disx.py <hex address> [instructions].
Run with python3 -I (a script named dis.py would shadow the standard library's)."""
import os, sys
import capstone, pefile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import dll_path

pe = pefile.PE(dll_path()); img = pe.get_memory_mapped_image(); base = pe.OPTIONAL_HEADER.ImageBase
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
a = int(sys.argv[1], 16); n = int(sys.argv[2]) if len(sys.argv) > 2 else 80
for i in md.disasm(img[a - base:a - base + n * 16], a):
    print('%x  %-6s %s' % (i.address, i.mnemonic, i.op_str))
    n -= 1
    if n == 0: break
