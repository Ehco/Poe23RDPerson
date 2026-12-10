#!/usr/bin/env python
"""reinject.py — stop the resident Poe2Tpc runtime, FreeLibrary it, then inject a fresh build.

This is the no-game-restart path: call Poe2TpcRequestLogicalStop (restores camera, stops the
writer), FreeLibrary the runtime from a remote thread (DllMain detach uninstalls the axis hook,
cursor hide and overlay), then run the regular injector with a new DLL/config. All remote calls
are bounded with GetExitCodeThread and reported honestly.

Usage:
  python tools/reinject.py --dll package/bin/poe2tpc_runtime_v82.dll \
      --config package/config/runtime.ini --log package/logs/session.csv
"""
import argparse
import ctypes
import ctypes.wintypes as W
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
import rig_probe as r

k32 = ctypes.windll.kernel32
k32.CreateRemoteThread.restype = ctypes.c_void_p
k32.CreateRemoteThread.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t,
                                   ctypes.c_void_p, ctypes.c_void_p, W.DWORD,
                                   ctypes.POINTER(W.DWORD)]
k32.WaitForSingleObject.argtypes = [ctypes.c_void_p, W.DWORD]
k32.WaitForSingleObject.restype = W.DWORD
k32.GetExitCodeThread.argtypes = [ctypes.c_void_p, ctypes.POINTER(W.DWORD)]
k32.GetExitCodeThread.restype = W.BOOL
k32.CloseHandle.argtypes = [ctypes.c_void_p]
k32.GetProcAddress.restype = ctypes.c_void_p
k32.GetProcAddress.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
k32.GetModuleHandleW.restype = ctypes.c_void_p
k32.GetModuleHandleW.argtypes = [W.LPCWSTR]

DEFAULT_GAME_ROOT = r"C:\Program Files (x86)\Steam\steamapps\common\Path of Exile 2"
DEFAULT_INJECTOR = os.path.join(os.path.dirname(__file__), "..", "package", "bin", "Poe2Tpc.Injector.exe")


def remote_call(proc, fn_addr, arg=0, timeout_ms=5000):
    """Run fn_addr(arg) on one remote thread in the game process; return (ok, exit_code)."""
    tid = W.DWORD(0)
    th = k32.CreateRemoteThread(proc.h, None, 0, ctypes.c_void_p(fn_addr),
                                ctypes.c_void_p(arg), 0, ctypes.byref(tid))
    if not th:
        print(f"  CreateRemoteThread failed err={ctypes.GetLastError()}")
        return False, None
    wait = k32.WaitForSingleObject(th, timeout_ms)
    code = W.DWORD(0)
    ok = k32.GetExitCodeThread(th, ctypes.byref(code)) != 0
    k32.CloseHandle(th)
    if wait != 0:
        print(f"  remote thread wait={wait}")
        return False, code.value if ok else None
    return ok, code.value if ok else None


def kernel32_export(name):
    h = k32.GetModuleHandleW("kernel32.dll")
    return k32.GetProcAddress(h, name.encode()) if h else 0


def runtime_module(proc):
    base = r.module_base(proc.pid, "poe2tpc_runtime")
    return base or 0


def stop_and_free(proc):
    base = runtime_module(proc)
    if not base:
        print("no resident poe2tpc runtime module; skipping stop/free")
        return True
    print(f"resident runtime base=0x{base:X}")
    exp = r.export_dir(proc, base)
    if not exp:
        print("could not read runtime exports"); return False
    stop_fn = exp.get("Poe2TpcRequestLogicalStop")
    if not stop_fn:
        print("Poe2TpcRequestLogicalStop export not found"); return False
    ok, code = remote_call(proc, stop_fn, 3000, timeout_ms=6000)
    print(f"RequestLogicalStop: ok={ok} exit={code} (5=stopped_resident)")
    time.sleep(0.3)
    free_fn = kernel32_export("FreeLibrary")
    if not free_fn:
        print("FreeLibrary address unavailable"); return False
    ok, code = remote_call(proc, free_fn, base, timeout_ms=6000)
    print(f"FreeLibrary: ok={ok} exit={code}")
    time.sleep(0.2)
    return True


def inject(dll, config, log, game_root, injector):
    cmd = [injector, game_root, dll, config, log]
    print("inject:", " ".join(cmd))
    out = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    print(out.stdout.strip())
    print(out.stderr.strip())
    return out.returncode == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dll", required=True)
    ap.add_argument("--config", required=True)
    ap.add_argument("--log", required=True)
    ap.add_argument("--game-root", default=DEFAULT_GAME_ROOT)
    ap.add_argument("--injector", default=DEFAULT_INJECTOR)
    ap.add_argument("--stop-only", action="store_true")
    a = ap.parse_args()
    pid = r.find_pid()
    if not pid:
        print("NOGAME"); return 1
    proc = r.Proc(pid)
    try:
        if not stop_and_free(proc):
            return 1
        if a.stop_only:
            print("stop-only done"); return 0
        ok = inject(os.path.abspath(a.dll), os.path.abspath(a.config),
                    os.path.abspath(a.log), a.game_root, os.path.abspath(a.injector))
        return 0 if ok else 1
    finally:
        proc.close()


if __name__ == "__main__":
    raise SystemExit(main())
