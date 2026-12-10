#!/usr/bin/env python
"""hwbp.py — attach a hardware write breakpoint to the player velocity field and report the
writing instruction. Read-only debug; detaches with kill-on-exit disabled."""
import ctypes, ctypes.wintypes as W, struct, sys, time, threading
import rig_probe as r
from capstone import Cs, CS_ARCH_X86, CS_MODE_64

k32 = ctypes.windll.kernel32
k32.DebugActiveProcess.argtypes = [W.DWORD]; k32.DebugActiveProcess.restype = W.BOOL
k32.DebugActiveProcessStop.argtypes = [W.DWORD]; k32.DebugActiveProcessStop.restype = W.BOOL
k32.DebugSetProcessKillOnExit.argtypes = [W.BOOL]; k32.DebugSetProcessKillOnExit.restype = W.BOOL
k32.WaitForDebugEvent.argtypes = [ctypes.c_void_p, W.DWORD]; k32.WaitForDebugEvent.restype = W.BOOL
k32.ContinueDebugEvent.argtypes = [W.DWORD, W.DWORD, W.DWORD]; k32.ContinueDebugEvent.restype = W.BOOL
k32.OpenThread.argtypes = [W.DWORD, W.BOOL, W.DWORD]; k32.OpenThread.restype = W.HANDLE
k32.GetThreadContext.argtypes = [W.HANDLE, ctypes.c_void_p]; k32.GetThreadContext.restype = W.BOOL
k32.SetThreadContext.argtypes = [W.HANDLE, ctypes.c_void_p]; k32.SetThreadContext.restype = W.BOOL
k32.ReadProcessMemory.argtypes = [W.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
k32.ReadProcessMemory.restype = W.BOOL
k32.SuspendThread.argtypes = [W.HANDLE]; k32.SuspendThread.restype = W.DWORD
k32.ResumeThread.argtypes = [W.HANDLE]; k32.ResumeThread.restype = W.DWORD

DBG_CONTINUE = 0x00010002
CONTEXT_DEBUG_REGISTERS = 0x00010010
EXCEPTION_SINGLE_STEP = 0x80000004

class DEBUG_EVENT(ctypes.Structure):
    _fields_ = [("dwDebugEventCode", W.DWORD), ("dwProcessId", W.DWORD), ("dwThreadId", W.DWORD),
                ("u", ctypes.c_byte * 160)]

class Proc:
    def __init__(self, pid):
        self.pid = pid
        self.h = k32.OpenProcess(0x1F0FFF, False, pid)
        if not self.h: raise RuntimeError("OpenProcess failed")
    def read(self, addr, n):
        buf = ctypes.create_string_buffer(n); got = ctypes.c_size_t()
        ok = k32.ReadProcessMemory(self.h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got))
        return buf.raw[:got.value] if ok else None
    def close(self): k32.CloseHandle(self.h)

class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", W.DWORD), ("cntUsage", W.DWORD), ("th32ThreadID", W.DWORD),
                ("th32OwnerProcessID", W.DWORD), ("tpBasePri", ctypes.c_long), ("tpDeltaPri", ctypes.c_long),
                ("dwFlags", W.DWORD)]

def list_threads(pid):
    snap = k32.CreateToolhelp32Snapshot(0x4, pid)
    te = THREADENTRY32(); te.dwSize = ctypes.sizeof(te)
    out = []
    if k32.Thread32First(snap, ctypes.byref(te)):
        while True:
            if te.th32OwnerProcessID == pid:
                out.append(te.th32ThreadID)
            if not k32.Thread32Next(snap, ctypes.byref(te)):
                break
    k32.CloseHandle(snap)
    return out

def set_break(thread_id, addr, must_suspend=False):
    th = k32.OpenThread(0x1F0FFF, False, thread_id)  # THREAD_ALL_ACCESS
    if not th: return False
    if must_suspend:
        k32.SuspendThread(th)
    ctx = ctypes.create_string_buffer(0x4D0)
    struct.pack_into('<I', ctx, 0x30, 0x00100010)  # CONTEXT_DEBUG_REGISTERS (AMD64 bit)
    ok = k32.GetThreadContext(th, ctypes.byref(ctx))
    if not ok:
        if must_suspend: k32.ResumeThread(th)
        k32.CloseHandle(th); return False
    # CONTEXT x64 offsets
    struct.pack_into('<Q', ctx, 0x48, addr)   # Dr0
    struct.pack_into('<Q', ctx, 0x50, 0)      # Dr1
    struct.pack_into('<Q', ctx, 0x58, 0)      # Dr2
    struct.pack_into('<Q', ctx, 0x60, 0)      # Dr3
    struct.pack_into('<Q', ctx, 0x70, 0x000D0001)  # DR7: L0=1, RW0=write, LEN0=4
    ok = k32.SetThreadContext(th, ctypes.byref(ctx))
    if must_suspend: k32.ResumeThread(th)
    k32.CloseHandle(th)
    return bool(ok)

