# Writes vec_table.inc (C++ initialisers) from a kpx_cpu ppc-decode.cpp.
# Usage: python3 -I gen_table.py ppc-decode.cpp out.inc
import re, sys
src = open(sys.argv[1], encoding='latin-1').read()
pat = re.compile(r'\{\s*"([a-z0-9_.]+)",\s*(.*?),\s*PPC_I\((\w+)\),\s*(\w+_form),\s*(\d+),\s*(\d+),\s*(\w+)', re.S)
rows = [m.groups() for m in pat.finditer(src) if m.group(5) == '4']
with open(sys.argv[2], 'w') as f:
    for name, ex, mnemo, form, op, xo, cf in rows:
        f.write('{ "%s", F_%s, %s },\n' % (name, form.replace('_form', ''), xo))
print(len(rows), 'AltiVec entries')
