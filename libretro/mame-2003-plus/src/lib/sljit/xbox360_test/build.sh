#!/bin/sh
# Builds and runs the sljit self test (../sljit_mame_selftest.c) with sljit's
# PowerPC 64 back end in its Xbox 360 mode (32-bit pointers), under
# qemu-ppc64 (big endian, 64-bit mode). The image is linked at 0x84000000,
# as the mame-2003-plus DLL on the console, and the executable memory is
# mapped at 0x90000000 and up.
#
#   apt-get install gcc-powerpc64-linux-gnu qemu-user
#   sh build.sh
set -e
cd "$(dirname "$0")"
mkdir -p fakeinc/gnu
touch fakeinc/gnu/stubs-64-v2.h	# glibc has no ELFv2 big-endian stubs; no libc is linked
powerpc64-linux-gnu-gcc -include harness_cfg.h -Ifakeinc -I.. -O2 \
  -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -mabi=elfv2 -mcpu=power4 \
  -ffreestanding -fno-builtin -fno-pic -fno-pie -fno-stack-protector \
  -std=gnu89 -Wall -Wno-unused-function -Wdeclaration-after-statement \
  -nostdlib -static -no-pie -Wl,-Ttext-segment=0x84000000 -Wl,--no-warn-rwx-segments \
  -o harness harness.c "$@"
qemu-ppc64 -cpu power5+ ./harness
