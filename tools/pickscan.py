#!/usr/bin/env python
"""pickscan.py — find where the engine stores the cursor/reticle world pick point.
The engine unprojects the cursor ray onto the scene every frame (click-to-move,
targeting). If a float triple near the player exists in heap memory, it is a
candidate pick-world storage we can read per tick for the spring-arm occlusion
test. Scans committed private RW memory for float triples within WIN of the
player position, along the camera->player segment."""
import ctypes, struct, sys
import numpy as np
import rig_probe as r

k32 = ctypes.windll.kernel32
WIN = 400.0


def regions(pid):
    class MR(ctypes.Structure):
        _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p),
                    ("AllocationProtect", ctypes.c_ulong), ("PartitionId", ctypes.c_ushort),
                    ("RegionSize", ctypes.c_size_t), ("State", ctypes.c_ulong),
                    ("Protect", ctypes.c_ulong), ("Type", ctypes.c_ulong)]
    mbi = MR()
    addr = 0
    out = []
    while True:
        mbi = MR()
        if not k32.VirtualQueryEx(proc.h, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(MR)):
            break
        if mbi.State == 0x1000 and mbi.Type == 0x20000 and mbi.Protect in (0x04, 0x08, 0x40, 0x02 | 0x04, 0x04 | 0x08, 0x40 | 0x08):
            out.append((mbi.BaseAddress, mbi.RegionSize))
        addr = (mbi.BaseAddress or 0) + mbi.RegionSize
        if addr == 0 or addr > 0x7FFFFFFFFFFF:
            break
    return out


def main():
    global proc
    proc = r.Proc(r.find_pid())
    base = r.module_base(proc.pid, "PathOfExileSteam.exe")
    # player position
    wrapper = proc.read_u64(base + 0x45EF378)
    l2 = proc.read_u64(wrapper + 0x358)
    a = proc.read_u64(l2 + 0x48)
    ent = proc.read_u64(a)
    q = proc.read_u64(ent + 0x188)
    l4 = proc.read_u64(q + 8)
    col = proc.read_u64(l4 + 0x98)
    b = ctypes.create_string_buffer(8); got = ctypes.c_size_t()
    k32.ReadProcessMemory(proc.h, ctypes.c_void_p(col + 0x490), b, 8, ctypes.byref(got))
    px, py = struct.unpack("<2f", b.raw[:8])
    # camera eye from the A triplet + follow
    gs = proc.read_u64(base + 0x45EF380)
    csl = proc.read_u64(gs + 0x18)
    igs = proc.read_u64(csl - 0x10)
    wd = proc.read_u64(igs + 0x368)
    cam = wd + 0xA0  # the camera object lives AT wd+0xA0 (inline), not behind a pointer
    print("cam=%#x" % (cam or 0))
    bb = ctypes.create_string_buffer(64); got = ctypes.c_size_t()
    k32.ReadProcessMemory(proc.h, ctypes.c_void_p(cam + 0x3A8), bb, 64, ctypes.byref(got))
    if got.value < 64:
        print("camera read short: %d" % got.value); sys.exit(1)
    f16 = struct.unpack("<16f", bb.raw[:64])
    ax, ay, az = f16[0], f16[1], f16[2]
    fx, fy, fz = f16[12], f16[13], f16[14]
    eye = (fx + ax, fy + ay, fz + az)
    print("player=(%.1f,%.1f) eye=(%.1f,%.1f,%.1f) follow=(%.1f,%.1f,%.1f)" % (px, py, *eye, fx, fy, fz))
    dx, dy, dz = px - eye[0], py - eye[1], 0.0 - eye[2]
    dl = (dx * dx + dy * dy + dz * dz) ** 0.5
    ux, uy, uz = dx / dl, dy / dl, dz / dl
    hits = []
    CH = 1 << 22
    for ra, rs in regions(proc.pid):
        if rs > (1 << 28):
            rs = 1 << 28
        off = 0
        while off < rs:
            n = min(CH, rs - off)
            buf = ctypes.create_string_buffer(n)
            g = ctypes.c_size_t()
            if not k32.ReadProcessMemory(proc.h, ctypes.c_void_p(ra + off), buf, n, ctypes.byref(g)):
                break
            nq = g.value // 4
            if nq <= 3:
                break
            vals = np.frombuffer(buf.raw[:nq * 4], dtype="<f4")
            cand = np.nonzero((vals > px - WIN) & (vals < px + WIN))[0]
            for i in cand:
                i = int(i)
                if i + 2 >= nq:
                    continue
                x, y, z = float(vals[i]), float(vals[i + 1]), float(vals[i + 2])
                if abs(y - py) < WIN and abs(z) < 900.0:
                    wx, wy, wz = x - eye[0], y - eye[1], z - eye[2]
                    t = (wx * ux + wy * uy + wz * uz) / dl
                    if 0.0 < t < 1.0:
                        perp = (wx * wx + wy * wy + wz * wz - t * t * dl * dl) ** 0.5
                        if perp < WIN:
                            hits.append((ra + off + i * 4, x, y, z, t, perp))
            off += n
    print("candidate triples: %d" % len(hits))
    for h in hits[:40]:
        print("   addr=%#x pos=(%9.2f,%9.2f,%9.2f) t=%.3f perp=%.1f" % h)


if __name__ == "__main__":
    main()