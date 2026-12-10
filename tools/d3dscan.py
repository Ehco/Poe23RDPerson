#!/usr/bin/env python
"""d3dscan.py — find the engine's D3D11 objects by scanning game .data/.bss for
pointers whose target (vtable or object) lives inside d3d11.dll / dxgi.dll.
Prints candidate globals + first vtable slots so we can identify device/context/
swapchain/depth-stencil-view by vtable identity."""
import ctypes, struct, sys
import rig_probe as r

k32 = ctypes.windll.kernel32
PSAPI = ctypes.windll.kernel32


def enum_modules(pid):
    # Toolhelp32 snapshot with module list
    TH32CS_SNAPMODULE = 0x8
    TH32CS_SNAPMODULE32 = 0x10
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid)
    mods = []

    class ME32(ctypes.Structure):
        _fields_ = [("dwSize", ctypes.c_ulong), ("th32ModuleID", ctypes.c_ulong),
                    ("th32ProcessID", ctypes.c_ulong), ("GlblcntUsage", ctypes.c_ulong),
                    ("ProccntUsage", ctypes.c_ulong), ("modBaseAddr", ctypes.c_void_p),
                    ("modBaseSize", ctypes.c_ulong), ("hModule", ctypes.c_void_p),
                    ("szModule", ctypes.c_char * 256), ("szExePath", ctypes.c_char * 260)]

    me = ME32(); me.dwSize = ctypes.sizeof(ME32)
    ok = k32.Module32First(snap, ctypes.byref(me))
    while ok:
        mods.append((me.szModule.decode(errors="replace"), me.modBaseAddr, me.modBaseSize))
        m2 = ME32(); m2.dwSize = ctypes.sizeof(ME32)
        ok = k32.Module32Next(snap, ctypes.byref(m2))
        if ok:
            me = m2
    k32.CloseHandle(snap)
    return mods


def read(proc, addr, n):
    buf = ctypes.create_string_buffer(n)
    got = ctypes.c_size_t()
    ok = k32.ReadProcessMemory(proc.h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got))
    return buf.raw[:got.value] if ok else None


def main():
    proc = r.Proc(r.find_pid())
    mods = enum_modules(proc.pid)
    for name, ba, bs in mods:
        print("mod %-28s %#x + %#x" % (name, ba, bs))
    want = {n: (ba, bs) for n, ba, bs in mods if n.lower() in ("d3d11.dll", "dxgi.dll", "d3d12core.dll", "d3d12.dll")}
    game = [(ba, bs) for n, ba, bs in mods if n.lower() == "pathofexilesteam.exe"][0]
    gbase, gsize = game
    # scan writable image ranges: .data/.bss live inside the image; scan whole image for pointer values
    blobs = []
    for tag, (ba, bs) in want.items():
        blobs.append((tag, ba, ba + bs))
    hits = {}
    step = 8
    CH = 1 << 20
    for coff in range(0, gsize - 8, CH):
        b = read(proc, gbase + coff, min(CH, gsize - 8 - coff))
        if not b:
            continue
        nq = (len(b) - 7) // 8
        vals = struct.unpack("<%dQ" % nq, b[:nq * 8])
        for i, p in enumerate(vals):
            if p == 0:
                continue
            for tag, lo, hi in blobs:
                if lo <= p < hi:
                    hits.setdefault(tag, []).append((gbase + coff + i * 8, p))
                    break
    for tag, lst in hits.items():
        print("== %s: %d pointer hits" % (tag, len(lst)))
        for addr, p in lst[:24]:
            print("   %#x -> %#x" % (addr, p))
    # second pass: for hits that point INSIDE d3d11's .rdata (vtables), dump first 8 slots
    d3d = want.get("d3d11.dll")
    if d3d:
        dbase, dsize = d3d
        for tag, lst in hits.items():
            if tag != "d3d11.dll":
                continue
            vts = [(a, p) for a, p in lst if p < dbase + dsize and p >= dbase]
            print("== vtable candidates: %d" % len(vts))
            for a, p in vts[:10]:
                b = read(proc, p, 64)
                if not b:
                    continue
                slots = struct.unpack("<8Q", b)
                print("   vt %#x (global %#x): %s" % (p, a, " ".join("%#x" % s for s in slots)))


if __name__ == "__main__":
    main()