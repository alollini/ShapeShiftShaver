#!/bin/sh
# update.sh PP_FOLDER: the common engine's files taken from a clone of
# alollini/Ptolemy-Ports, whole and as they are, into SheepShaver/src/engine/
# (its home is there: corrections are asked for in the mailbox, docs/threads.txt).
# asked.diff, next to this script, if there is one: what has been asked for and
# not taken yet; it is put on the copies until PP has it, and FROM.txt says so.
# Which files: those the compiler reads for translator.c and its companions.
set -e
P=$(cd "${1:?usage: update.sh PP_FOLDER}" && pwd)
D=$(cd "$(dirname "$0")/../../SheepShaver/src/engine" && pwd)
A=$(cd "$(dirname "$0")" && pwd)/asked.diff
S="ports/translator.c ports/fma-bits.c ports/g4.c ports/nohv.c epicycle/interp.c epicycle/mmu.c epicycle/altivec.c"
rm -rf "$D/epicycle" "$D/ports"
cd "$P"
for f in $S; do
	gcc -std=gnu11 -w -DPP_G4 -include ports/compat/pp_compat.h -Iports/compat -iquote include -iquote epicycle -iquote src -iquote ports -MM "$f"
done | tr ' \\' '\n\n' | grep '\.[ch]$' | sed 's#ports/\.\./##' | sort -u | while read -r f; do
	mkdir -p "$D/$(dirname "$f")"; cp "$f" "$D/$f"
done
cp -r ports/compat/win "$D/ports/compat/"		# what Windows lacks
cp LICENSE "$D/LICENSE.txt" 2>/dev/null || true
git log -1 --format='Ptolemy-Ports %h, %cs: %s' > "$D/FROM.txt"
if [ -f "$A" ]; then
	if (cd "$D" && patch -s -p1 --dry-run < "$A" > /dev/null); then
		(cd "$D" && patch -s -p1 < "$A")
		echo "and the changes asked of Ptolemy-Ports (tools/engine/asked.diff; docs/threads.txt) until its next version has them" >> "$D/FROM.txt"
	else
		echo "asked.diff does not apply: if Ptolemy-Ports has these changes now, delete it" >&2
	fi
fi
cat "$D/FROM.txt"; find "$D" -type f | wc -l
