#!/usr/bin/env python
"""find_vec2.py — find an exact float32 pair in game memory (private RW + mapped), print hits.
Usage: python find_vec2.py x y [--near 0x100]"""
import sys, time, struct, argparse
import numpy as np
import rig_probe as r
import find_vec3 as f

def scan_pair(proc, vx, vy):
    pats = np.array([np.float32(vx).view(np.uint32), np.float32(vy).view(np.uint32)], dtype=np.uint32)
    hits = []
    reg = f.regions(proc)
    print(f"regions={len(reg)} bytes={sum(s for _,s,_,_ in reg)/1e9:.2f}GB")
    for i, (base, size, typ, prot) in enumerate(reg):
        if size < 8: continue
        pos = 0
        while pos < size:
            n = min(f.CHUNK, size - pos)
            buf = f.read_big(proc, base + pos, n)
            if buf is None:
                n = min(0x100000, size - pos); buf = f.read_big(proc, base + pos, n)
                if buf is None: break
            m = (len(buf)//4)*4
            if m < 8: pos += n; continue
            a = np.frombuffer(buf[:m], dtype=np.uint32)
            idx = np.nonzero(a == pats[0])[0]; idx = idx[idx+1 < len(a)]
            if idx.size:
                ok = a[idx+1] == pats[1]
                for j in idx[ok]:
                    hits.append((base + pos + int(j)*4, tuple(np.frombuffer(buf[int(j)*4:int(j)*4+8], dtype=np.float32))))
            pos += n
        if i % 64 == 0:
            print(f"  {i}/{len(reg)} hits={len(hits)}", flush=True)
    return hits

def dump_near(proc, addr, span=0x80):
    start=addr-span; b=f.read_big(proc,start,span*2)
    if not b: print('  unreadable'); return
    for off in range(0,len(b)-15,16):
        fl=struct.unpack_from('<4f',b,off)
        print('  +0x%04X %12.4f %12.4f %12.4f %12.4f' % (start+off-addr+span, *fl))

def main():
    ap=argparse.ArgumentParser(); ap.add_argument('vals',nargs=2,type=float); ap.add_argument('--near',type=int,default=0x80); a=ap.parse_args()
    pid=r.find_pid(); proc=r.Proc(pid)
    try:
        hits=scan_pair(proc,a.vals[0],a.vals[1]); print('hits',len(hits))
        for ad,v in hits[:60]: print('0x%X (%.6f, %.6f)'%(ad,v[0],v[1]))
        if hits and a.near: print('NEARBY first:'); dump_near(proc,hits[0][0],a.near)
    finally: proc.close()

if __name__=='__main__': main()
