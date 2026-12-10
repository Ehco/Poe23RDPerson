#!/usr/bin/env python
"""entity_diff2.py — recursively diff heap objects reachable from the local player entity
between idle and a held movement key. Short hold + opposite-key return."""
import ctypes, ctypes.wintypes as W, struct, sys, time
import rig_probe as r

u = ctypes.windll.user32
k32 = ctypes.windll.kernel32
SCAN = {"W": 0x11, "A": 0x1E, "S": 0x1F, "D": 0x20}
VK = {"W": 0x57, "A": 0x41, "S": 0x53, "D": 0x44}
OPP = {"W": "S", "S": "W", "A": "D", "D": "A"}

def read_big(proc, addr, n):
    buf = ctypes.create_string_buffer(n)
    got = ctypes.c_size_t()
    ok = k32.ReadProcessMemory(proc.h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got))
    return buf.raw[:got.value] if ok else None

def locate(proc):
    base = r.module_base(proc.pid, "PathOfExileSteam.exe")
    wrapper = proc.read_u64(base + 0x45EF378)
    l2 = proc.read_u64(wrapper + 0x358) if wrapper else 0
    if l2:
        a = proc.read_u64(l2 + 0x48); b = proc.read_u64(l2 + 0x50)
        if a and b and 0 < (b - a) <= 0x10000:
            ent = proc.read_u64(a)
            q = proc.read_u64(ent + 0x188); l = proc.read_u64(q + 8) if q else 0
            col = proc.read_u64(l + 0x98) if l else 0
            return ent, col
    return 0, 0

def gather(proc, root, max_depth=2, max_obj=120, span=0x400):
    objs = []
    seen = set()
    frontier = [(root, 0, "root")]
    while frontier and len(objs) < max_obj:
        addr, depth, label = frontier.pop(0)
        if addr in seen or not addr: continue
        seen.add(addr)
        objs.append((addr, label, span))
        if depth >= max_depth: continue
        b = read_big(proc, addr, span)
        if not b: continue
        for off in range(0, len(b) - 7, 8):
            p = struct.unpack_from("<Q", b, off)[0]
            if 0x1000000000 <= p < 0x800000000000 and p not in seen:
                frontier.append((p, depth + 1, "%s+%03X" % (label, off)))
    return objs

def snap(proc, objs):
    return [(a, label, span, read_big(proc, a, span)) for a, label, span in objs]

def diff(sa, sb):
    changed = 0
    for (a, label, span, ba), (a2, l2, s2, bb) in zip(sa, sb):
        if ba is None or bb is None: continue
        m = min(len(ba), len(bb))
        for off in range(0, m - 3, 4):
            ua = struct.unpack_from("<I", ba, off)[0]; ub = struct.unpack_from("<I", bb, off)[0]
            if ua == ub: continue
            fa = struct.unpack_from("<f", ba, off)[0]; fb = struct.unpack_from("<f", bb, off)[0]
            if (abs(fa) < 1e6 and abs(fb) < 1e6) and (abs(fa) > 1e-8 or abs(fb) > 1e-8):
                print("  %-18s +0x%03X  f %12.4f -> %12.4f" % (label, off, fa, fb))
            else:
                print("  %-18s +0x%03X  u %08X -> %08X" % (label, off, ua & 0xffffffff, ub & 0xffffffff))
            changed += 1
    print("changed_lanes=%d objects=%d" % (changed, len(sa)))

def main():
    key = sys.argv[1] if len(sys.argv) > 1 else "W"
    hold_ms = int(sys.argv[2]) if len(sys.argv) > 2 else 250
    pid = r.find_pid(); proc = r.Proc(pid)
    try:
        ent, col = locate(proc)
        print("ent=0x%X col=0x%X key=%s" % (ent, col, key))
        if not ent: return
        objs = gather(proc, ent)
        print("objects", len(objs))
        hwnd = u.FindWindowW(None, "Path of Exile 2"); u.SetForegroundWindow(hwnd); time.sleep(0.15)
        idle = snap(proc, objs)
        vk = {"W": 0x57, "A": 0x41, "S": 0x53, "D": 0x44}[key]; scan = SCAN[key]
        u.keybd_event(vk, scan, 0, 0); time.sleep(hold_ms / 1000.0)
        held = snap(proc, objs)
        u.keybd_event(vk, scan, 0x0002, 0); time.sleep(0.2)
        diff(idle, held)
        # return
        o = OPP[key]
        u.keybd_event(VK[o], SCAN[o], 0, 0); time.sleep(hold_ms / 1000.0)
        u.keybd_event(VK[o], SCAN[o], 0x0002, 0); time.sleep(0.2)
    finally:
        proc.close()

if __name__ == "__main__":
    main()
