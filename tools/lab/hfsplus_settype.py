#!/usr/bin/env python3
# hfsplus_settype.py DISK FOLDER/PATH NAME [NAME...]: turns items of a folder
# of an HFS+ volume (also inside an HFS wrapper) off for Mac OS's start-up by
# changing their file type in place: 'INIT' -> '~NIT', 'appe' -> '~ppe'...
# (Mac OS loads extensions by exact type; the key, sizes and data stay the
# same, so the catalog B-tree is untouched). --on NAME... puts them back.
# LAB ONLY, ON COPIES: refuses pristine.dsk and read-only images. Names from
# Alex's disk stay in the session: never commit a list of them.
# ShapeShiftShaver 0.1.65 (ORCHESTRE 002 point 4: which extensions matter).
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hfsplus_ls import Vol, u16, u32

def main():
    args = sys.argv[1:]
    on = '--on' in args
    args = [a for a in args if a != '--on']
    if len(args) < 3:
        raise SystemExit(__doc__ if __doc__ else 'usage: hfsplus_settype.py [--on] DISK FOLDER NAME...')
    disk, folder, names = args[0], args[1], set(args[2:])
    if os.path.basename(disk) == 'pristine.dsk' or not os.access(disk, os.W_OK):
        raise SystemExit('refused: work on a writable COPY, never pristine.dsk')
    v = Vol(disk)
    parent = v.find(folder)
    d, ns, n = v.cat['data'], v.cat['node'], v.cat['first_leaf']
    size, ext = v.cat_fork
    w = open(disk, 'r+b')
    done = set()
    while n:					# the leaves, as Vol.leaves(), keeping offsets
        nd = d[n * ns:(n + 1) * ns]
        flink, kind, nrec = u32(nd, 0), nd[8], u16(nd, 10)
        if kind != 0xff:
            break
        offs = [u16(nd, ns - 2 * (i + 1)) for i in range(nrec + 1)]
        for i in range(nrec):
            o = offs[i]
            kl = u16(nd, o)
            key = nd[o:o + 2 + kl]
            ro = o + 2 + kl
            if u32(key, 2) != parent or u16(nd, ro) != 2:	# 2 = file record
                continue
            name = key[8:8 + 2 * u16(key, 6)].decode('utf-16-be', 'replace')
            if name not in names:
                continue
            ftype = nd[ro + 48:ro + 52]			# userInfo.fdType
            if on:
                if ftype[0:1] != b'~':
                    print('already on: %s (%s)' % (name, ftype.decode('mac_roman')))
                    done.add(name)
                    continue
                orig = {b'~NIT': b'INIT', b'~ppe': b'appe', b'~hng': b'thng', b'~drv': b'ndrv',
                        b'~hlb': b'shlb', b'~ibr': b'libr', b'~PPL': b'APPL', b'~dev': b'cdev',
                        b'~PPC': b'APPC', b'~tsl': b'otsl', b'~DEV': b'RDEV', b'~RER': b'PRER'}.get(ftype)
                if orig is None:
                    print('unknown off type, left: %s (%s)' % (name, ftype.decode('mac_roman')))
                    continue
                new = orig
            else:
                if ftype[0:1] == b'~':
                    print('already off: %s' % name)
                    done.add(name)
                    continue
                new = b'~' + ftype[1:]
            # catalog fork offset of the field -> disk offset through the extents
            fo = n * ns + ro + 48
            blk, within = divmod(fo, v.bs)
            for sb, cnt in ext:
                if blk < cnt:
                    w.seek(v.base + (sb + blk) * v.bs + within)
                    w.write(new)
                    break
                blk -= cnt
            else:
                raise SystemExit('offset outside the catalog extents')
            print('%s: %s -> %s' % (name, ftype.decode('mac_roman'), new.decode('mac_roman')))
            done.add(name)
        n = flink
    w.close()
    for name in sorted(names - done):
        print('not found: %s' % name)

if __name__ == '__main__':
    main()
