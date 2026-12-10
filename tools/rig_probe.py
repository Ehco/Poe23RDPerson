#!/usr/bin/env python
"""Poe2Tpc rig probe: read/write the discovered camera object via the runtime's
Poe2TpcDbgCam export. Read-only discovery; writes only when asked (off=val pairs).

Usage:
  python rig_probe.py dump
  python rig_probe.py dumpobj <hexaddr>
  python rig_probe.py write <off=val[,off=val...]> [--ms N] [--seconds S]
  python rig_probe.py hold <off=val[,off=val...]> [--ms N] [--seconds S]
  python rig_probe.py fields            # compact table of the candidate rig fields
  python rig_probe.py scan              # scan for camera objects (no runtime needed)
"""
import ctypes, ctypes.wintypes as W, struct, sys, time, argparse

k32 = ctypes.windll.kernel32
k32.OpenProcess.restype = ctypes.c_void_p
k32.OpenProcess.argtypes = [W.DWORD, W.BOOL, W.DWORD]
k32.ReadProcessMemory.restype = W.BOOL
k32.ReadProcessMemory.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
k32.WriteProcessMemory.restype = W.BOOL
k32.WriteProcessMemory.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
k32.VirtualAllocEx.restype = ctypes.c_void_p
k32.VirtualAllocEx.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, W.DWORD, W.DWORD]
k32.CreateRemoteThread.restype = ctypes.c_void_p
k32.CreateRemoteThread.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p, W.DWORD, ctypes.POINTER(W.DWORD)]
k32.WaitForSingleObject.argtypes = [ctypes.c_void_p, W.DWORD]
k32.WaitForSingleObject.restype = W.DWORD
k32.CloseHandle.restype = W.BOOL

GAME = "PathOfExileSteam.exe"

class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p),
                ("AllocationProtect", W.DWORD), ("RegionSize", ctypes.c_size_t),
                ("State", W.DWORD), ("Protect", W.DWORD), ("Type", W.DWORD)]

class ME32(ctypes.Structure):
    _fields_ = [("dwSize", W.DWORD), ("th32ModuleID", W.DWORD), ("th32ProcessID", W.DWORD),
                ("GlblcntUsage", W.DWORD), ("ProccntUsage", W.DWORD),
                ("modBaseAddr", ctypes.c_void_p), ("modBaseSize", W.DWORD),
                ("hModule", W.HMODULE), ("szModule", ctypes.c_char * 256),
                ("szExePath", ctypes.c_char * 260)]

def find_pid(name=GAME):
    snap = k32.CreateToolhelp32Snapshot(0x2 | 0x8, 0)  # TH32CS_SNAPPROCESS|SNAPTHREAD not needed; process list
    class PE32(ctypes.Structure):
        _fields_ = [("dwSize", W.DWORD), ("cntUsage", W.DWORD), ("th32ProcessID", W.DWORD),
                    ("th32DefaultHeapID", ctypes.c_void_p), ("th32ModuleID", W.DWORD),
                    ("cntThreads", W.DWORD), ("th32ParentProcessID", W.DWORD),
                    ("pcPriClassBase", ctypes.c_long), ("dwFlags", W.DWORD),
                    ("szExeFile", ctypes.c_char * 260)]
    pe = PE32(); pe.dwSize = ctypes.sizeof(PE32)
    k32.Process32First(snap, ctypes.byref(pe))
    pid = None
    while True:
        if pe.szExeFile.decode(errors="ignore").lower() == name.lower():
            pid = pe.th32ProcessID; break
        if not k32.Process32Next(snap, ctypes.byref(pe)):
            break
    k32.CloseHandle(snap)
    return pid

def module_base(pid, substr):
    snap = k32.CreateToolhelp32Snapshot(0x8 | 0x10, pid)
    me = ME32(); me.dwSize = ctypes.sizeof(ME32)
    best = 0
    best_ver = -1
    fallback = 0
    if k32.Module32First(snap, ctypes.byref(me)):
        while True:
            nm = me.szModule.decode(errors="ignore")
            if substr.lower() in nm.lower():
                if fallback == 0:
                    fallback = me.modBaseAddr
                import re
                m = re.search(r"_v(\d+)\.dll$", nm, re.IGNORECASE)
                ver = int(m.group(1)) if m else 0
                if ver >= best_ver:
                    best_ver = ver
                    best = me.modBaseAddr
            if not k32.Module32Next(snap, ctypes.byref(me)):
                break
    k32.CloseHandle(snap)
    return best or fallback

