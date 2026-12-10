"""Passive motion recorder: samples camera/player state at ~5 ms while the user plays.
Writes CSV rows to logs/motion.csv. Read-only; no game input."""
import ctypes, struct, time, sys
import ctypes.wintypes as W

PID = int(sys.argv[1]) if len(sys.argv) > 1 else 0
SECONDS = float(sys.argv[2]) if len(sys.argv) > 2 else 180.0
OUT = sys.argv[3] if len(sys.argv) > 3 else r"C:\Users\Administrator\Hermes-Projects\active\poe2-third-person\logs\motion.csv"

k32 = ctypes.windll.kernel32
psapi = ctypes.windll.psapi
psapi.EnumProcessModulesEx.argtypes = [W.HANDLE, ctypes.POINTER(W.HMODULE), W.DWORD, ctypes.POINTER(W.DWORD), W.DWORD]
psapi.GetModuleFileNameExW.argtypes = [W.HANDLE, W.HMODULE, ctypes.POINTER(W.WCHAR), W.DWORD]
h = k32.OpenProcess(0x1F0FFF, False, PID)
assert h, "open failed"
mods = (W.HMODULE * 1024)(); needed = W.DWORD()
psapi.EnumProcessModulesEx(h, mods, ctypes.sizeof(mods), ctypes.byref(needed), 0x03)
exe = None
for i in range(needed.value // 8):
    name = ctypes.create_unicode_buffer(300)
    psapi.GetModuleFileNameExW(h, mods[i], name, 300)
    if name.value.lower().endswith("pathofexilesteam.exe"):
        exe = mods[i]
assert exe, "exe not found"

def rd(addr, n):
    buf = ctypes.create_string_buffer(n); got = ctypes.c_size_t()
    if not k32.ReadProcessMemory(h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got)):
        return None
    return buf.raw

def rd64(addr):
    b = rd(addr, 8)
    return struct.unpack('<Q', b)[0] if b else 0

def f32(addr):
    b = rd(addr, 4)
    return struct.unpack('<f', b)[0] if b else 0.0

gs = rd64(exe + 0x45EF380); csl = rd64(gs + 0x18); igs = rd64(csl - 0x10); wd = rd64(igs + 0x368)
cam = wd + 0xA0
wrapper = rd64(exe + 0x45EF378); l2 = rd64(wrapper + 0x358); a = rd64(l2 + 0x48)
ent = rd64(a); q = rd64(ent + 0x188); l4 = rd64(q + 8); col = rd64(l4 + 0x98)

fields = ["t", "plr_x", "plr_y", "plr_z", "vel_x", "vel_y",
          "A_x", "A_y", "A_z", "fol_x", "fol_y", "fol_z",
          "eye_x", "eye_y", "eye_z", "m12", "m13", "m14",
          "m0", "m1", "m2", "m4", "m5", "m6", "m8", "m9", "m10"]
with open(OUT, "w") as f:
    f.write(",".join(fields) + "\n")
    t0 = time.time()
    while time.time() - t0 < SECONDS:
        t = time.time() - t0
        b = rd(cam + 0x200, 64)
        m = struct.unpack("<16f", b) if b else (0.0,) * 16
        row = [t,
               f32(col + 0x490), f32(col + 0x494), f32(col + 0x498),
               f32(col + 0x2F8), f32(col + 0x2FC),
               f32(cam + 0x3A8), f32(cam + 0x3AC), f32(cam + 0x3B0),
               f32(cam + 0x3D8), f32(cam + 0x3DC), f32(cam + 0x3E0),
               f32(cam + 0x240), f32(cam + 0x244), f32(cam + 0x248),
               m[12], m[13], m[14], m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]]
        f.write(",".join("%.4f" % v for v in row) + "\n")
        time.sleep(0.005)
print("done", OUT)
