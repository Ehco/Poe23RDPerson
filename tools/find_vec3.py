#!/usr/bin/env python
"""Find a float32 triple in the game process (private RW memory), print hits and
nearby floats. Usage: python find_vec3.py x y z [--tol T] [--near N]
Read-only. Uses numpy (venv python)."""
import ctypes, ctypes.wintypes as W, struct, sys, argparse, time
import numpy as np
import rig_probe as r

k32 = ctypes.windll.kernel32
k32.VirtualQueryEx.restype = ctypes.c_size_t
k32.VirtualQueryEx.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t]

class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p),
                ("AllocationProtect", W.DWORD), ("RegionSize", ctypes.c_size_t),
                ("State", W.DWORD), ("Protect", W.DWORD), ("Type", W.DWORD)]

def regions(proc, want_write=True):
    mbi = MBI(); addr = 0x10000
    out = []
    while addr < 0x7FFFFFFF0000:
        if k32.VirtualQueryEx(proc.h, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(mbi)) == 0:
            break
        b = mbi.BaseAddress or addr
        sz = mbi.RegionSize
        if mbi.State == 0x1000:
            p = mbi.Protect & 0xFF
            if p in (0x04, 0x40, 0x08, 0x20, 0x80):
                out.append((b, sz, mbi.Type, p))
        addr = b + (sz or 0x1000)
    return out

CHUNK = 8 * 1024 * 1024

_big_bufs = {}
def read_big(proc, addr, n):
    """ReadProcessMemory into a correctly-sized buffer (rig_probe.Proc.read caps at 64 KB)."""
    buf = ctypes.create_string_buffer(n)
    got = ctypes.c_size_t()
    ok = k32.ReadProcessMemory(proc.h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got))
    if not ok or got.value < n:
        # partial reads happen at region edges; accept the available bytes
        if ok and got.value > 0:
            return buf.raw[:got.value]
        return None
    return buf.raw

def scan(proc, seeds, tol, quiet=False):
    # build uint32 patterns
    pats = np.array([np.float32(v).view(np.uint32) for v in seeds], dtype=np.uint32)
    hits = []
    reg = regions(proc)
    t0 = time.time()
    if not quiet:
        print(f"regions={len(reg)} scan_bytes={sum(s for _,s,_,_ in reg)/1e9:.2f}GB tol={tol}")
    for i, (base, size, typ, prot) in enumerate(reg):
        if size < 12:
            continue
        pos = 0
        while pos < size:
            n = min(CHUNK, size - pos)
            buf = read_big(proc, base + pos, n)
            if buf is None:
                n = min(0x100000, size - pos)
                buf = read_big(proc, base + pos, n)
                if buf is None:
                    break
            # only aligned 4-byte lanes
            m = (len(buf) // 4) * 4
            if m < 12:
                pos += n
                continue
            a = np.frombuffer(buf[:m], dtype=np.uint32)
            idx = np.nonzero(a == pats[0])[0]
            idx = idx[idx + 2 < len(a)]
            if idx.size:
                ok = (a[idx + 1] == pats[1]) & (a[idx + 2] == pats[2])
                for j in idx[ok]:
                    hits.append((base + pos + int(j) * 4, tuple(np.frombuffer(buf[int(j)*4:int(j)*4+12], dtype=np.float32))))
            pos += n
            if pos < size and (size - pos) < 12:
                break
        if (not quiet) and (i % 32 == 0 or (time.time() - t0) > 20):
            print(f"  {i+1}/{len(reg)} hits={len(hits)} t={time.time()-t0:.1f}s", flush=True)
    return hits

def dump_near(proc, addr, span=0x80):
    start = addr - span
    buf = proc.read(start, span * 2)
    if not buf:
        print("  unreadable near"); return
    for off in range(0, len(buf) - 15, 16):
        fl = struct.unpack_from("<4f", buf, off)
        i4 = struct.unpack_from("<4I", buf, off)
        print(f"  +0x{start+off-addr+span:04X}  {fl[0]:12.4f} {fl[1]:12.4f} {fl[2]:12.4f} {fl[3]:12.4f}   | {i4[0]:08X} {i4[1]:08X}")

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("vals", nargs=3, type=float)
    ap.add_argument("--tol", type=float, default=0.0)
    ap.add_argument("--near", type=int, default=0x80)
    a = ap.parse_args()
    pid = r.find_pid()
    if not pid:
        print("NOGAME"); return
    proc = r.Proc(pid)
    try:
        seeds = [np.float32(v) for v in a.vals]
        hits = scan(proc, seeds, a.tol)
        print(f"hits={len(hits)}")
        for addr, vals in hits[:40]:
            print(f"0x{addr:X}  ({vals[0]:.6f}, {vals[1]:.6f}, {vals[2]:.6f})")
        if a.near and hits:
            print("\nNEARBY first hit:")
            dump_near(proc, hits[0][0], a.near)
    finally:
        proc.close()

if __name__ == "__main__":
    main()
