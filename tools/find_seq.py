#!/usr/bin/env python
"""find_seq.py — search private RW memory for short numeric sequences (keybinding tables).
Usage: python find_seq.py 87,83,65,68 [--width 4]"""
import sys, time, struct, argparse
import numpy as np
import rig_probe as r
import find_vec3 as f

PERMS = []
def permute(vals):
    import itertools
    return [tuple(p) for p in itertools.permutations(vals)]

def scan(proc, seqs, width):
    hits = []
    regions = [x for x in f.regions(proc) if x[2] == 0x20000 and (x[3] & 0xFF) == 0x04]
    print("regions=%d bytes=%.2fGB width=%d" % (len(regions), sum(s for _, s, _, _ in regions)/1e9, width))
    dtype = np.uint16 if width == 2 else np.uint32
    step = 2 if width == 2 else 4
    for i, (base, size, typ, prot) in enumerate(regions):
        pos = 0
        while pos < size:
            n = min(0x800000, size - pos)
            buf = f.read_big(proc, base + pos, n)
            if buf is None:
                pos += n; continue
            m = (len(buf) // step) * step
            if m >= step * 4:
                a = np.frombuffer(buf[:m], dtype=dtype)
                for seq in seqs:
                    # find first value then verify the rest
                    idx = np.nonzero(a == np.array(seq[0], dtype=dtype))[0]
                    idx = idx[idx + len(seq) <= len(a)]
                    if idx.size:
                        ok = np.ones(idx.shape, dtype=bool)
                        for k in range(1, len(seq)):
                            ok &= a[idx + k] == np.array(seq[k], dtype=dtype)
                        for j in idx[ok]:
                            hits.append((base + pos + int(j) * step, tuple(int(x) for x in a[j:j + len(seq)])))
            pos += n
        if (i & 64) == 0:
            print("  %d/%d hits=%d" % (i, len(regions), len(hits)), flush=True)
    return hits

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('vals'); ap.add_argument('--width', type=int, default=4); a = ap.parse_args()
    vals = [int(x) for x in a.vals.split(',')]
    seqs = permute(vals)
    pid = r.find_pid(); proc = r.Proc(pid)
    try:
        hits = scan(proc, seqs, a.width)
        print("hits=%d" % len(hits))
        for addr, seq in hits[:100]:
            print("0x%X %s" % (addr, seq))
    finally:
        proc.close()

if __name__ == '__main__':
    main()
