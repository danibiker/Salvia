/*
 * sh2drc_glue.h - [yabause] interface between yabause (sh2drc.c, memory.c)
 * and PicoDrive's SH2 recompiler (sh2drc_pico.c, compiler.c). Plain C types
 * only: the two sides cannot share headers (both define u8, u32, ...).
 */
#ifndef SH2DRC_GLUE_H
#define SH2DRC_GLUE_H

#ifdef __cplusplus
extern "C" {
#endif

/* SH2 registers exchanged with the recompiler */
struct sh2drc_regs {
  unsigned int r[16];
  unsigned int pc, pr, sr, gbr, vbr, mach, macl;
};

/* implemented in sh2drc.c (yabause side) */
unsigned int yabdrc_irq_ack(int cpu);   /* accept the top interrupt: vector */
unsigned int yabdrc_read8(unsigned int a);
unsigned int yabdrc_read16(unsigned int a);
unsigned int yabdrc_read32(unsigned int a);
void yabdrc_write8(unsigned int a, unsigned int d);
void yabdrc_write16(unsigned int a, unsigned int d);
void yabdrc_write32(unsigned int a, unsigned int d);

/* implemented in sh2drc_pico.c (recompiler side) */
void sh2drc_setup_maps(void *bios, void *low, void *high, void *da_master, void *da_slave);
void sh2drc_ram_written(unsigned int a, unsigned int len);
int sh2drc_init(void);
void sh2drc_deinit(void);
void sh2drc_flush(void);
void sh2drc_set_hle_mode(int mode);   /* yabsys.extend_backup */
void sh2drc_set_pending(int cpu, int level);
/* runs cpu (0 master, 1 slave) for about 'cycles'; returns the cycles run.
   *undef is set when it stopped on an undefined opcode (PC points at it). */
int sh2drc_exec(int cpu, struct sh2drc_regs *r, int cycles, int *undef);

#ifdef __cplusplus
}
#endif

#endif /* SH2DRC_GLUE_H */
