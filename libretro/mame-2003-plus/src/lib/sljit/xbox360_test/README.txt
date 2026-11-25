Test program for the Xbox 360 mode of sljit (PowerPC 64 code, 32-bit
pointers), run on a PC under qemu-ppc64. It runs the same self test the
core runs on the console with SLJIT_MAME_SELFTEST (../sljit_mame_selftest.c),
without any C library.

What qemu does not show: the XDK compiler, the console's memory
protection (whether VirtualAlloc'd or static memory can run code) and its
ABI details. qemu runs in 64-bit mode (MSR[SF]=1), the strictest case: an
address with the upper 32 bits set faults, where it is ignored in 32-bit
mode.

    sh build.sh
