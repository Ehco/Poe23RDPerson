#!/usr/bin/env python
"""gamedrive.py — background input driver for PoE2 via PostMessage (no focus steal).

Usage:
  python gamedrive.py esc
  python gamedrive.py move <x> <y>          # WM_MOUSEMOVE with wParam=1 (client coords)
  python gamedrive.py click <x> <y>         # move + WM_LBUTTONDOWN/UP
  python gamedrive.py key <VK_HEX>          # WM_KEYDOWN/UP (e.g. 79 = F8, 1B = ESC)
  python gamedrive.py keys <VK_HEX> <hold_ms>
"""
import ctypes, sys, time
import rig_probe as r

u = ctypes.windll.user32
u.FindWindowW.restype = ctypes.c_void_p
u.FindWindowW.argtypes = [ctypes.c_wchar_p, ctypes.c_wchar_p]
u.PostMessageW.restype = ctypes.c_bool
u.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p]

WM_KEYDOWN, WM_KEYUP, WM_MOUSEMOVE = 0x0100, 0x0101, 0x0200
WM_LBUTTONDOWN, WM_LBUTTONUP = 0x0201, 0x0202


def hwnd():
    h = u.FindWindowW(None, "Path of Exile 2")
    if not h:
        print("no game window"); sys.exit(1)
    return h


def make_lp(x, y):
    return (y & 0xFFFF) << 16 | (x & 0xFFFF)


def post(h, msg, w=0, l=0):
    u.PostMessageW(h, msg, w, l)


def key(h, vk, hold_ms=60):
    post(h, WM_KEYDOWN, vk, 1)
    time.sleep(hold_ms / 1000.0)
    post(h, WM_KEYUP, vk, 1)


def main():
    h = hwnd()
    cmd = sys.argv[1] if len(sys.argv) > 1 else "status"
    if cmd == "esc":
        key(h, 0x1B)
    elif cmd == "move":
        x, y = int(sys.argv[2]), int(sys.argv[3])
        post(h, WM_MOUSEMOVE, 1, make_lp(x, y))
    elif cmd == "click":
        x, y = int(sys.argv[2]), int(sys.argv[3])
        post(h, WM_MOUSEMOVE, 1, make_lp(x, y))
        time.sleep(0.05)
        post(h, WM_LBUTTONDOWN, 1, make_lp(x, y))
        time.sleep(0.05)
        post(h, WM_LBUTTONUP, 1, make_lp(x, y))
    elif cmd == "key":
        key(h, int(sys.argv[2], 16))
    elif cmd == "keys":
        key(h, int(sys.argv[2], 16), int(sys.argv[3]))
    elif cmd == "hold":
        # the engine reads window messages AND the pump samples the global
        # async key state; do both, and keep the game focused so nothing
        # steals the input mid-hold.
        vk = int(sys.argv[2], 16)
        ms = int(sys.argv[3]) if len(sys.argv) > 3 else 200
        u.SetForegroundWindow(h)
        post(h, WM_KEYDOWN, vk, 1)
        u.keybd_event(vk, 0x42, 0, 0)
        time.sleep(ms / 1000.0)
        u.keybd_event(vk, 0x42, 0x0002, 0)
        post(h, WM_KEYUP, vk, 1)
    else:
        print("unknown cmd", cmd); sys.exit(1)
    print("sent", cmd)


if __name__ == "__main__":
    main()