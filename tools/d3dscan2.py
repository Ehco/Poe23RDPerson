#!/usr/bin/env python
"""d3dscan2.py — heap-scan for D3D11/DXGI vtable pointers, group objects by vtable,
count vtable slots (rdata adjacency), so the runtime can identify device /
device-context / swapchain / depth-stencil-view objects in-process."""
import ctypes, struct, sys
import numpy as np
import rig_probe as r

k32 = ctypes.windll.kernel32


def enum_modules(pid):
    snap = k32.CreateToolhelp32Snapshot(0x8 | 0x10, pid)

    class ME32(ctypes.Structure):
        _fields_ = [("dwSize", ctypes.c_ulong), ("th32ModuleID", ctypes.c_ulong),
                    ("th32ProcessID", ctypes.c_ulong), ("GlblcntUsage", ctypes.c_ulong),
                    ("ProccntUsage", ctypes.c_ulong), ("modBaseAddr", ctypes.c_void_p),
                    ("modBaseSize", ctypes.c_ulong), ("hModule", ctypes.c_void_p),
                    ("szModule", ctypes.c_char * 256), ("szExePath", ctypes.c_char * 260)]

    mods = []
    me = ME32(); me.dwSize = ctypes.sizeof(ME32)
    ok = k32.Module32First(snap, ctypes.byref(me))
    while ok:
        mods.append((me.szModule.decode(errors="replace"), me.modBaseAddr or 0, me.modBaseSize))
        m2 = ME32(); m2.dwSize = ctypes.sizeof(ME32)
        ok = k32.Module32Next(snap, ctypes.byref(m2))
        if ok:
            me = m2
    k32.CloseHandle(snap)
    return mods


def regions(proc):
    class MR(ctypes.Structure):
        _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p),
                    ("AllocationProtect", ctypes.c_ulong), ("PartitionId", ctypes.c_ushort),
                    ("RegionSize", ctypes.c_size_t), ("State", ctypes.c_ulong),
                    ("Protect", ctypes.c_ulong), ("Type", ctypes.c_ulong)]
    out = []
    addr = 0
    while True:
        mbi = MR()
        if not k32.VirtualQueryEx(proc.h, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(MR)):
            break
        if mbi.State == 0x1000 and mbi.Type == 0x20000 and (mbi.Protect & 0x3F) in (0x04, 0x08, 0x40, 0x02, 0x06, 0x08, 0x40, 0x04 | 0x08, 0x40 | 0x08, 0x02 | 0x04):
            out.append((mbi.BaseAddress or 0, mbi.RegionSize))
        addr = (mbi.BaseAddress or 0) + mbi.RegionSize
        if addr == 0 or addr > 0x7FFFFFFFFFFF:
            break
    return out


def main():
    proc = r.Proc(r.find_pid())
    mods = enum_modules(proc.pid)
    targets = {}
    for name, ba, bs in mods:
        if name.lower() in ("d3d11.dll", "dxgi.dll"):
            targets[name.lower()] = (ba, ba + bs)
    for t, (lo, hi) in targets.items():
        print("target %s %#x..%#x" % (t, lo, hi))
    vt_hits = {}  # vtable addr -> list of object addrs
    CH = 1 << 22
    for ra, rs in regions(proc):
        off = 0
        while off < rs:
            n = min(CH, rs - off)
            buf = ctypes.create_string_buffer(n)
            g = ctypes.c_size_t()
            if not k32.ReadProcessMemory(proc.h, ctypes.c_void_p(ra + off), buf, n, ctypes.byref(g)):
                break
            nv = g.value // 8
            if nv:
                vals = np.frombuffer(buf.raw[:nv * 8], dtype="<u8")
                for lo_t, hi_t in targets.values():
                    m = (vals >= lo_t) & (vals < hi_t)
                    for idx in np.nonzero(m)[0]:
                        v = int(vals[idx])
                        vt_hits.setdefault(v, []).append(ra + off + idx * 8)
            off += n
    print("distinct vtable targets: %d" % len(vt_hits))
    # slot counts via rdata adjacency: sort vtable addrs per target module
    rows = []
    for vt, objs in vt_hits.items():
        rows.append((vt, len(objs), objs[:4]))
    rows.sort(key=lambda t: t[0])
    # count slots: walk pointers while they stay inside the same module range
    def slot_count(vt):
        for lo_t, hi_t in targets.values():
            n = 0
            cur = vt
            while True:
                buf = ctypes.create_string_buffer(8)
                g = ctypes.c_size_t()
                if not k32.ReadProcessMemory(proc.h, ctypes.c_void_p(cur), buf, 8, ctypes.byref(g)):
                    break
                p = struct.unpack("<Q", buf.raw)[0]
                if lo_t <= p < hi_t:
                    n += 1
                    cur += 8
                else:
                    break
                if n > 400:
                    break
            return n
        return -1
    for vt, cnt, objs in rows:
        print("  vt=%#x objects=%d first_obj=%#x" % (vt, cnt, objs[0]))
    import json
    out = []
    print("--- slot counts")
    for vt, cnt, objs in rows:
        n = slot_count(vt)
        print("  vt=%#x slots=%d obj=%#x" % (vt, n, objs[0]))
        out.append({"vt": int(vt), "slots": int(n), "obj": int(objs[0])})
    with open("d3d_objects.json", "w") as f:
        json.dump(out, f)


if __name__ == "__main__":
    main()