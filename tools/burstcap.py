#!/usr/bin/env python
"""burstcap.py — GDI PrintWindow burst captures of the game window.

Usage: python burstcap.py <count> <interval_ms> <prefix>
PrintWindow(hwnd, hdc, PW_RENDERFULLCONTENT) + GetDIBits per frame; writes
<prefix>_NN.png. Used to study the walk/strafe cycle frame by frame.
"""
import ctypes, struct, sys, time

u = ctypes.windll.user32
g = ctypes.windll.gdi32

class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [("biSize", ctypes.c_uint32), ("biWidth", ctypes.c_int32),
                ("biHeight", ctypes.c_int32), ("biPlanes", ctypes.c_uint16),
                ("biBitCount", ctypes.c_uint16), ("biCompression", ctypes.c_uint32),
                ("biSizeImage", ctypes.c_uint32), ("biXPelsPerMeter", ctypes.c_int32),
                ("biYPelsPerMeter", ctypes.c_int32), ("biClrUsed", ctypes.c_uint32),
                ("biClrImportant", ctypes.c_uint32)]

def png_write(path, w, h, rows):
    # rows: list of bytes (top-down BGRA)
    raw = b"".join(b"\x00" + r for r in rows)  # filter 0 per scanline
    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    import zlib
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", ihdr))
        f.write(chunk(b"IDAT", zlib.compress(raw, 6)))
        f.write(chunk(b"IEND", b""))

def main():
    count = int(sys.argv[1]) if len(sys.argv) > 1 else 16
    interval = float(sys.argv[2]) if len(sys.argv) > 2 else 16.0
    prefix = sys.argv[3] if len(sys.argv) > 3 else "burst"
    hwnd = u.FindWindowW(None, "Path of Exile 2")
    if not hwnd:
        print("no game window"); return
    r = ctypes.wintypes.RECT() if hasattr(ctypes, "wintypes") else None
    import ctypes.wintypes as W
    rect = W.RECT()
    u.GetClientRect(hwnd, ctypes.byref(rect))
    w = rect.right - rect.left
    h = rect.bottom - rect.top
    hdc = u.GetDC(hwnd)
    mdc = g.CreateCompatibleDC(hdc)
    bmp = g.CreateCompatibleBitmap(hdc, w, h)
    g.SelectObject(mdc, bmp)
    bi = BITMAPINFOHEADER()
    bi.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bi.biWidth = w
    bi.biHeight = -h
    bi.biPlanes = 1
    bi.biBitCount = 32
    bi.biCompression = 0
    stride = w * 4
    buf = ctypes.create_string_buffer(stride * h)
    for i in range(count):
        t0 = time.perf_counter()
        u.PrintWindow(hwnd, mdc, 2)
        g.GetDIBits(mdc, bmp, 0, h, buf, ctypes.byref(bi), 0)
        rows = []
        for y in range(h):
            rows.append(buf.raw[y * stride:(y + 1) * stride])
        png_write("%s_%02d.png" % (prefix, i), w, h, rows)
        dt = time.perf_counter() - t0
        if dt * 1000 < interval:
            time.sleep((interval * 0.001) - dt)
    g.DeleteObject(bmp); g.DeleteDC(mdc); g.ReleaseDC(hwnd, hdc)
    print("wrote %d frames %dx%d" % (count, w, h))

if __name__ == "__main__":
    main()