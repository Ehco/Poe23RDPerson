#!/usr/bin/env python
"""find_keytable.py — search for a 256-byte key-state table while a movement key is held.
Looks for blocks where byte[VK_W]=1 and byte[VK_A/S/D]=0; checks scan-code indexing too.
Read-only. Game must be foreground for the held key to register."""
import ctypes, ctypes.wintypes as W, sys, time
import numpy as np
import rig_probe as r
import find_vec3 as f

u = ctypes.windll.user32
SCAN_W = 0x11
VK_W = 0x57

def scan_table(proc, hold_ms=1500):
    regions = [x for x in f.regions(proc) if x[2] == 0x20000 and (x[3] & 0xFF) == 0x04 and x[1] < 0x10000000]
    print("regions=%d bytes=%.2fGB" % (len(regions), sum(s for _, s, _, _ in regions)/1e9))
    hits = []
    kinds = (("vk", 0x57, 0x41, 0x53, 0x44), ("scan", 0x11, 0x1E, 0x1F, 0x20))
    for i, (base, size, typ, prot) in enumerate(regions):
        pos = 0
        while pos < size:
            n = min(0x400000, size - pos)
            buf = f.read_big(proc, base + pos, n)
            if buf is None:
                pos += n
                continue
            if len(buf) >= 0x200:
                a = np.frombuffer(buf, dtype=np.uint8)
                total = len(a)
                for kind, w_index, a_index, s_index, d_index in kinds:
                    idx = np.nonzero(a[w_index:] == 1)[0]
                    for j in idx:
                        start = int(j) - w_index
                        if start < 0 or start + 0x100 > total:
                            continue
                        if a[start + a_index] != 0 or a[start + s_index] != 0 or a[start + d_index] != 0:
                            continue
                        blk = a[start:start + 0x100]
                        nz = int(np.count_nonzero(blk))
                        if nz <= 8:
                            hits.append((base + pos + start, kind, [hex(x) for x in np.nonzero(blk)[0]]))
            pos += n
        if (i & 31) == 0:
            print("  %d/%d hits=%d" % (i, len(regions), len(hits)), flush=True)
    return hits

def main():
    hold_ms = int(sys.argv[1]) if len(sys.argv) > 1 else 1500
    pid = r.find_pid(); proc = r.Proc(pid)
    try:
        hwnd = u.FindWindowW(None, "Path of Exile 2")
        u.SetForegroundWindow(hwnd); time.sleep(0.15)
        u.keybd_event(0x57, 0x11, 0, 0)
        time.sleep(hold_ms / 1000.0)
        hits = scan_table(proc, hold_ms)
        u.keybd_event(0x57, 0x11, 0x0002, 0)
        print("hits=%d" % len(hits))
        for addr, kind, nz in hits[:80]:
            print("0x%X %-4s nonzero=%s" % (addr, kind, nz))
    finally:
        proc.close()

if __name__ == "__main__":
    main()