class Proc:
    def __init__(self, pid):
        self.pid = pid
        self.h = k32.OpenProcess(0x1F0FFF, False, pid)
        if not self.h:
            raise RuntimeError("OpenProcess failed")
        self._buf = ctypes.create_string_buffer(0x10000)
    def read(self, addr, n):
        got = ctypes.c_size_t()
        ok = k32.ReadProcessMemory(self.h, ctypes.c_void_p(addr), self._buf, n, ctypes.byref(got))
        if not ok or got.value < n:
            return None
        return self._buf.raw[:n]
    def read_f32(self, addr):
        b = self.read(addr, 4)
        return struct.unpack("<f", b)[0] if b else None
    def read_f32s(self, addr, n):
        b = self.read(addr, 4 * n)
        return list(struct.unpack("<" + "f" * n, b)) if b else None
    def read_u32(self, addr):
        b = self.read(addr, 4)
        return struct.unpack("<I", b)[0] if b else None
    def read_u64(self, addr):
        b = self.read(addr, 8)
        return struct.unpack("<Q", b)[0] if b else None
    def write_f32(self, addr, val):
        data = struct.pack("<f", val)
        got = ctypes.c_size_t()
        return k32.WriteProcessMemory(self.h, ctypes.c_void_p(addr), data, 4, ctypes.byref(got))
    def write_f32s(self, addr, vals):
        data = struct.pack("<" + "f" * len(vals), *vals)
        got = ctypes.c_size_t()
        return k32.WriteProcessMemory(self.h, ctypes.c_void_p(addr), data, len(data), ctypes.byref(got))
    def call_export(self, fn_addr, out_size=512):
        mem = k32.VirtualAllocEx(self.h, None, out_size, 0x3000, 0x40)
        if not mem:
            return None
        tid = W.DWORD(0)
        th = k32.CreateRemoteThread(self.h, None, 0, ctypes.c_void_p(fn_addr), ctypes.c_void_p(mem), 0, ctypes.byref(tid))
        if not th:
            return None
        k32.WaitForSingleObject(th, 3000)
        k32.CloseHandle(th)
        b = self.read(mem, out_size)
        k32.VirtualFreeEx = getattr(k32, "VirtualFreeEx", None)
        return b
    def close(self):
        k32.CloseHandle(self.h)

def export_dir(proc, base):
    dos = proc.read(base, 0x40)
    if not dos: return None
    e_lfanew = struct.unpack_from("<I", dos, 0x3C)[0]
    nt = proc.read(base + e_lfanew, 264)
    if not nt: return None
    dd = 24 + 0x70
    exp_rva = struct.unpack_from("<I", nt, dd)[0]
    if exp_rva == 0: return None
    exp = proc.read(base + exp_rva, 40)
    if not exp: return None
    n_names = struct.unpack_from("<I", exp, 0x18)[0]
    names_rva = struct.unpack_from("<I", exp, 0x20)[0]
    ords_rva = struct.unpack_from("<I", exp, 0x24)[0]
    funcs_rva = struct.unpack_from("<I", exp, 0x1C)[0]
    out = {}
    for i in range(min(n_names, 512)):
        nr = proc.read(base + names_rva + i * 4, 4)
        if not nr: break
        name_rva = struct.unpack_from("<I", nr)[0]
        nb = proc.read(base + name_rva, 128)
        if not nb: continue
        nm = nb.split(b"\x00", 1)[0].decode(errors="ignore")
        orr = proc.read(base + ords_rva + i * 2, 2)
        if not orr: continue
        ord_ = struct.unpack_from("<H", orr)[0]
        fr = proc.read(base + funcs_rva + ord_ * 4, 4)
        if not fr: continue
        out[nm] = base + struct.unpack_from("<I", fr)[0]
    return out

