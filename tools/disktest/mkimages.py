# Synthetic disks for disktest: GPT (512/4096 sectors), APM, HFS, HFS+ wrapper,
# HFS+ clean/dirty/journaled (empty, pending; big/little endian), HFSX, blank.
import struct, sys, os
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
def hfsplus(sig=b'H+', attr=0x100, journal=None, bsize=4096):
    v = bytearray(64 * 1024)
    h = bytearray(512); h[0:2] = sig; struct.pack_into('>HI', h, 2, 4, attr)
    struct.pack_into('>I', h, 40, bsize); struct.pack_into('>I', h, 44, 16)
    if journal is not None:                 # journal info block at block 2, journal at 12288
        struct.pack_into('>I', h, 12, 2)
        jib = bytearray(512); struct.pack_into('>I', jib, 0, journal.get('flags', 1))
        struct.pack_into('>QQ', jib, 36, 12288, 8192); v[2 * bsize:2 * bsize + 512] = jib
        e = '<' if journal['le'] else '>'
        jh = struct.pack(e + 'IIQQQ', 0x4a4e4c78, 0x12345678, 512, journal['end'], 8192)
        v[12288:12288 + len(jh)] = jh
    v[1024:1536] = h
    return v
def hfs(attr=0x100, embed=None):
    v = bytearray(64 * 1024); m = bytearray(512); m[0:2] = b'BD'
    struct.pack_into('>H', m, 10, attr); struct.pack_into('>I', m, 20, 4096)
    struct.pack_into('>H', m, 28, 8)        # drAlBlSt: 8 sectors
    if embed is not None:
        m[0x7c:0x7e] = b'H+'; struct.pack_into('>HH', m, 0x7e, 2, 8)   # at 8*512 + 2*4096
        e = embed; v = bytearray(4096 + 8192) + e[:len(e)]
    v[1024:1536] = m
    return v
def gpt(vol, lba=512, first=40):
    d = bytearray(first * lba + len(vol)); hdr = bytearray(512); hdr[0:8] = b'EFI PART'
    struct.pack_into('<QII', hdr, 72, 2, 128, 128)
    d[lba:lba + 512] = hdr
    e = bytearray(128); e[0:16] = bytes.fromhex('005346480000aa11aa1100306543ecac')
    struct.pack_into('<QQ', e, 32, first, first + len(vol) // lba - 1)
    d[2 * lba + 128:2 * lba + 256] = e      # second entry (first one empty)
    d[first * lba:] = vol
    return d
def apm(vol, start=64):
    d = bytearray(start * 512 + len(vol)); d[0:2] = b'ER'
    for i, (name, typ, st, n) in enumerate([(b'map', b'Apple_partition_map', 1, 63), (b'MacOS', b'Apple_HFS', start, len(vol) // 512)]):
        pm = bytearray(512); pm[0:2] = b'PM'; struct.pack_into('>III', pm, 4, 2, st, n)
        pm[16:16 + len(name)] = name; pm[48:48 + len(typ)] = typ; d[(i + 1) * 512:(i + 2) * 512] = pm
    d[start * 512:] = vol
    return d
imgs = {
  '01-gpt512-clean': gpt(hfsplus()),
  '02-gpt4k-clean': gpt(hfsplus(), lba=4096, first=6),
  '03-apm-clean': apm(hfsplus()),
  '04-bare-clean': hfsplus(),
  '05-jnl-empty-be': gpt(hfsplus(attr=0x2100, journal={'le': False, 'end': 512})),
  '06-jnl-empty-le': gpt(hfsplus(attr=0x2100, journal={'le': True, 'end': 512})),
  '07-jnl-pending': gpt(hfsplus(attr=0x2100, journal={'le': True, 'end': 4096})),
  '08-jnl-needinit': gpt(hfsplus(attr=0x2100, journal={'le': False, 'end': 4096, 'flags': 5})),
  '09-dirty': gpt(hfsplus(attr=0x0000)),
  '10-hfsx': gpt(hfsplus(sig=b'HX')),
  '11-hfs-clean': hfs(),
  '12-hfs-dirty': hfs(attr=0),
  '13-wrapper-clean': hfs(embed=hfsplus()),
  '14-wrapper-dirty': hfs(embed=hfsplus(attr=0)),
  '15-blank': bytearray(64 * 1024),
}
# r84: files put among the disks by mistake (17 to 20: left alone, never offered
# for initialization), and what Mac OS or its user may well want to write to
def filled(n, seed=7):
    b = bytearray(n)
    for i in range(n): seed = (seed * 1103515245 + 12345) & 0x7fffffff; b[i] = (seed >> 16 & 0x7f) | 1
    return b
text = (b'Une ligne de texte, puis une autre.\r' * 4000)[:128 * 1024]
ext4 = bytearray(128 * 1024); ext4[1024:1028] = struct.pack('<I', 32768); ext4[1080:1082] = b'\x53\xef'; ext4[4096:4100] = b'\x21\0\0\0'
fat = bytearray(128 * 1024); fat[0:13] = b'\xeb\x3c\x90MSDOS5.0\0\2'; fat[510:512] = b'\x55\xaa'
olddos = bytearray(128 * 1024); olddos[0:13] = b'\xeb\x34\x90IBM  3.3\0\2'
prodos = bytearray(128 * 1024); prodos[0:4] = b'\x01\x38\xb0\x03'; prodos[1026:1034] = b'\x03\0\xf5GAMES'
iso = bytearray(128 * 1024); iso[32768:32774] = b'\x01CD001'; iso[100:104] = b'mkis'
udf = bytearray(128 * 1024); udf[32768:32774] = b'\0BEA01'; udf[100:104] = b'mkud'
hurt = filled(128 * 1024); hurt[-1024:-512] = hfs()[1024:1536]
imgs.update({
  '17-text': text, '18-zip': b'PK\3\4' + filled(128 * 1024 - 4), '19-ext4': ext4, '20-noise': filled(128 * 1024),
  '21-fat': fat, '22-old-dos': olddos, '23-prodos': prodos, '24-iso': iso, '25-hfs-hurt': hurt,
  '26-blank-ff': bytearray(b'\xff' * (128 * 1024)), '27-start-up-blocks': b'LK' + filled(128 * 1024 - 2),
  '28-udf': udf,
})
for k, v in imgs.items():
    open(os.path.join(out, k + '.img'), 'wb').write(v)
# A volume past 1 TB (r77: its start was read as a negative number): a sparse file
vol, start = hfsplus(), 0x80000010
d = apm(vol); struct.pack_into('>I', d, 2 * 512 + 8, start)
with open(os.path.join(out, '16-apm-past-1tb.img'), 'wb') as f:
    f.write(d[:64 * 512]); f.seek(start * 512); f.write(vol)
