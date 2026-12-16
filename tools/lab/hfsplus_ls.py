#!/usr/bin/env python3
# hfsplus_ls.py DISK [FOLDER/PATH] : lists a folder of an HFS+ volume (also
# inside an HFS wrapper, as Mac OS 9 formats them) without mounting it:
# name, type/creator, sizes and the 'vers' resource of each file.
# Read-only (opens the image for reading only). Lab use: Alex's disk
# contents stay in the session; never commit what this prints.
# ShapeShiftShaver 0.1.65 (ORCHESTRE 002 point 4: the System Folder).
import struct, sys

def u16(b, o): return struct.unpack_from('>H', b, o)[0]
def u32(b, o): return struct.unpack_from('>I', b, o)[0]
def u64(b, o): return struct.unpack_from('>Q', b, o)[0]

class Vol:
    def __init__(self, path):
        self.f = open(path, 'rb')
        self.base = 0
        hdr = self.read_at(1024, 512)
        if hdr[0:2] == b'BD' and hdr[0x7c:0x7e] == b'H+':	# HFS wrapper
            alblk = u32(hdr, 0x14); albst = u16(hdr, 0x1c)
            self.base = albst * 512 + u16(hdr, 0x7e) * alblk
            hdr = self.read_at(1024, 512)
        if hdr[0:2] not in (b'H+', b'HX'):
            raise SystemExit('not an HFS+ volume')
        self.bs = u32(hdr, 0x28)
        self.ext_fork = self.fork(hdr[0xc0:0x110], 3)
        self.cat_fork = self.fork(hdr[0x110:0x160], 4)
        self.cat = self.btree(self.cat_fork)

    def read_at(self, off, n):
        self.f.seek(self.base + off)
        return self.f.read(n)

    def fork(self, fd, fileid, ftype=0):
        size = u64(fd, 0)
        ext = [(u32(fd, 16 + 8 * i), u32(fd, 20 + 8 * i)) for i in range(8)]
        ext = [e for e in ext if e[1]]
        if sum(e[1] for e in ext) * self.bs < size and fileid not in (3,):
            ext += self.overflow(fileid, ftype, sum(e[1] for e in ext))
        return (size, ext)

    def overflow(self, fileid, ftype, start):	# extents overflow file
        out = []
        size, ext = self.ext_fork
        if not size:
            return out
        t = self.btree(self.ext_fork)
        for key, rec in self.leaves(t):
            kt, fid, sb = key[2], u32(key, 4), u32(key, 8)
            if kt == ftype and fid == fileid and sb >= start:
                out += [(u32(rec, 8 * i), u32(rec, 4 + 8 * i)) for i in range(8) if u32(rec, 4 + 8 * i)]
        return out

    def fork_bytes(self, fk, n=None):
        size, ext = fk
        n = size if n is None else min(n, size)
        out = bytearray()
        for sb, cnt in ext:
            if len(out) >= n:
                break
            self.f.seek(self.base + sb * self.bs)
            out += self.f.read(min(cnt * self.bs, n - len(out)))
        return bytes(out[:n])

    def btree(self, fk):
        data = self.fork_bytes(fk)
        hdr = data[14:]
        return {'data': data, 'node': u16(hdr, 18), 'first_leaf': u32(hdr, 10)}

    def leaves(self, t):
        d, ns, n = t['data'], t['node'], t['first_leaf']
        while n:
            nd = d[n * ns:(n + 1) * ns]
            flink, kind, nrec = u32(nd, 0), nd[8], u16(nd, 10)
            if kind != 0xff:		# leaf = -1
                break
            offs = [u16(nd, ns - 2 * (i + 1)) for i in range(nrec + 1)]
            for i in range(nrec):
                o = offs[i]
                kl = u16(nd, o)
                key = nd[o:o + 2 + kl]
                ro = o + 2 + kl
                yield key, nd[ro:offs[i + 1]]
            n = flink

    def children(self, parent):
        for key, rec in self.leaves(self.cat):
            if u32(key, 2) != parent:
                continue
            nl = u16(key, 6)
            name = key[8:8 + 2 * nl].decode('utf-16-be', 'replace')
            yield name, rec

    def find(self, path):
        cur = 2	# root folder
        for part in [p for p in path.split('/') if p]:
            for name, rec in self.children(cur):
                if name == part and u16(rec, 0) == 1:
                    cur = u32(rec, 8)
                    break
            else:
                raise SystemExit('no folder: ' + part)
        return cur

def vers(res):	# 'vers' 1: short and long version strings
    if len(res) < 16:
        return ''
    dofs, mofs = u32(res, 0), u32(res, 4)
    m = res[mofs:]
    if len(m) < 30:
        return ''
    tl = u16(m, 24)
    t = m[tl:]
    nt = u16(t, 0) + 1
    for i in range(nt):
        typ, cnt, rl = t[2 + 8 * i:6 + 8 * i], u16(t, 6 + 8 * i) + 1, u16(t, 8 + 8 * i)
        if typ != b'vers':
            continue
        for j in range(cnt):
            r = t[rl + 12 * j:rl + 12 * (j + 1)]
            rid = struct.unpack_from('>h', r, 0)[0]
            if rid != 1 and cnt > 1:
                continue
            off = dofs + (u32(r, 4) & 0xffffff)
            ln = u32(res, off)
            v = res[off + 4:off + 4 + ln]
            if len(v) < 7:
                return ''
            s = v[6:6 + v[6] + 1]
            short = s[1:].decode('mac-roman', 'replace')
            lo = 7 + v[6]
            long_ = v[lo + 1:lo + 1 + v[lo]].decode('mac-roman', 'replace') if lo < len(v) else ''
            return short + (' | ' + long_ if long_ else '')
    return ''

def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__ or 'hfsplus_ls.py DISK [PATH]')
    v = Vol(sys.argv[1])
    folder = v.find(sys.argv[2]) if len(sys.argv) > 2 else 2
    rows = []
    for name, rec in v.children(folder):
        rt = u16(rec, 0)
        if rt == 1:
            rows.append((name, 'folder', '', '', ''))
        elif rt == 2:
            ftype = rec[48:52].decode('mac-roman', 'replace')
            fcrea = rec[52:56].decode('mac-roman', 'replace')
            fid = u32(rec, 8)
            dfk = v.fork(rec[88:168], fid, 0)
            rfk = v.fork(rec[168:248], fid, 0xff)
            ver = vers(v.fork_bytes(rfk)) if rfk[0] else ''
            rows.append((name, ftype + '/' + fcrea, str(dfk[0]), str(rfk[0]), ver))
    for r in sorted(rows, key=lambda r: r[0].lower()):
        print('\t'.join(r))

if __name__ == '__main__':
    main()