def get_camera(proc):
    base = module_base(proc.pid, "poe2tpc_runtime")
    if not base:
        raise RuntimeError("runtime module not found")
    exp = export_dir(proc, base)
    fn = (exp or {}).get("Poe2TpcDbgCam")
    if not fn:
        raise RuntimeError("Poe2TpcDbgCam export not found")
    b = proc.call_export(fn)
    if not b:
        raise RuntimeError("remote export call failed")
    cam = struct.unpack_from("<Q", b, 0)[0]
    marker = struct.unpack_from("<Q", b, 8)[0]
    region = struct.unpack_from("<Q", b, 16)[0]
    tp = struct.unpack_from("<Q", b, 24)[0]
    if len(b) >= 148:
        fd = struct.unpack_from("<I", b, 136)[0]
        fy = struct.unpack_from("<I", b, 140)[0]
        fp = struct.unpack_from("<I", b, 144)[0]
    else:
        fd = fy = fp = 0
    return cam, marker, region, tp, (fd, fy, fp)

FIELDS = [
    (0x38, "dist(layout)"), (0x3C, "yaw(layout)"), (0x40, "pitch(layout)"),
    (0x44, "target_x"), (0x48, "target_y"), (0x4C, "target_z"),
    (0x208, "axis_x"), (0x20C, "axis_y"), (0x210, "axis_z"),
    (0x230, "pos_x"), (0x234, "pos_y"), (0x238, "pos_z"),
    (0x240, "eye_x"), (0x244, "eye_y"), (0x248, "eye_z"),
    (0x254, "dist_out"), (0x260, "dist_in"), (0x264, "raw_dist"),
    (0x268, "orbit_drive"), (0x26C, "zoom_mult"), (0x270, "screen_w"), (0x274, "screen_h"),
    (0x280, "arm_ptr"), (0x3A8, "rigA_x"), (0x3AC, "rigA_y"), (0x3B0, "rigA_z"),
    (0x3B4, "rigB_x"), (0x3B8, "rigB_y"), (0x3BC, "rigB_z"),
    (0x3C0, "pack0"), (0x3C4, "pack1"), (0x3C8, "pack2"), (0x3CC, "pack3"),
    (0x3D8, "out_x"), (0x3DC, "out_y"), (0x3E0, "out_z"), (0x3E4, "out_w"),
]

GAMESTATE_RVA = 0x45EF380

def game_camera(proc):
    """Static chain (immo-poe schema): GameState global -> ... -> WorldData+0xA0.
    cam_obj.py's wd+0x98 is 8 bytes before the installer camera object on this build;
    friend field offsets align at wd+0xA0 (verified against -1000 rig defaults)."""
    base = module_base(proc.pid, "PathOfExileSteam.exe")
    if not base:
        return 0
    gs = proc.read_u64(base + GAMESTATE_RVA)
    if not gs:
        return 0
    csl = proc.read_u64(gs + 0x18)
    if not csl:
        return 0
    igs = proc.read_u64(csl - 0x10)
    if not igs:
        return 0
    wd = proc.read_u64(igs + 0x368)
    if not wd:
        return 0
    return wd + 0xA0

