# arch.sh - sourced by make-run.sh and make-run-b2.sh: what kind of processor
# the program BIN is for (its ELF header says so), and the installer's words
case $(od -An -tx1 -j18 -N2 "$BIN" | tr -d ' ') in
b700) ARCH=arm64 TRIPLET=aarch64-linux-gnu LOADER=/lib/ld-linux-aarch64.so.1 FOR='Raspberry Pi 5 and other 64-bit ARM, Debian 13';;
*)    ARCH=x86_64 TRIPLET=x86_64-linux-gnu LOADER=/lib64/ld-linux-x86-64.so.2 FOR='Debian 13 / Q4OS';;
esac
arch_text() { sed "s/@VERSION@/$V/g; s/@ARCH@/$ARCH/g; s/@TRIPLET@/$TRIPLET/g; s|@LOADER@|$LOADER|g; s|@FOR@|$FOR|g"; }