def get_context(thread_id):
    th = k32.OpenThread(0x1F0FFF, False, thread_id)
    if not th: return None, None
    ctx = ctypes.create_string_buffer(0x4D0)
    struct.pack_into('<I', ctx, 0x30, 0x00100010)  # CONTEXT_DEBUG_REGISTERS (AMD64 bit)
    ok = k32.GetThreadContext(th, ctypes.byref(ctx))
    k32.CloseHandle(th)
    if not ok: return None, None
    return ctx, struct.unpack_from('<Q', ctx, 0xF8)[0]

def main():
    pid = r.find_pid()
    if not pid: print("NOGAME"); return
    proc = Proc(pid)
    base = r.module_base(pid, "PathOfExileSteam.exe")
    wrap = struct.unpack('<Q', proc.read(base + 0x45EF378, 8))[0]
    l2 = struct.unpack('<Q', proc.read(wrap + 0x358, 8))[0]
    a = struct.unpack('<Q', proc.read(l2 + 0x48, 8))[0]
    ent = struct.unpack('<Q', proc.read(a, 8))[0]
    q = struct.unpack('<Q', proc.read(ent + 0x188, 8))[0]
    l4 = struct.unpack('<Q', proc.read(q + 8, 8))[0]
    col = struct.unpack('<Q', proc.read(l4 + 0x98, 8))[0]
    target = int(sys.argv[1], 16) if len(sys.argv) > 1 else col + 0x2F8
    print("pid=%d col=0x%X target=0x%X" % (pid, col, target))

    tids = list_threads(pid)
    n0 = 0
    for tid in tids:
        if set_break(tid, target, must_suspend=True):
            n0 += 1
    print("prearmed=%d/%d" % (n0, len(tids)))

    def key_thread():
        time.sleep(0.25)
        u = ctypes.windll.user32
        u.keybd_event(0x57, 0x11, 0, 0)
        time.sleep(2.0)
        u.keybd_event(0x57, 0x11, 2, 0)

    if not k32.DebugActiveProcess(pid):
        print("DebugActiveProcess failed", k32.GetLastError()); return
    k32.DebugSetProcessKillOnExit(False)
    threading.Thread(target=key_thread, daemon=True).start()
    ev = DEBUG_EVENT()
    md = Cs(CS_ARCH_X86, CS_MODE_64); md.detail = True
    t0 = time.time()
    found = 0
    while time.time() - t0 < 4.0:
        if not k32.WaitForDebugEvent(ctypes.byref(ev), 100):
            continue
        code = ev.dwDebugEventCode; tid = ev.dwThreadId
        if code in (1, 2, 3):
            print("ev code=%d tid=%d" % (code, tid))
        if code == 3 or code == 2:  # CREATE_PROCESS / CREATE_THREAD
            print("   arm tid=%d ok=%s" % (tid, set_break(tid, target)))
        elif code == 1:  # EXCEPTION
            exc = struct.unpack_from('<I', bytes(ev), 12)[0]
            ctx, rip = get_context(tid)
            if exc == EXCEPTION_SINGLE_STEP and rip:
                print("SINGLE_STEP tid=%d rip=0x%X" % (tid, rip))
                b = proc.read(rip - 8, 24)
                if b:
                    print("bytes:", b.hex())
                    for ins in md.disasm(b, rip - 8):
                        print("  0x%X %s %s" % (ins.address, ins.mnemonic, ins.op_str))
                found += 1
                break
            elif exc == 0x80000003:  # breakpoint from DebugActiveProcess initial
                pass
        k32.ContinueDebugEvent(ev.dwProcessId, tid, DBG_CONTINUE)
    # let one more event continue if we broke before ContinueDebugEvent
    try:
        k32.ContinueDebugEvent(ev.dwProcessId, ev.dwThreadId, DBG_CONTINUE)
    except Exception:
        pass
    k32.DebugActiveProcessStop(pid)
    print("detached found=%d" % found)
    proc.close()

if __name__ == "__main__":
    main()
