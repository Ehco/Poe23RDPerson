#!/usr/bin/env python
"""moveprobe.py — sample the player's movement-controller block while each movement key is held.
Short holds (<0.3 s) with opposite-key return, per the host's controlled-area rule."""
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
            q188 = proc.read_u64(ent + 0x188)
            l4 = proc.read_u64(q188 + 8)
            col = proc.read_u64(l4 + 0x98)
            return ent, col
    return 0, 0

def show(proc, col, label):
    b = read_big(proc, col + 0x260, 0x120)
    print("--- %s" % label)
    if not b:
        print("  unreadable"); return
    for off in range(0, len(b), 16):
        fl = struct.unpack_from("<4f", b, off)
        i4 = struct.unpack_from("<4I", b, off)
        print("  col+0x%03X  %12.5f %12.5f %12.5f %12.5f  | %08X %08X %08X %08X" % (0x260 + off, fl[0], fl[1], fl[2], fl[3], *i4))

def posnow(proc, col):
    b = read_big(proc, col + 0x490, 8)
    return struct.unpack("<2f", b) if b else None

def hold(vk, scan, secs):
    u.keybd_event(vk, scan, 0, 0)
    time.sleep(secs)

def release(vk, scan):
    u.keybd_event(vk, scan, 0x0002, 0)

def main():
    hold_ms = int(sys.argv[1]) if len(sys.argv) > 1 else 250
    pid = r.find_pid(); proc = r.Proc(pid)
    try:
        ent, col = locate(proc)
        print("ent=0x%X col=0x%X" % (ent, col))
        if not col: return
        hwnd = u.FindWindowW(None, "Path of Exile 2")
        u.SetForegroundWindow(hwnd); time.sleep(0.15)
        show(proc, col, "idle")
        for key in ("W", "A", "S", "D"):
            p0 = posnow(proc, col)
            hold(VK[key], SCAN[key], hold_ms / 1000.0)
            show(proc, col, key + " held")
            release(VK[key], SCAN[key])
            time.sleep(0.25)
            p1 = posnow(proc, col)
            print("  %s pos %s -> %s  d=(%.1f,%.1f)" % (key, p0, p1, (p1[0]-p0[0]) if p0 and p1 else 0, (p1[1]-p0[1]) if p0 and p1 else 0))
            # return with opposite key (short)
            o = OPP[key]
            hold(VK[o], SCAN[o], hold_ms / 1000.0)
            release(VK[o], SCAN[o])
            time.sleep(0.25)
    finally:
        proc.close()

if __name__ == "__main__":
    main()
