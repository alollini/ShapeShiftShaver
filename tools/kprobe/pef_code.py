#!/usr/bin/env python3
# pef_code.py PROBE.bin OUT: the code section of ShapeShift Probe (MacBinary ->
# data fork -> PEF container -> section 0), for bench_bmd. Untrusted input is
# only parsed (run with python3 -I).
import struct, sys
b = open(sys.argv[1], 'rb').read()
dlen = struct.unpack('>I', b[83:87])[0]
data = b[128:128 + dlen]
if data[:8] != b'Joy!peff':
    sys.exit('not a PEF application (MacBinary data fork)')
name, addr, exec_sz, init_sz, raw_sz, off, kind = struct.unpack('>iIIIIIB', data[40:40 + 25])
if kind != 0:
    sys.exit('section 0 is not code')
open(sys.argv[2], 'wb').write(data[off:off + raw_sz])
print('code section: %d bytes -> %s' % (raw_sz, sys.argv[2]))
