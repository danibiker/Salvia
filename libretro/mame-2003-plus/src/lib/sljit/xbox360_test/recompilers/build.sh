#!/bin/sh
# Differential tests of the MIPS III and ADSP-2100 recompilers: the
# interpreter and the recompiler run the same random programs; every
# register, the cycles and the memory must match. Built for the host
# (x86-64: the recompilers as on PC) and for big-endian PowerPC 64 Linux,
# run under qemu-ppc64 (the code paths of the Xbox 360 port: big-endian
# host, PowerPC 64 back end; the 32-bit pointers and the CPU's 32-bit
# mode are checked on the console by sljit_mame_selftest).
#
#   apt-get install gcc-powerpc64-linux-gnu qemu-user
#   sh build.sh && ./mtest_x86 500 && qemu-ppc64 -cpu power8 ./mtest_ppc 500
#   ./atest_x86 300 && qemu-ppc64 -cpu power8 ./atest_ppc 300
#
# Each prints a hash per test; the MIPS hashes are the same on both hosts.
set -e
cd "$(dirname "$0")"
S=${S:-../../../..}
INC="-I$S -I$S/includes -I$S/mame2003 -I$S/libretro-common/include -I$S/cpu/mips"
DEF="-D__LIBRETRO__ -DPI=3.1415927 -DM_PI=3.1415927"
W="-w"
BE="-DMSB_FIRST -DSLJIT_MAME_TEST_BE_HOST"
gcc -O2 -g $W $DEF $INC -o mtest_x86 mtest.c $S/cpu/mips/mips3.c $S/lib/sljit/sljit_mame.c -lm
powerpc64-linux-gnu-gcc -O2 -g -mcpu=power5 $W $DEF $BE $INC -static -o mtest_ppc mtest.c $S/cpu/mips/mips3.c $S/lib/sljit/sljit_mame.c -lm
# how much of the programs the recompiler ran, and the size of the code it
# made (mips3.c in the same program; MTEST_MIX=1 only ALU, 2 only memory)
powerpc64-linux-gnu-gcc -O2 -g -mcpu=power5 $W $DEF $BE -DMTEST_COV $INC -static -o mtest_ppc_cov mtest.c $S/lib/sljit/sljit_mame.c -lm
gcc -O2 -g $W $DEF -DMTEST_COV $INC -o mtest_x86_cov mtest.c $S/lib/sljit/sljit_mame.c -lm
ADEF="-DHAS_ADSP2100=1 -DHAS_ADSP2101=1 -DHAS_ADSP2104=1 -DHAS_ADSP2105=1 -DHAS_ADSP2115=1 -I$S/cpu/adsp2100"
gcc -O2 -g $W $DEF $ADEF $INC -o atest_x86 atest.c $S/cpu/adsp2100/adsp2100.c $S/lib/sljit/sljit_mame.c -lm
powerpc64-linux-gnu-gcc -O2 -g -mcpu=power5 $W $DEF $ADEF $BE $INC -static -o atest_ppc atest.c $S/cpu/adsp2100/adsp2100.c $S/lib/sljit/sljit_mame.c -lm
