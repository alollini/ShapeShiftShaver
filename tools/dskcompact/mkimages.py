#!/usr/bin/env python3
"""Test images for the compact-copy tool (tools/dskcompact/run.sh).
Independent of the tool: own bitmap reading, own wrapper / partition map.
  hfsplus IMG [N]      fill free blocks with random bytes (old deleted data)
                       and mark N (40) free blocks used, with random bytes (a
                       "file" whose content must survive), print their offset
  wrap IN OUT          HFS wrapper around an HFS+ image (like Mac OS 9 disks)
  apm IN OUT           Apple partition map: driver partition (random bytes,
                       must survive) + IN as Apple_HFS
  dirty IMG            clear the "cleanly unmounted" bit of an HFS+ volume
"""
import os, struct, sys

def be16(b, o): return struct.unpack_from('>H', b, o)[0]
def be32(b, o): return struct.unpack_from('>I', b, o)[0]

def hfsplus(path, keep_n='40'):
    d = bytearray(open(path, 'rb').read())
    h = 1024
    bs, nb = be32(d, h + 40), be32(d, h + 44)
    start, count = be32(d, h + 128), be32(d, h + 132)	# allocation file, 1st extent
    bm = start * bs
    used = lambda b: d[bm + b // 8] & (0x80 >> (b % 8))
    free = [b for b in range(nb) if not used(b)]
    keep = free[len(free) // 3: len(free) // 3 + int(keep_n)]	# becomes "in use"
    for b in keep:
        d[bm + b // 8] |= 0x80 >> (b % 8)
    for b in free:
        d[b * bs:(b + 1) * bs] = os.urandom(bs)
    # free count in the header, so fsck stays happy about the totals
    struct.pack_into('>I', d, h + 48, be32(d, h + 48) - len(keep))
    open(path, 'wb').write(d)
    print(keep[0] * bs if keep else 0, len(keep) * bs)

def wrap(src, dst):
    inner = open(src, 'rb').read()
    alblk = 4096
    n_inner = len(inner) // alblk
    alst = 8								# alloc blocks start at sector 8
    total = alst * 512 + (n_inner + 2) * alblk + 1024
    w = bytearray(total)
    m = 1024
    struct.pack_into('>H', w, m, 0x4244)	# 'BD'
    struct.pack_into('>H', w, m + 0x0a, 0x0100)	# cleanly unmounted
    struct.pack_into('>H', w, m + 0x0e, 3)	# bitmap at sector 3
    struct.pack_into('>H', w, m + 0x12, n_inner + 2)
    struct.pack_into('>I', w, m + 0x14, alblk)
    struct.pack_into('>H', w, m + 0x1c, alst)
    struct.pack_into('>HHH', w, m + 0x7c, 0x482b, 1, n_inner)	# 'H+', start, count
    w[3 * 512] = 0xff						# wrapper bitmap: all used
    off = alst * 512 + 1 * alblk
    w[off:off + len(inner)] = inner
    open(dst, 'wb').write(w)

def apm(src, dst):
    vol = open(src, 'rb').read()
    drv = os.urandom(32 * 512)
    d = bytearray(4 * 512)
    struct.pack_into('>HHI', d, 0, 0x4552, 512, (4 * 512 + len(drv) + len(vol)) // 512)
    def entry(i, start, count, name, typ):
        e = bytearray(512)
        struct.pack_into('>HHIII', e, 0, 0x504d, 0, 3, start, count)
        e[16:16 + len(name)] = name; e[48:48 + len(typ)] = typ
        d[i * 512:(i + 1) * 512] = e
    entry(1, 1, 3, b'Apple', b'Apple_partition_map')
    entry(2, 4, len(drv) // 512, b'Macintosh', b'Apple_Driver43')
    entry(3, 4 + len(drv) // 512, len(vol) // 512, b'Disk', b'Apple_HFS')
    open(dst, 'wb').write(bytes(d) + drv + vol)
    print(4 * 512, len(drv))				# driver partition: offset, size

def dirty(path):
    d = bytearray(open(path, 'rb').read())
    a = be32(d, 1024 + 4) & ~0x0100
    struct.pack_into('>I', d, 1024 + 4, a)
    open(path, 'wb').write(d)

if __name__ == '__main__':
    f = {'hfsplus': hfsplus, 'wrap': wrap, 'apm': apm, 'dirty': dirty}[sys.argv[1]]
    f(*sys.argv[2:])
