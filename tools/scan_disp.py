#!/usr/bin/env python
"""scan_disp.py — scan the exe .text for instructions referencing a displacement.
Usage: python scan_disp.py 0x2F8 [0x2FC ...]"""
import sys, struct, time
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64, CS_OP_MEM, CS_OP_IMM

EXE = r"C:\Program Files (x86)\Steam\steamapps\common\Path of Exile 2\PathOfExileSteam.exe"
targets = set(int(x, 0) for x in sys.argv[1:]) or {0x2F8, 0x2FC}
pe = pefile.PE(EXE, fast_load=True)
img = pe.OPTIONAL_HEADER.ImageBase
text = None
for s in pe.sections:
    if s.Name.rstrip(b"\x00") == b".text":
        text = s
        break
if text is None:
    print("no .text"); sys.exit(1)
data = pe.get_data(text.VirtualAddress, text.Misc_VirtualSize)
va = img + text.VirtualAddress
print("text va=0x%X size=0x%X targets=%s" % (va, len(data), [hex(t) for t in sorted(targets)]))
md = Cs(CS_ARCH_X86, CS_MODE_64)
md.detail = True
hits = []
t0 = time.time()
for ins in md.disasm(data, va):
    if ins.mnemonic.startswith("mov") or ins.mnemonic.startswith("lea") or ins.mnemonic.startswith("cmp") or ins.mnemonic.startswith("add"):
        for op in ins.operands:
            if op.type == CS_OP_MEM and op.mem.disp in targets and op.mem.base != 0:
                hits.append((ins.address, ins.mnemonic, ins.op_str, ins.size))
                break
print("instructions=%s hits=%d" % ("?", len(hits)))
for a, m, o, sz in hits[:400]:
    print("0x%X rva=0x%X %s %s" % (a, a - img, m, o))
print("done %.1fs" % (time.time() - t0))
