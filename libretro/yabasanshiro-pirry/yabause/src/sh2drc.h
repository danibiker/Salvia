/*
 * sh2drc.h - SH2 core on PicoDrive's SH2 recompiler (sh2_drc/).
 * Built when SH2_PICODRC is defined (Xbox 360; Linux x86-64 for testing).
 */
#ifndef SH2DRC_H
#define SH2DRC_H

#include "sh2core.h"

#define SH2CORE_PICODRC 4

#ifdef SH2_PICODRC
extern SH2Interface_struct SH2PicoDrc;
#endif

#endif /* SH2DRC_H */
