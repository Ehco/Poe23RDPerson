#!/usr/bin/env python
"""entityprobe.py — iterate the world entity list around the player and look for
per-entity collision radius fields (candidate offsets) to feed a runtime-side
spring-arm sphere ray. Read-only."""
import ctypes, struct, sys
import rig_probe as r

k32 = ctypes.windll.kernel32

def read_big(proc, addr, n):
    buf = ctypes.create_string_buffer(n)
    got = ctypes.c_size_t()
    ok = k32.ReadProcessMemory(proc.h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got))
    return buf.raw[:got.value] if ok else None

def main():
    proc = r.Proc(r.find_pid())
    base = r.module_base(proc.pid, "PathOfExileSteam.exe")
    wrapper = proc.read_u64(base + 0x45EF378)
    l2 = proc.read_u64(wrapper + 0x358) if wrapper else 0
    a = proc.read_u64(l2 + 0x48); b = proc.read_u64(l2 + 0x50)
    n = (b - a) // 8
    print("list entries: %d" % n)
    ents = []
    for i in range(n):
        ent = proc.read_u64(a + i * 8)
        if not ent:
            continue
        q = proc.read_u64(ent + 0x188)
        if not q:
            ents.append((ent, 0, None, None)); continue
        l4 = proc.read_u64(q + 8)
        col = proc.read_u64(l4 + 0x98) if l4 else 0
        if not col:
            ents.append((ent, col, None, None)); continue
        b = read_big(proc, col + 0x490, 8)
        b2 = read_big(proc, col + 0x498, 4)
        if not b or len(b) < 8:
            ents.append((ent, col, None, None)); continue
        x, y = struct.unpack("<2f", b)
        z = struct.unpack("<f", b2)[0] if b2 and len(b2) >= 4 else 0.0
        ents.append((ent, col, (x, y, z), i))
    # player = first entity (known chain)
    p = ents[0] if ents else None
    if p and p[2]:
        px, py, pz = p[2]
        print("player pos: %.2f %.2f %.2f" % (px, py, pz))
        rows = []
        for ent, col, pos, i in ents[1:]:
            if not pos:
                continue
            dx, dy = pos[0] - px, pos[1] - py
            d = (dx * dx + dy * dy) ** 0.5
            if d < 3000.0:
                rows.append((d, ent, col, pos, i))
        rows.sort()
        print("entities within 3000 units: %d" % len(rows))
        for d, ent, col, pos, i in rows[:24]:
            print("  i=%3d d=%8.1f pos=(%9.2f,%9.2f,%9.2f) col=%#x" % (i, d, pos[0], pos[1], pos[2], col))
        # candidate radius fields: dump floats around the pos block for 3 near entities + player
        samples = [("PLAYER", p[0], p[1], p[2], 0)]
        for j, (d_, e_, co_, po_, ii_) in enumerate(rows[:3]):
            samples.append(("E%d" % j, e_, co_, po_, ii_))
        for label, ent, col, pos, i in samples:
            b = read_big(proc, col + 0x440, 0x80)
            print("--- %s col+0x440..0x4C0" % label)
            if not b:
                print("  unreadable"); continue
            for off in range(0, len(b), 16):
                fl = struct.unpack_from("<4f", b, off)
                print("  +0x%03X %12.3f %12.3f %12.3f %12.3f" % (0x440 + off, *fl))
    else:
        print("no player pos")

if __name__ == "__main__":
    main()