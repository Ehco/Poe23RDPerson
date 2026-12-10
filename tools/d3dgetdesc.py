#!/usr/bin/env python
"""d3dgetdesc.py — remote-call vtable slot 2 (GetDesc) on the small-vtable D3D11/DXGI
candidates and print the desc head, so the runtime can name device-context /
swapchain / depth-stencil-view / RTV objects in-process."""
import ctypes, ctypes.wintypes as WT, struct, sys, time
import rig_probe as r

k32 = ctypes.windll.kernel32

import json, os
CANDS = []
if os.path.exists("d3d_objects.json"):
    for e in json.load(open("d3d_objects.json")):
        if 0 < e["slots"] <= 70:
            CANDS.append(e["obj"])


def main():
    proc = r.Proc(r.find_pid())
    # code cave: rcx=mem -> {obj,out}; rcx=[rcx]; rdx=rcx+16... careful: rcx overwritten.
    # stub: mov rax,[rcx] ; mov rcx,[rax]... object IS at mem[0]; this=rax
    # bytes: 48 8B 01        mov rax,[rcx]      (rax = mem[0] = object)
    #        48 8B 08        mov rcx,[rax]      (rcx = vtable)
    #        48 8D 51 10     lea rdx,[rcx+16]   (rdx = &desc at mem+16)  WRONG: rdx must be mem+16
    #        ff 60 10        jmp [rax+16]       (call vtable[2])
    # rdx: lea rdx,[mem+16] needs rcx=mem before overwrite: do lea first.
    stub = bytes([
        0x48, 0x8D, 0x51, 0x10,   # lea rdx,[rcx+16]  desc out = mem+16
        0x44, 0x8B, 0x41, 0x08,   # mov r8d,[rcx+8]   slot index
        0x48, 0x8B, 0x09,         # mov rcx,[rcx]     this = mem[0]
        0x48, 0x8B, 0x01,         # mov rax,[rcx]     vtable
        0x4A, 0x8B, 0x04, 0xC0,   # mov rax,[rax+r8*8]  vtable[slot]
        0xFF, 0xE0,               # jmp rax
    ])
    cave = k32.VirtualAllocEx(proc.h, None, 64, 0x3000, 0x40)
    k32.RtlMoveMemory = getattr(k32, "RtlMoveMemory", None) or k32.WriteProcessMemory
    got = ctypes.c_size_t()
    k32.WriteProcessMemory(proc.h, ctypes.c_void_p(cave), stub, len(stub), ctypes.byref(got))
    mem = k32.VirtualAllocEx(proc.h, None, 256, 0x3000, 0x40)
    for obj in CANDS:
        line = "obj=%#x" % obj
        found = None
        for slot in (4, 3):
            argb = ctypes.create_string_buffer(256)
            struct.pack_into("<QQ", argb, 0, obj, slot)
            k32.WriteProcessMemory(proc.h, ctypes.c_void_p(mem), argb, 16, ctypes.byref(got))
            tid = WT.DWORD(0)
            th = 0
            for _ in range(2):
                th = k32.CreateRemoteThread(proc.h, None, 0, ctypes.c_void_p(cave), ctypes.c_void_p(mem), 0, ctypes.byref(tid))
                if th:
                    break
                time.sleep(0.05)
            if not th:
                continue
            k32.WaitForSingleObject(th, 1000)
            k32.CloseHandle(th)
            b = ctypes.create_string_buffer(48)
            g2 = ctypes.c_size_t()
            k32.ReadProcessMemory(proc.h, ctypes.c_void_p(mem + 16), b, 32, ctypes.byref(g2))
            iv = struct.unpack("<8i", b.raw[:32])
            if any(iv):
                found = (slot, iv)
                line += " slot%d=%s |" % (slot, list(iv[:5]))
        print(line)


if __name__ == "__main__":
    main()