#!/usr/bin/env python
"""entity_diff.py — diff player-entity memory between idle and a held movement key.
Usage: python entity_diff.py [W|S|A|D] [hold_ms]
Read-only except the synthetic key hold (game must be foreground)."""
import ctypes, ctypes.wintypes as W, struct, sys, time, math
import rig_probe as r

k32 = ctypes.windll.kernel32
u = ctypes.windll.user32

SCAN = {"W": 0x11, "A": 0x1E, "S": 0x1F, "D": 0x20}

def read_big(proc, addr, n):
    buf = ctypes.create_string_buffer(n)
    got = ctypes.c_size_t()
    ok = k32.ReadProcessMemory(proc.h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got))
    if not ok: return None
    return buf.raw[:got.value]

def collect_ranges(proc):
    ranges = []
    def add(a, n, label):
        if a and n:
            ranges.append((a, n, label))
    ent = 0x5da88808000  # updated below by lookup
    # locate local player through the world entity list (FUN_14010F750 chain)
    base = r.module_base(proc.pid, "PathOfExileSteam.exe")
    wrapper = proc.read_u64(base + 0x45EF378)
    l2 = proc.read_u64(wrapper + 0x358) if wrapper else 0
    ent = 0
    if l2:
        a = proc.read_u64(l2 + 0x48); b = proc.read_u64(l2 + 0x50)
        if a and b and 0 < (b - a) <= 0x10000:
            ent = proc.read_u64(a)
    if ent:
        add(ent, 0x600, "ent")
        q188 = proc.read_u64(ent + 0x188)
        if q188:
            add(q188, 0x400, "q188")
            l4 = proc.read_u64(q188 + 8)
            if l4:
                add(l4, 0x400, "l4")
                col = proc.read_u64(l4 + 0x98)
                if col:
                    add(col, 0x600, "col")
        # direct heap pointers from the entity and the render component
        for obj, lab in ((ent, "ent"), (q188, "q188")):
            if not obj: continue
            for off in range(0, 0x600, 8):
                p = proc.read_u64(obj + off)
                if p and 0x5000000000 <= p < 0x7000000000:
                    add(p, 0x200, "%s+%03X" % (lab, off))
    return ent, ranges

def snapshot(proc, ranges):
    snap = {}
    for a, n, label in ranges:
        b = read_big(proc, a, n)
        snap[(a, n, label)] = b
    return snap

def diff(sa, sb, ent):
    print("changed 4-byte lanes (idle -> held):")
    count = 0
    for (a, n, label), ba in sa.items():
        bb = sb.get((a, n, label))
        if ba is None or bb is None:
            continue
        m = min(len(ba), len(bb))
        for off in range(0, m - 3, 4):
            ua = struct.unpack_from("<I", ba, off)[0]
            ub = struct.unpack_from("<I", bb, off)[0]
            if ua == ub:
                continue
            fa = struct.unpack_from("<f", ba, off)[0]
            fb = struct.unpack_from("<f", bb, off)[0]
            if abs(fa) < 1e5 and abs(fb) < 1e5 and (abs(fa) > 1e-9 or abs(fb) > 1e-9):
                print("  %-8s +0x%03X  f %12.5f -> %12.5f   u %08X -> %08X" % (label, off, fa, fb, ua & 0xffffffff, ub & 0xffffffff))
            else:
                print("  %-8s +0x%03X  u %08X -> %08X" % (label, off, ua & 0xffffffff, ub & 0xffffffff))
            count += 1
    print("changed_lanes=%d" % count)

def hold_key(vk, scan, hold_ms):
    u.keybd_event(vk, scan, 0, 0)
    time.sleep(hold_ms / 1000.0)
    return

def release_key(vk, scan):
    u.keybd_event(vk, scan, 0x0002, 0)

def main():
    key = sys.argv[1] if len(sys.argv) > 1 else "W"
    hold_ms = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    pid = r.find_pid(); proc = r.Proc(pid)
    try:
        ent, ranges = collect_ranges(proc)
        print("ent=0x%X ranges=%d key=%s hold=%dms" % (ent, len(ranges), key, hold_ms))
        if not ent:
            print("NO_PLAYER"); return
        idle = snapshot(proc, ranges)
        vk = {"W": 0x57, "A": 0x41, "S": 0x53, "D": 0x44}[key]
        scan = SCAN[key]
        # ensure foreground
        hwnd = u.FindWindowW(None, "Path of Exile 2")
        u.SetForegroundWindow(hwnd)
        time.sleep(0.15)
        hold_key(vk, scan, hold_ms)
        held = snapshot(proc, ranges)
        release_key(vk, scan)
        time.sleep(0.2)
        diff(idle, held, ent)
    finally:
        proc.close()

if __name__ == "__main__":
    main()
