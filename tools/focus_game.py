#!/usr/bin/env python
"""focus_game.py — force the PoE2 game window foreground using AttachThreadInput + SetWindowPos."""
import ctypes, ctypes.wintypes as W, time
u = ctypes.windll.user32
k32 = ctypes.windll.kernel32
u.SetForegroundWindow.argtypes = [W.HANDLE]; u.SetForegroundWindow.restype = W.BOOL
u.SetFocus.argtypes = [W.HANDLE]; u.SetFocus.restype = W.HANDLE
u.AttachThreadInput.argtypes = [W.DWORD, W.DWORD, W.BOOL]; u.AttachThreadInput.restype = W.BOOL
u.SetWindowPos.argtypes = [W.HANDLE, W.HANDLE, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, W.UINT]
u.SetWindowPos.restype = W.BOOL
u.GetWindowThreadProcessId.argtypes = [W.HANDLE, ctypes.POINTER(W.DWORD)]
u.GetWindowThreadProcessId.restype = W.DWORD

hwnd = u.FindWindowW(None, "Path of Exile 2")
print("hwnd", hex(hwnd) if hwnd else 0)
if not hwnd:
    raise SystemExit(1)
game_tid = u.GetWindowThreadProcessId(hwnd, None)
my_tid = k32.GetCurrentThreadId()
u.AttachThreadInput(my_tid, game_tid, True)
u.SetWindowPos(hwnd, -1, 0, 0, 0, 0, 0x0001 | 0x0002)  # HWND_TOPMOST, NOMOVE/NOSIZE
u.SetForegroundWindow(hwnd)
u.SetFocus(hwnd)
time.sleep(0.2)
fg = u.GetForegroundWindow()
print("foreground", hex(fg), "match", fg == hwnd)
u.AttachThreadInput(my_tid, game_tid, False)
