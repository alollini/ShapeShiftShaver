#!/bin/bash
# run.sh CLASSIC_MAC_TOOLS B2_TREE [WORK]: Basilisk II's 68k compiler judged
# without a Mac nor a ROM (r90), with the object files of a built tree
# (B2_TREE/src/Unix/obj, x86-64 Linux). Needs gcc-m68k-linux-gnu.
#   1 GaiaBench's 68k probe (their Portable/sonde68k): 11,685 cases, 26 times
#     each, interpreted then compiled. "unstable" = the two differ.
#   2 GaiaBench's small world (world.c): 69,381 stars in singles, four times.
#     R = the fingerprint of a G4. r80 to r89 gave another one at each start.
# FLAGS="4 1": processor (4 = 68040) and FPU.
set -e
G=$(cd "$1/gaiabench/Portable" && pwd) U=$(cd "$2/src/Unix" && pwd) W=${3:-/tmp/b2jit} here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$W"; cd "$W"
CC=m68k-linux-gnu-gcc; BARE="-ffreestanding -fno-builtin -nostdlib -static -w -Wl,-Ttext=0x10000,--build-id=none,-N"
start() { m68k-linux-gnu-objcopy -O binary $1.elf $1.bin; m68k-linux-gnu-nm $1.elf | sed -n 's/^\([0-9a-f]*\) . _start$/\1/p' > $1.start; }
python3 -I "$G/sonde68k/gen_cases.py" . > /dev/null
sed 's/(void)p; (void)n; MOT/(void)p; (void)n; __asm__ volatile (".short 0xf4f8"); MOT/; s#"../coeur68k.h"#"coeur68k.h"#' "$G/sonde68k/essai/nu68k.c" > nu.c
$CC -I"$G/sonde68k" -O2 -m68020 -msoft-float $BARE nu.c "$G/sonde68k/coeur68k.c" -o nu.elf; start nu
$CC -I"$G" -include "$G/mac68k/pont68k.h" -O2 -m68040 -ffp-contract=off -fcall-used-fp2 -fcall-used-fp3 -fno-caller-saves $BARE "$here/world.c" "$G/monde.c" -o world.elf -lgcc 2> /dev/null; start world
sed 's/RAMSize=16<<20/RAMSize=64<<20/' "$G/sonde68k/essai/jit_labo.cpp" > lab.cpp
(cd "$U"; O=; for o in basilisk_glue newcpu readcpu fpu_ieee cpustbl cpustbl_nf cpudefs compstbl compemu_support compemu_fpp vm_alloc {cpuemu,compemu}{1,2,3,4,5,6,7,8} cpuemu{1,2,3,4,5,6,7,8}_nf; do O="$O obj/$o.o"; done
g++ -O2 -fpermissive -w -no-pie -DHAVE_CONFIG_H -DOS_linux -DDIRECT_ADDRESSING -DUNALIGNED_PROFITABLE -DX86_64_ASSEMBLY -DOPTIMIZED_FLAGS -DUSE_JIT -DUSE_JIT_FPU -DFPU_IEEE -DDATADIR=\"x\" -I../include -I. -I../CrossPlatform -I../uae_cpu -I../uae_cpu/compiler -I../uae_cpu/fpu "$W/lab.cpp" $O -o "$W/lab")
for w in interpreted compiled; do
	e=ZZ=1; [ $w = interpreted ] && e=SANSJIT=1
	env $e ./lab nu.bin cas68k.dat $w.txt $(cat nu.start) ${FLAGS:-4 1} 2>&1 | grep -v "^Illegal\|^JIT\|octets" || true
	env $e ./lab world.bin "$G/Monde.bin" world_$w.txt $(cat world.start) 4 1 2>&1 | grep -v "^JIT\|octets" || true
	echo "world, $w:" $(cut -d' ' -f3 world_$w.txt)
done
python3 -I - <<'PY'
import re,collections
def load(p):
    c={}; u=[]
    for l in open(p,encoding='latin-1').read().split('\n'):
        m=re.match(r'# (\d+) at pass',l)
        if m: u.append(int(m[1])); continue
        m=re.match(r'(\d+) ([0-9a-f]{4}) (.*)',l)
        if m: c[int(m[1])]=re.sub(r' ?unstable=\d+','',m[3])
    return c,sorted(set(u))
i,ui=load('interpreted.txt'); j,uj=load('compiled.txt')
print(len(j),'cases; unstable:',len(ui),'interpreted,',len(uj),'compiled',uj[:20],'; other first results:',sum(i[k]!=j[k] for k in i))
PY
