#!/usr/bin/env python3
# package.py APP.bin readme-mac.txt OUT.sit [NAME] : a program for Mac OS 9 as
# Alex wants such programs delivered: a .sit holding the application (NAME, or
# "RaveCheck") and a read-me (plain ASCII, CR line ends); every name 31
# characters at most, plain ASCII, no ":", "/" or "*".
#
# What is done to what Retro68 built:
# - (PowerPC programs) its MakePEF gives the program's data section the size of .data + .bss
#   without the gap the linker may leave between the two; the last bytes of
#   .bss then lie outside the memory Mac OS prepares for the program (found
#   by the GaiaVoyage thread, 16 Dec 2026). The size is checked against the
#   .xcoff file next to the .bin and corrected in the PEF container.
# - the archive is a classic StuffIt one ("SIT!", version 1), not compressed:
#   data fork, resource fork, type, creator and dates of each file. StuffIt
#   Expander (Mac OS 7 to 9) and The Unarchiver open it. Header and forks
#   carry a CRC-16 (polynomial 0xA001, start 0).
# ShapeShiftShaver r72 (2026), GPL 2 or later.
import os, struct, sys, time

def crc16(b, c=0):
    for x in b:
        c ^= x
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return c

def macbinary(path):
    d = open(path, 'rb').read()
    if len(d) < 128 or d[0] != 0 or d[74] != 0 or not 1 <= d[1] <= 63:
        sys.exit('%s: not a MacBinary file' % path)
    dlen, rlen = struct.unpack('>II', d[83:91])
    data = d[128:128 + dlen]
    roff = 128 + ((dlen + 127) & ~127)
    rsrc = d[roff:roff + rlen]
    if len(data) != dlen or len(rsrc) != rlen:
        sys.exit('%s: MacBinary file cut short' % path)
    return dict(type=d[65:69], creator=d[69:73], data=data, rsrc=rsrc)

def fix_pef(data, xcoff_path):
    x = open(xcoff_path, 'rb').read()
    nsect, = struct.unpack('>H', x[2:4])
    opthdr, = struct.unpack('>H', x[16:18])
    end = 0
    for i in range(nsect):
        o = 20 + opthdr + 40 * i
        if x[o:o + 8].rstrip(b'\0') in (b'.data', b'.bss'):
            addr, size = struct.unpack('>II', x[o + 12:o + 20])
            end = max(end, addr + size)
    if data[:8] != b'Joy!peff' or not end:
        sys.exit('PEF container or .xcoff file not as expected: nothing made')
    end = (end + 15) & ~15
    n, = struct.unpack('>H', data[32:34])
    for i in range(n):
        o = 40 + 28 * i
        total, = struct.unpack('>I', data[o + 8:o + 12])
        if data[o + 24] in (1, 2):          # the data section
            if total < end:
                print('data section: %d bytes said, %d needed (end of .bss): corrected' % (total, end))
                return data[:o + 8] + struct.pack('>I', end) + data[o + 12:]
            print('data section: %d bytes, .bss ends at %d: nothing to correct' % (total, end))
            return data
    sys.exit('no data section in the PEF container: nothing made')

def mac_name(name):
    if len(name) > 31 or any(ord(c) < 32 or ord(c) > 126 or c in ':/*' for c in name):
        sys.exit('name refused for Mac OS 9 (31 characters, ASCII, no : / *): "%s"' % name)
    return name.encode('ascii')

def entry(name, typ, creator, data, rsrc, when):
    n = mac_name(name)
    h = bytearray(112)
    h[2] = len(n)
    h[3:3 + len(n)] = n
    h[66:70] = typ
    h[70:74] = creator
    struct.pack_into('>H', h, 74, 0x2000 if b'BNDL' in rsrc else 0)     # Finder: it has an icon of its own
    struct.pack_into('>II', h, 76, when, when)
    struct.pack_into('>IIII', h, 84, len(rsrc), len(data), len(rsrc), len(data))
    struct.pack_into('>HH', h, 100, crc16(rsrc), crc16(data))
    struct.pack_into('>H', h, 110, crc16(bytes(h[:110])))
    return bytes(h) + rsrc + data

def main():
    if len(sys.argv) not in (4, 5):
        sys.exit('package.py APP.bin readme-mac.txt OUT.sit [NAME]')
    binary, readme, out = sys.argv[1:4]
    name = sys.argv[4] if len(sys.argv) > 4 else 'RaveCheck'
    about = name + ' read me.txt' if len(name) < 20 else 'Read me.txt'
    mac_name(os.path.basename(out))
    app = macbinary(binary)
    if app['data'] or b'CODE' not in app['rsrc']:       # (a 68k program is all resources)
        xcoff = os.path.splitext(binary)[0] + '.xcoff'
        if not os.path.exists(xcoff):
            sys.exit('%s not found: the data size cannot be checked, nothing made' % xcoff)
        app['data'] = fix_pef(app['data'], xcoff)
    text = open(readme, 'rb').read()
    if any(c > 126 or (c < 32 and c not in (9, 10, 13)) for c in text):
        sys.exit('read-me: plain ASCII expected')
    text = text.replace(b'\r\n', b'\n').replace(b'\n', b'\r')
    when = int(time.time() + 2082844800 + 3600)     # seconds since 1904, Paris winter time
    body = entry(name, app['type'], app['creator'], app['data'], app['rsrc'], when) \
        + entry(about, b'TEXT', b'ttxt', text, b'', when)
    head = b'SIT!' + struct.pack('>HI', 2, 22 + len(body)) + b'rLau' + bytes([1]) + bytes(7)
    open(out, 'wb').write(head + body)
    print('%s: %d bytes' % (out, os.path.getsize(out)))

main()
