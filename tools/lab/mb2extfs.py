#!/usr/bin/env python3
# mb2extfs.py FILE.bin DESTDIR: MacBinary -> SheepShaver/Basilisk shared-folder files
# (data fork as the file, resource fork in .rsrc/, Finder info in .finf/). Lab tool.
import os, struct, sys
src, dest = sys.argv[1], sys.argv[2]
b = open(src, 'rb').read()
h = b[:128]
n = h[1]
name = h[2:2 + n].decode('mac_roman')
ftype, creator = h[65:69], h[69:73]
flags = (h[73] << 8) | h[101]
dlen, rlen = struct.unpack('>II', h[83:91])
data = b[128:128 + dlen]
roff = 128 + ((dlen + 127) // 128) * 128
rsrc = b[roff:roff + rlen]
os.makedirs(os.path.join(dest, '.rsrc'), exist_ok=True)
os.makedirs(os.path.join(dest, '.finf'), exist_ok=True)
if os.path.exists(os.path.join(dest, '._' + name)):	# (an earlier copy's companion would be read instead: r83)
    os.remove(os.path.join(dest, '._' + name))
open(os.path.join(dest, name), 'wb').write(data)
open(os.path.join(dest, '.rsrc', name), 'wb').write(rsrc)
finfo = ftype + creator + struct.pack('>HhhH', flags & ~0x0100, -1, -1, 0)	# not "inited": Finder places it
open(os.path.join(dest, '.finf', name), 'wb').write(finfo + bytes(16))
print('%s: %s/%s, data %d, resource %d' % (name, ftype.decode('mac_roman'), creator.decode('mac_roman'), dlen, rlen))
