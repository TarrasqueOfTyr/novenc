#!/bin/sh
set -e

CC="${CC:-clang}"
LD="${LD:-ld.lld}"
SDK="${PS5_PAYLOAD_SDK:-/tmp/ps5-payload-sdk}"
OUT="${1:-novenc.elf}"

"$CC" --target=x86_64-unknown-freebsd11 -O2 -fPIE -fno-stack-protector -fno-plt \
  -isystem "$SDK/target/include" -c main.c -o main.o

"$LD" -m elf_x86_64 -pie -s --eh-frame-hdr --build-id=none \
  -z max-page-size=0x4000 \
  -T "$SDK/ldscripts/elf_x86_64.x" \
  -L "$SDK/target/lib" \
  "$SDK/target/lib/crt1.o" main.o -lc -lSceLibcInternal -lkernel_sys \
  -o "$OUT"

rm -f main.o
echo "Built $OUT successfully"
