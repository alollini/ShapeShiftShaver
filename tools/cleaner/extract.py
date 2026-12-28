#!/usr/bin/env python3
# extract.py DISK.dsk OUTDIR FOLDER... : both forks of every file of some folders
# of an HFS+ disk image, for test_whole.c (lab; read only; Apple's files stay in
# the session). Writes OUTDIR/list.txt.
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'lab'))
import hfsplus_ls as H
v, out = H.Vol(sys.argv[1]), sys.argv[2]
os.makedirs(out, exist_ok=True)
with open(out + '/list.txt', 'a') as l:
    n = sum(1 for _ in open(out + '/list.txt'))
    for folder in sys.argv[3:]:
        for name, rec in v.children(v.find(folder)):
            if H.u16(rec, 0) != 2:
                continue
            fid = H.u32(rec, 8)
            for k, (at, kind) in enumerate(((88, 0), (168, 0xff))):
                open('%s/%d.%d' % (out, n, k), 'wb').write(v.fork_bytes(v.fork(rec[at:at + 80], fid, kind)))
            t = rec[48:52].decode('latin-1').replace('\0', '?')
            l.write('%s\t%s\t%s/%d.0\t%s/%d.1\n' % (t, name.replace('\t', ' '), out, n, out, n))
            n += 1
print(n, 'files')