def hexrow(proc, base, off, n=16):
    b = proc.read(base + off, n)
    if not b: return "  unreadable"
    floats = struct.unpack("<" + "f" * (n // 4), b)
    return "  ".join(f"{v:12.5f}" for v in floats)

def dump_cam(proc, cam, label=""):
    print(f"{label} cam=0x{cam:X}")
    print(" layout 0x38 fields:")
    for off, nm in FIELDS[:6]:
        v = proc.read_f32(cam + off)
        print(f"   +0x{off:03X} {nm:12s} = {v if v is not None else '?'}")
    print(" view 0x200 rows:")
    for i in range(4):
        b = proc.read(cam + 0x200 + i * 16, 16)
        if b:
            print(f"   row{i}: " + "  ".join(f"{v:12.5f}" for v in struct.unpack("<4f", b)))
        else:
            print(f"   row{i}: unreadable")
    print(" basis 0x2A8 rows:")
    for i in range(4):
        b = proc.read(cam + 0x2A8 + i * 16, 16)
        if b:
            print(f"   row{i}: " + "  ".join(f"{v:12.5f}" for v in struct.unpack("<4f", b)))
        else:
            print(f"   row{i}: unreadable")
    print(" eye/pos blocks:")
    for off in (0x1C0, 0x230, 0x240, 0x368):
        b = proc.read(cam + off, 12)
        if b:
            print(f"   +0x{off:03X}: " + "  ".join(f"{v:12.4f}" for v in struct.unpack("<3f", b)))
        else:
            print(f"   +0x{off:03X}: unreadable")
    print(" scalar fields:")
    for off, nm in FIELDS[6:]:
        v = proc.read_f32(cam + off)
        iv = proc.read_u32(cam + off)
        print(f"   +0x{off:03X} {nm:12s} f={v if v is not None else '?':>12}  u={iv}")

def get_runtime_stats(proc):
    base = module_base(proc.pid, "poe2tpc_runtime")
    exp = export_dir(proc, base)
    fn = (exp or {}).get("Poe2TpcDbgCam")
    if not fn:
        return None
    b = proc.call_export(fn)
    if not b:
        return None
    return struct.unpack_from("<44Q", b, 0)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["dump", "dumpobj", "fields", "write", "hold", "scan", "status"])
    ap.add_argument("args", nargs="*")
    ap.add_argument("--ms", type=int, default=50)
    ap.add_argument("--seconds", type=float, default=5.0)
    a = ap.parse_args()
    pid = find_pid()
    if not pid:
        print("NOGAME"); return
    proc = Proc(pid)
    try:
        chain_cam = game_camera(proc)
        if a.mode == "status":
            stats = get_runtime_stats(proc)
            if stats is None:
                print("no runtime export")
            else:
                st = stats
                arm_bits = st[32] & 0xFFFFFFFF
                blk = (st[32] >> 32) & 1
                dep = struct.unpack_from("<f", struct.pack("<I", st[33] & 0xFFFFFFFF))[0]
                arm = struct.unpack_from("<f", struct.pack("<I", arm_bits))[0]
                q = st[34]
                f = st[35] & 0xFFFFFFFF
                rd = (st[35] >> 32) & 1
                print("cam=0x%X marker=0x%X region=0x%X tp=%d fault=%d ticks=%d tgedge=%d fg=%d txn=%d trans=%d pd=%d pdc=%d regions=%d hits=%d gaveup=%d rearm=%d cur=%d fd=%d fy=%d fp=%d steps=%d applied=%d restored=%d abandoned=%d rejected=%d ttxn=%d atxn=%d inst=%d site=%d rig_yaw=%d rig_elev=%d rig_writes=%d arm=%.1f blk=%d dep=%.1f q=%d f=%d rd=%d objs=%d ph=%d"
                      % (st[:32] + (arm, blk, dep, q, f, rd, st[36] & 0xFFFFFFFF, (st[36] >> 32) & 0xFFFFFFFF)))
                if len(st) > 40:
                    kick_v = struct.unpack_from("<f", struct.pack("<I", st[37] & 0xFFFFFFFF))[0]
                    kick_b = struct.unpack_from("<f", struct.pack("<I", st[38] & 0xFFFFFFFF))[0]
                    zoom = struct.unpack_from("<f", struct.pack("<I", st[39] & 0xFFFFFFFF))[0]
                    zoom_ok = st[39] & 1
                    dt = struct.unpack_from("<f", struct.pack("<I", st[40] & 0xFFFFFFFF))[0]
                    kick_on = (st[40] >> 32) & 1
                    print("kick_v=%.2f kick=%.1f zoom=%.3f zoom_ok=%d dt=%.3f kick_on=%d"
                          % (kick_v, kick_b, zoom, zoom_ok, dt, kick_on))
                if len(st) > 41:
                    pr = struct.unpack_from("<f", struct.pack("<I", st[41] & 0xFFFFFFFF))[0]
                    look_up = (st[41] >> 32) & 1
                    print("pitch_rise=%.1f look_up=%d" % (pr, look_up))
                if len(st) > 43:
                    upx = struct.unpack_from("<f", struct.pack("<I", st[42] & 0xFFFFFFFF))[0]
                    upy = struct.unpack_from("<f", struct.pack("<I", (st[42] >> 32) & 0xFFFFFFFF))[0]
                    upz = struct.unpack_from("<f", struct.pack("<I", st[43] & 0xFFFFFFFF))[0]
                    rfix = (st[43] >> 32) & 1
                    print("engine_up=(%.3f,%.3f,%.3f) roll_fix=%d" % (upx, upy, upz, rfix))
                print("chain_cam=0x%X" % chain_cam)
        elif a.mode == "dump":
            cam, marker, region, tp, fd = get_camera(proc)
            print(f"pid={pid} marker=0x{marker:X} tp={tp} region=0x{region:X} fd/fy/fp={fd} chain_cam=0x{chain_cam:X}")
            use = chain_cam or cam
            if chain_cam and cam and chain_cam != cam:
                print(f"note: discovery cam=0x{cam:X} differs from chain cam=0x{chain_cam:X}")
            if use:
                dump_cam(proc, use)
            else:
                print("cam=0 (discovery not validated and chain unresolved)")
        elif a.mode == "dumpobj":
            cam = int(a.args[0], 16)
            dump_cam(proc, cam)
        elif a.mode == "fields":
            cam = chain_cam or get_camera(proc)[0]
            if not cam:
                print("cam=0"); return
            print(f"cam=0x{cam:X}")
            for off, nm in FIELDS:
                v = proc.read_f32(cam + off)
                if nm in ("screen_w", "screen_h"):
                    print(f"+0x{off:03X} {nm:10s} {proc.read_u32(cam+off)}")
                else:
                    print(f"+0x{off:03X} {nm:10s} {v:.6f}" if v is not None else f"+0x{off:03X} {nm}: ?")
        elif a.mode in ("write", "hold"):
            pairs = []
            for s in a.args:
                for kv in s.split(","):
                    k, v = kv.split("=")
                    pairs.append((int(k, 16), float(v)))
            cam = chain_cam or get_camera(proc)[0]
            if not cam:
                print("cam=0"); return
            print(f"cam=0x{cam:X} writes={pairs} ms={a.ms} seconds={a.seconds}")
            end = time.time() + a.seconds
            while time.time() < end:
                for off, val in pairs:
                    proc.write_f32(cam + off, val)
                time.sleep(a.ms / 1000.0)
            print("done")
        elif a.mode == "scan":
            scan_for_cameras(proc)
    finally:
        proc.close()

def scan_for_cameras(proc):
    """Find candidate camera objects: int pair 3440/1440 at +0x270/+0x274 and
    plausible floats at 0x3C0/0x3CC and 0x264 in a sane range. Read-only."""
    mbi = MBI(); addr = 0x10000; h = proc.h
    regions = []
    while addr < 0x7FFFFFFF0000:
        if k32.VirtualQueryEx(h, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(mbi)) == 0:
            break
        b = mbi.BaseAddress or addr
        if mbi.State == 0x1000 and (mbi.Protect & 0xFF) in (0x04, 0x08) and mbi.RegionSize < 0x2000000:
            regions.append((b, mbi.RegionSize))
        addr = b + (mbi.RegionSize or 0x1000)
    print(f"regions={len(regions)}")
    hits = []
    for b, sz in regions:
        # chunked read; only scan ending bytes so offsets fit
        data = proc.read(b, min(sz, 0x1000000))
        if not data:
            continue
        step = 0x100
        for off in range(0, len(data) - 0x400, step):
            try:
                sw = struct.unpack_from("<I", data, off + 0x270)[0]
                sh = struct.unpack_from("<I", data, off + 0x274)[0]
                if sw in (3440, 2560, 1920) and sh in (1440, 1080, 1440):
                    p0 = struct.unpack_from("<f", data, off + 0x3C0)[0]
                    p3 = struct.unpack_from("<f", data, off + 0x3CC)[0]
                    d = struct.unpack_from("<f", data, off + 0x264)[0]
                    if 0.4 < abs(p0) < 0.7 and abs(p3 - 1.0) < 0.01 and 1000 < abs(d) < 100000:
                        hits.append((b + off, sw, sh, p0, d))
            except Exception:
                pass
        if len(hits) > 200:
            break
    print(f"hits={len(hits)}")
    for h_ in hits[:40]:
        print(f"0x{h_[0]:X} screen={h_[1]}x{h_[2]} pack0={h_[3]:.4f} raw_dist={h_[4]:.1f}")

if __name__ == "__main__":
    main()
