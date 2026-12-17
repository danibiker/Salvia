/*  Copyright 2003-2005 Guillaume Duhamel
    Copyright 2004-2005, 2013 Theo Berkau

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Yabause is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Yabause; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/
/*
        Copyright 2019 devMiyax(smiyaxdev@gmail.com)

This file is part of YabaSanshiro.

        YabaSanshiro is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

YabaSanshiro is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

        You should have received a copy of the GNU General Public License
along with YabaSanshiro; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/

/*! \file sh2core.c
    \brief SH2 shared emulation functions.
*/

#include <stdlib.h>
#include "sh2core.h"
#include "debug.h"
#include "memory.h"
#include "yabause.h"
#include "yab_perf.h"

#if defined(SH2_DYNAREC)
#include "sh2_dynarec/sh2_dynarec.h"
#endif

SH2_struct *MSH2=NULL;
SH2_struct *SSH2=NULL;
SH2_struct *CurrentSH2;
SH2Interface_struct *SH2Core=NULL;
extern SH2Interface_struct *SH2CoreList[];

void OnchipReset(SH2_struct *context);
void FRTExec(u32 cycles);
void WDTExec(u32 cycles);
u8 SCIReceiveByte(void);
void SCITransmitByte(u8);

void DMATransferCycles(Dmac * dmac, int cycles);
int DMAProc( int cycles );
/* If the CPU reads CHCRx while the channel is running (DE=1, TE=0), the DMA is
   advanced at that point, so that a program polling TE does not wait until the
   end of the time slice. [yabause] Each read advances it by DMA_POLL_CYCLES, not
   to the end: a long transfer (24-bit TCR, up to 16M units) finished in one read
   stalled the emulator for most of a second (Castlevania SOTN on the Xbox when a
   vase breaks). A program polling TE still sees it end after a few reads. */
#define DMA_POLL_CYCLES 0x40000
static void DmaPollDrive(u32 chcr)
{
   if ((chcr & 3) != 1) return;   /* only DE=1 and TE=0 */
   DMAProc(DMA_POLL_CYCLES);
}

/* [yabause] cycles * 1.3 for the channels in module request mode, without overflowing the int: with
   DMAProc(0x7FFFFFFF) the float result saturated on PowerPC (the whole DMA ran at once) and became a
   negative value on x86 (the channel stopped), so the Xbox and Windows behaved differently. */
static INLINE int DmaScaleCycles(int cycles)
{
   return (cycles > 0x7FFFFFFF / 13 * 10) ? 0x7FFFFFFF : cycles / 10 * 13 + (cycles % 10) * 13 / 10;
}

#define OLD_DMA 0

//////////////////////////////////////////////////////////////////////////////

/* FTCSR bit 7 (0xFFFFFE11) is the input capture flag (ICF), set by
   MSH2/SSH2InputCaptureWriteWord. The overflow flag (OVF) is bit 1 (0x02). */

//////////////////////////////////////////////////////////////////////////////
/* Protection against lost edges of the inter-CPU doorbell (FRT input capture,
   FTCSR bit 7 = ICF). If a new edge arrives while ICF is still set and the
   handler has not acknowledged yet, the later handler clear would wipe both
   edges at once. Such edges are banked and ICF is set again on the clear. */

int SH2Init(int coreid)
{
   int i;

   // MSH2
   if ((MSH2 = (SH2_struct *)calloc(1, sizeof(SH2_struct))) == NULL)
      return -1;

   if (SH2TrackInfLoopInit(MSH2) != 0)
      return -1;

   MSH2->onchip.BCR1 = 0x0000;
   MSH2->isslave = 0;

   MSH2->dma_ch0.CHCR = &MSH2->onchip.CHCR0;
   MSH2->dma_ch0.CHCRM = &MSH2->onchip.CHCR0M;
   MSH2->dma_ch0.SAR = &MSH2->onchip.SAR0;
   MSH2->dma_ch0.DAR = &MSH2->onchip.DAR0;
   MSH2->dma_ch0.TCR = &MSH2->onchip.TCR0;
   MSH2->dma_ch0.VCRDMA = &MSH2->onchip.VCRDMA0;
   MSH2->dma_ch1.CHCR = &MSH2->onchip.CHCR1;
   MSH2->dma_ch1.CHCRM = &MSH2->onchip.CHCR1M;
   MSH2->dma_ch1.SAR = &MSH2->onchip.SAR1;
   MSH2->dma_ch1.DAR = &MSH2->onchip.DAR1;
   MSH2->dma_ch1.TCR = &MSH2->onchip.TCR1;
   MSH2->dma_ch1.VCRDMA = &MSH2->onchip.VCRDMA1;

   // SSH2
   if ((SSH2 = (SH2_struct *)calloc(1, sizeof(SH2_struct))) == NULL)
      return -1;

   SSH2->dma_ch0.CHCR = &SSH2->onchip.CHCR0;
   SSH2->dma_ch0.CHCRM = &SSH2->onchip.CHCR0M;
   SSH2->dma_ch0.SAR = &SSH2->onchip.SAR0;
   SSH2->dma_ch0.DAR = &SSH2->onchip.DAR0;
   SSH2->dma_ch0.TCR = &SSH2->onchip.TCR0;
   SSH2->dma_ch0.VCRDMA = &SSH2->onchip.VCRDMA0;
   SSH2->dma_ch1.CHCR = &SSH2->onchip.CHCR1;
   SSH2->dma_ch1.CHCRM = &SSH2->onchip.CHCR1M;
   SSH2->dma_ch1.SAR = &SSH2->onchip.SAR1;
   SSH2->dma_ch1.DAR = &SSH2->onchip.DAR1;
   SSH2->dma_ch1.TCR = &SSH2->onchip.TCR1;
   SSH2->dma_ch1.VCRDMA = &SSH2->onchip.VCRDMA1;

   if (SH2TrackInfLoopInit(SSH2) != 0)
      return -1;

   SSH2->onchip.BCR1 = 0x8000;
   SSH2->isslave = 1;

   // So which core do we want?
   if (coreid == SH2CORE_DEFAULT)
      coreid = 0; // Assume we want the first one

   // Go through core list and find the id
   for (i = 0; SH2CoreList[i] != NULL; i++)
   {
      if (SH2CoreList[i]->id == coreid)
      {
         // Set to current core
         SH2Core = SH2CoreList[i];
         break;
      }
   }

   if ((SH2Core == NULL) || (SH2Core->Init() != 0)) {
      free(MSH2);
      free(SSH2);
      MSH2 = SSH2 = NULL;
      return -1;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2DeInit()
{
   if (SH2Core)
      SH2Core->DeInit();
   SH2Core = NULL;

   if (MSH2)
   {
      SH2TrackInfLoopDeInit(MSH2);
      free(MSH2);
   }
   MSH2 = NULL;

   if (SSH2)
   {
      SH2TrackInfLoopDeInit(SSH2);
      free(SSH2);
   }
   SSH2 = NULL;
}

//////////////////////////////////////////////////////////////////////////////

void SH2Reset(SH2_struct *context)
{
   int i;

   SH2Core->Reset(context);
   SH2DCachePurgeAll(context);   /* [yabause] data cache empty after reset */
   
   // Reset general registers
   for (i = 0; i < 15; i++)
      SH2Core->SetGPR(context, i, 0x00000000);

   SH2Core->SetSR(context, 0x000000F0);
   SH2Core->SetGBR(context, 0x00000000);
   SH2Core->SetVBR(context, 0x00000000);
   SH2Core->SetMACH(context, 0x00000000);
   SH2Core->SetMACL(context, 0x00000000);
   SH2Core->SetPR(context, 0x00000000);

   // Internal variables
   context->delay = 0x00000000;
   context->cycles = 0;
   context->isIdle = 0;

   context->frc.leftover = 0;
   context->frc.shift = 3;
 
   context->wdt.isenable = 0;
   context->wdt.isinterval = 1;
   context->wdt.shift = 1;
   context->wdt.leftover = 0;

   // banked doorbell edges and the "handler pending" flag are runtime state
   // only (see sh2core.h)
   context->frtIcMergedEdges = 0;
   context->frtIcIntOwed = 0;
   context->frtFtcsrRead = 0;

   // Reset Interrupts
   memset((void *)context->interrupts, 0, sizeof(interrupt_struct) * MAX_INTERRUPTS);
   SH2Core->SetInterrupts(context, 0, context->interrupts);

   // Reset Onchip modules
   OnchipReset(context);
   CurrentSH2 = context;
   cache_clear(&context->onchip.cache);

   // Reset backtrace
   context->bt.numbacktrace = 0;

#ifdef DMPHISTORY
   memset(context->pchistory, 0, sizeof(context->pchistory));
   context->pchistory_index = 0;
#endif

}

//////////////////////////////////////////////////////////////////////////////

void SH2PowerOn(SH2_struct *context) {
	u32 VBR = SH2Core->GetVBR(context);
   SH2Core->SetPC(context, MappedMemoryReadLong(VBR, NULL));
   SH2Core->SetGPR(context, 15, MappedMemoryReadLong(VBR+4, NULL));

}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL SH2Exec(SH2_struct *context, u32 cycles)
{
   CurrentSH2 = context;

   YPERF_PUSH(context == MSH2 ? YPERF_MSH2 : YPERF_SSH2);
   SH2Core->Exec(context, cycles);

   YPERF_SWITCH(YPERF_ONCHIP);
   FRTExec(cycles);
   WDTExec(cycles);
   DMAProc(cycles);
   YPERF_POP();
   YPERF_COUNT(YPERF_C_SH2EXEC, 1);

   //if (UNLIKELY(context->cycles < cycles))
   //   context->cycles = 0;
   //else
   //   context->cycles -= cycles;
}

void FASTCALL SH2OnFrame(SH2_struct *context) {
  SH2Core->OnFrame(context);
}
//////////////////////////////////////////////////////////////////////////////


void SH2SendInterrupt(SH2_struct *context, u8 vector, u8 level)
{
   SH2Core->SendInterrupt(context, vector, level);
}

void SH2RemoveInterrupt(SH2_struct *context, u8 vector, u8 level)
{
  SH2Core->RemoveInterrupt(context, vector, level);
}

//////////////////////////////////////////////////////////////////////////////

void SH2NMI(SH2_struct *context)
{
   context->onchip.ICR |= 0x8000;
   SH2SendInterrupt(context, 0xB, 0x10);
}

//////////////////////////////////////////////////////////////////////////////

void SH2Step(SH2_struct *context)
{
   if (SH2Core)
   {
      u32 tmp = SH2Core->GetPC(context);

      // Execute 1 instruction
      SH2Exec(context, 1);

      // Sometimes it doesn't always execute one instruction,
      // let's make sure it did
      if (tmp == SH2Core->GetPC(context))
         SH2Exec(context, 1);
   }
}

//////////////////////////////////////////////////////////////////////////////

int SH2StepOver(SH2_struct *context, void (*func)(void *, u32, void *))
{
   if (SH2Core)
   {
      u32 tmp = SH2Core->GetPC(context);
      u16 inst=MappedMemoryReadWord(context->regs.PC, NULL);

      // If instruction is jsr, bsr, or bsrf, step over it
      if ((inst & 0xF000) == 0xB000 || // BSR 
         (inst & 0xF0FF) == 0x0003 || // BSRF
         (inst & 0xF0FF) == 0x400B)   // JSR
      {
         // Set breakpoint after at PC + 4
         context->stepOverOut.callBack = func;
         context->stepOverOut.type = SH2ST_STEPOVER;
         context->stepOverOut.enabled = 1;
         context->stepOverOut.address = context->regs.PC+4;
         return 1;
      }
      else
      {
         // Execute 1 instruction instead
         SH2Exec(context, 1);

         // Sometimes it doesn't always execute one instruction,
         // let's make sure it did
         if (tmp == SH2Core->GetPC(context))
            SH2Exec(context, 1);
      }
   }
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2StepOut(SH2_struct *context, void (*func)(void *, u32, void *))
{
   if (SH2Core)
   {
      context->stepOverOut.callBack = func;
      context->stepOverOut.type = SH2ST_STEPOUT;
      context->stepOverOut.enabled = 1;
      context->stepOverOut.address = 0;
   }
}

//////////////////////////////////////////////////////////////////////////////

int SH2TrackInfLoopInit(SH2_struct *context)
{
   context->trackInfLoop.maxNum = 100;
   if ((context->trackInfLoop.match = calloc(context->trackInfLoop.maxNum, sizeof(tilInfo_struct))) == NULL)
      return -1;

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2TrackInfLoopDeInit(SH2_struct *context)
{
   if (context->trackInfLoop.match)
      free(context->trackInfLoop.match);
}

//////////////////////////////////////////////////////////////////////////////

void SH2TrackInfLoopStart(SH2_struct *context)
{
   context->trackInfLoop.enabled = 1;
}

//////////////////////////////////////////////////////////////////////////////

void SH2TrackInfLoopStop(SH2_struct *context)
{
   context->trackInfLoop.enabled = 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2TrackInfLoopClear(SH2_struct *context)
{
   memset(context->trackInfLoop.match, 0, sizeof(tilInfo_struct) * context->trackInfLoop.maxNum);
   context->trackInfLoop.num = 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2GetRegisters(SH2_struct *context, sh2regs_struct * r)
{
   if (r != NULL) {
      SH2Core->GetRegisters(context, r);
   }
}

//////////////////////////////////////////////////////////////////////////////

void SH2SetRegisters(SH2_struct *context, sh2regs_struct * r)
{
   if (r != NULL) {
      SH2Core->SetRegisters(context, r);
   }
}

//////////////////////////////////////////////////////////////////////////////

void SH2WriteNotify(u32 start, u32 length) {
   if (SH2Core->WriteNotify)
      SH2Core->WriteNotify(start, length);
}

//////////////////////////////////////////////////////////////////////////////

void SH2SetBreakpointCallBack(SH2_struct *context, void (*func)(void *, u32, void *), void *userdata) {
   context->bp.BreakpointCallBack = func;
   context->bp.BreakpointUserData = userdata;
}

//////////////////////////////////////////////////////////////////////////////

int SH2AddCodeBreakpoint(SH2_struct *context, u32 addr) {
   int i;

   if (context->bp.numcodebreakpoints < MAX_BREAKPOINTS) {
      // Make sure it isn't already on the list
      for (i = 0; i < context->bp.numcodebreakpoints; i++)
      {
         if (addr == context->bp.codebreakpoint[i].addr)
            return -1;
      }

      context->bp.codebreakpoint[context->bp.numcodebreakpoints].addr = addr;
      context->bp.numcodebreakpoints++;

      return 0;
   }

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

static void SH2SortCodeBreakpoints(SH2_struct *context) {
   int i, i2;
   u32 tmp;

   for (i = 0; i < (MAX_BREAKPOINTS-1); i++)
   {
      for (i2 = i+1; i2 < MAX_BREAKPOINTS; i2++)
      {
         if (context->bp.codebreakpoint[i].addr == 0xFFFFFFFF &&
             context->bp.codebreakpoint[i2].addr != 0xFFFFFFFF)
         {
            tmp = context->bp.codebreakpoint[i].addr;
            context->bp.codebreakpoint[i].addr = context->bp.codebreakpoint[i2].addr;
            context->bp.codebreakpoint[i2].addr = tmp;
         }
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

int SH2DelCodeBreakpoint(SH2_struct *context, u32 addr) {
   int i, i2;

   LOG("Deleting breakpoint %08X...\n", addr);

   if (context->bp.numcodebreakpoints > 0) {
      for (i = 0; i < context->bp.numcodebreakpoints; i++) {
         if (context->bp.codebreakpoint[i].addr == addr)
         {
            context->bp.codebreakpoint[i].addr = 0xFFFFFFFF;
            SH2SortCodeBreakpoints(context);
            context->bp.numcodebreakpoints--;

            LOG("Remaining breakpoints: \n");

            for (i2 = 0; i2 < context->bp.numcodebreakpoints; i2++)
            {
               LOG("%08X", context->bp.codebreakpoint[i2].addr);
            }

            return 0;
         }
      }
   }

   LOG("Failed deleting breakpoint\n");

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

codebreakpoint_struct *SH2GetBreakpointList(SH2_struct *context) {
   return context->bp.codebreakpoint;
}

//////////////////////////////////////////////////////////////////////////////

void SH2ClearCodeBreakpoints(SH2_struct *context) {
   int i;
   for (i = 0; i < MAX_BREAKPOINTS; i++) {
      context->bp.codebreakpoint[i].addr = 0xFFFFFFFF;
   }

   context->bp.numcodebreakpoints = 0;
}

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL SH2MemoryBreakpointReadByte(u32 addr) {
   int i;

   for (i = 0; i < CurrentSH2->bp.nummemorybreakpoints; i++)
   {
      if (CurrentSH2->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (CurrentSH2->bp.BreakpointCallBack && CurrentSH2->bp.inbreakpoint == 0)
         {
            CurrentSH2->bp.inbreakpoint = 1;
			SH2DumpHistory(CurrentSH2);
            CurrentSH2->bp.BreakpointCallBack(CurrentSH2, 0, CurrentSH2->bp.BreakpointUserData);
            CurrentSH2->bp.inbreakpoint = 0;
         }

         return CurrentSH2->bp.memorybreakpoint[i].oldreadbyte(addr);
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < MSH2->bp.nummemorybreakpoints; i++)
   {
      if (((MSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return MSH2->bp.memorybreakpoint[i].oldreadbyte(addr);
   }
   for (i = 0; i < SSH2->bp.nummemorybreakpoints; i++)
   {
      if (((SSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return SSH2->bp.memorybreakpoint[i].oldreadbyte(addr);
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL SH2MemoryBreakpointReadWord(u32 addr) {
   int i;

   for (i = 0; i < CurrentSH2->bp.nummemorybreakpoints; i++)
   {
      if (CurrentSH2->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (CurrentSH2->bp.BreakpointCallBack && CurrentSH2->bp.inbreakpoint == 0)
         {
            CurrentSH2->bp.inbreakpoint = 1;
			SH2DumpHistory(CurrentSH2);
            CurrentSH2->bp.BreakpointCallBack(CurrentSH2, 0, CurrentSH2->bp.BreakpointUserData);
            CurrentSH2->bp.inbreakpoint = 0;
         }

         return CurrentSH2->bp.memorybreakpoint[i].oldreadword(addr);
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < MSH2->bp.nummemorybreakpoints; i++)
   {
      if (((MSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return MSH2->bp.memorybreakpoint[i].oldreadword(addr);
   }
   for (i = 0; i < SSH2->bp.nummemorybreakpoints; i++)
   {
      if (((SSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return SSH2->bp.memorybreakpoint[i].oldreadword(addr);
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL SH2MemoryBreakpointReadLong(u32 addr) {
   int i;

   for (i = 0; i < CurrentSH2->bp.nummemorybreakpoints; i++)
   {
      if (CurrentSH2->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (CurrentSH2->bp.BreakpointCallBack && CurrentSH2->bp.inbreakpoint == 0)
         {
            CurrentSH2->bp.inbreakpoint = 1;
			SH2DumpHistory(CurrentSH2);
            CurrentSH2->bp.BreakpointCallBack(CurrentSH2, 0, CurrentSH2->bp.BreakpointUserData);
            CurrentSH2->bp.inbreakpoint = 0;
         }

         return CurrentSH2->bp.memorybreakpoint[i].oldreadlong(addr);
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < MSH2->bp.nummemorybreakpoints; i++)
   {
      if (((MSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return MSH2->bp.memorybreakpoint[i].oldreadlong(addr);
   }
   for (i = 0; i < SSH2->bp.nummemorybreakpoints; i++)
   {
      if (((SSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return SSH2->bp.memorybreakpoint[i].oldreadlong(addr);
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL SH2MemoryBreakpointWriteByte(u32 addr, u8 val) {
   int i;

   for (i = 0; i < CurrentSH2->bp.nummemorybreakpoints; i++)
   {
      if (CurrentSH2->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (CurrentSH2->bp.BreakpointCallBack && CurrentSH2->bp.inbreakpoint == 0)
         {
            CurrentSH2->bp.inbreakpoint = 1;
			SH2DumpHistory(CurrentSH2);
            CurrentSH2->bp.BreakpointCallBack(CurrentSH2, 0, CurrentSH2->bp.BreakpointUserData);
            CurrentSH2->bp.inbreakpoint = 0;
         }

         CurrentSH2->bp.memorybreakpoint[i].oldwritebyte(addr, val);
         return;
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < MSH2->bp.nummemorybreakpoints; i++)
   {
      if (((MSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
      {
         MSH2->bp.memorybreakpoint[i].oldwritebyte(addr, val);
         return;
      }
   }
   for (i = 0; i < SSH2->bp.nummemorybreakpoints; i++)
   {
      if (((SSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
      {
         SSH2->bp.memorybreakpoint[i].oldwritebyte(addr, val);
         return;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL SH2MemoryBreakpointWriteWord(u32 addr, u16 val) {
   int i;

   for (i = 0; i < CurrentSH2->bp.nummemorybreakpoints; i++)
   {
      if (CurrentSH2->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (CurrentSH2->bp.BreakpointCallBack && CurrentSH2->bp.inbreakpoint == 0)
         {
            CurrentSH2->bp.inbreakpoint = 1;
			SH2DumpHistory(CurrentSH2);
            CurrentSH2->bp.BreakpointCallBack(CurrentSH2, 0, CurrentSH2->bp.BreakpointUserData);
            CurrentSH2->bp.inbreakpoint = 0;
         }

         CurrentSH2->bp.memorybreakpoint[i].oldwriteword(addr, val);
         return;
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < MSH2->bp.nummemorybreakpoints; i++)
   {
      if (((MSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
      {
         MSH2->bp.memorybreakpoint[i].oldwriteword(addr, val);
         return;
      }
   }
   for (i = 0; i < SSH2->bp.nummemorybreakpoints; i++)
   {
      if (((SSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
      {
         SSH2->bp.memorybreakpoint[i].oldwriteword(addr, val);
         return;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL SH2MemoryBreakpointWriteLong(u32 addr, u32 val) {
   int i;

   for (i = 0; i < CurrentSH2->bp.nummemorybreakpoints; i++)
   {
      if (CurrentSH2->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (CurrentSH2->bp.BreakpointCallBack && CurrentSH2->bp.inbreakpoint == 0)
         {
            CurrentSH2->bp.inbreakpoint = 1;
			SH2DumpHistory(CurrentSH2);
            CurrentSH2->bp.BreakpointCallBack(CurrentSH2, 0, CurrentSH2->bp.BreakpointUserData);
            CurrentSH2->bp.inbreakpoint = 0;
         }

         CurrentSH2->bp.memorybreakpoint[i].oldwritelong(addr, val);
         return;
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < MSH2->bp.nummemorybreakpoints; i++)
   {
      if (((MSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
      {
         MSH2->bp.memorybreakpoint[i].oldwritelong(addr, val);
         return;
      }
   }
   for (i = 0; i < SSH2->bp.nummemorybreakpoints; i++)
   {
      if (((SSH2->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
      {
         SSH2->bp.memorybreakpoint[i].oldwritelong(addr, val);
         return;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

static int CheckForMemoryBreakpointDupes(SH2_struct *context, u32 addr, u32 flag, int *which)
{
   int i;

   for (i = 0; i < context->bp.nummemorybreakpoints; i++)
   {
      if (((context->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) ==
          ((addr >> 16) & 0xFFF))
      {
         // See it actually was using the same operation flag
         if (context->bp.memorybreakpoint[i].flags & flag)
         {
            *which = i;
            return 1;
         }
      }                
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

int SH2AddMemoryBreakpoint(SH2_struct *context, u32 addr, u32 flags) {
   int which;
   int i;

   if (flags == 0)
      return -1;

   if (context->bp.nummemorybreakpoints < MAX_BREAKPOINTS) {
      // Only regular addresses are supported at this point(Sorry, no onchip!)
      switch (addr >> 29) {
         case 0x0:
         case 0x1:
         case 0x5:
            break;
         default:
            return -1;
      }

      addr &= 0x0FFFFFFF;

      // Make sure it isn't already on the list
      for (i = 0; i < context->bp.nummemorybreakpoints; i++)
      {
         if (addr == context->bp.memorybreakpoint[i].addr)
            return -1;
      }

      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].addr = addr;
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].flags = flags;

      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadbyte = ReadByteList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadword = ReadWordList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadlong = ReadLongList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwritebyte = WriteByteList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwriteword = WriteWordList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwritelong = WriteLongList[(addr >> 16) & 0xFFF];

      if (flags & BREAK_BYTEREAD)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_BYTEREAD, &which))
            ReadByteList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointReadByte;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadbyte = context->bp.memorybreakpoint[which].oldreadbyte;
      }

      if (flags & BREAK_WORDREAD)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_WORDREAD, &which))
            ReadWordList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointReadWord;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadword = context->bp.memorybreakpoint[which].oldreadword;
      }

      if (flags & BREAK_LONGREAD)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_LONGREAD, &which))
            ReadLongList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointReadLong;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadword = context->bp.memorybreakpoint[which].oldreadword;
      }

      if (flags & BREAK_BYTEWRITE)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_BYTEWRITE, &which))
            WriteByteList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointWriteByte;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwritebyte = context->bp.memorybreakpoint[which].oldwritebyte;
      }

      if (flags & BREAK_WORDWRITE)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_WORDWRITE, &which))
            WriteWordList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointWriteWord;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwriteword = context->bp.memorybreakpoint[which].oldwriteword;
      }

      if (flags & BREAK_LONGWRITE)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_LONGWRITE, &which))
            WriteLongList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointWriteLong;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwritelong = context->bp.memorybreakpoint[which].oldwritelong;
      }

      context->bp.nummemorybreakpoints++;

      return 0;
   }

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

static void SH2SortMemoryBreakpoints(SH2_struct *context) {
   int i, i2;
   memorybreakpoint_struct tmp;

   for (i = 0; i < (MAX_BREAKPOINTS-1); i++)
   {
      for (i2 = i+1; i2 < MAX_BREAKPOINTS; i2++)
      {
         if (context->bp.memorybreakpoint[i].addr == 0xFFFFFFFF &&
             context->bp.memorybreakpoint[i2].addr != 0xFFFFFFFF)
         {
            memcpy(&tmp, context->bp.memorybreakpoint+i, sizeof(memorybreakpoint_struct));
            memcpy(context->bp.memorybreakpoint+i, context->bp.memorybreakpoint+i2, sizeof(memorybreakpoint_struct));
            memcpy(context->bp.memorybreakpoint+i2, &tmp, sizeof(memorybreakpoint_struct));
         }
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

int SH2DelMemoryBreakpoint(SH2_struct *context, u32 addr) {
   int i, i2;

   if (context->bp.nummemorybreakpoints > 0) {
      for (i = 0; i < context->bp.nummemorybreakpoints; i++) {
         if (context->bp.memorybreakpoint[i].addr == addr)
         {
            // Remove memory access piggyback function to memory access function table

            // Make sure no other breakpoints need the breakpoint functions first
            for (i2 = 0; i2 < context->bp.nummemorybreakpoints; i2++)
            {
               if (((context->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) ==
                   ((context->bp.memorybreakpoint[i2].addr >> 16) & 0xFFF) &&
                   i != i2)
               {
                  // Clear the flags
                  context->bp.memorybreakpoint[i].flags &= ~context->bp.memorybreakpoint[i2].flags;
               }                
            }
            
            if (context->bp.memorybreakpoint[i].flags & BREAK_BYTEREAD)
               ReadByteList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldreadbyte;

            if (context->bp.memorybreakpoint[i].flags & BREAK_WORDREAD)
               ReadWordList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldreadword;

            if (context->bp.memorybreakpoint[i].flags & BREAK_LONGREAD)
               ReadLongList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldreadlong;

            if (context->bp.memorybreakpoint[i].flags & BREAK_BYTEWRITE)
               WriteByteList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldwritebyte;

            if (context->bp.memorybreakpoint[i].flags & BREAK_WORDWRITE)
               WriteWordList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldwriteword;

            if (context->bp.memorybreakpoint[i].flags & BREAK_LONGWRITE)
               WriteLongList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldwritelong;

            context->bp.memorybreakpoint[i].addr = 0xFFFFFFFF;
            SH2SortMemoryBreakpoints(context);
            context->bp.nummemorybreakpoints--;
            return 0;
         }
      }
   }

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

memorybreakpoint_struct *SH2GetMemoryBreakpointList(SH2_struct *context) {
   return context->bp.memorybreakpoint;
}

//////////////////////////////////////////////////////////////////////////////

void SH2ClearMemoryBreakpoints(SH2_struct *context) {
   int i;
   for (i = 0; i < MAX_BREAKPOINTS; i++)
   {
      context->bp.memorybreakpoint[i].addr = 0xFFFFFFFF;
      context->bp.memorybreakpoint[i].flags = 0;
      context->bp.memorybreakpoint[i].oldreadbyte = NULL;
      context->bp.memorybreakpoint[i].oldreadword = NULL;
      context->bp.memorybreakpoint[i].oldreadlong = NULL;
      context->bp.memorybreakpoint[i].oldwritebyte = NULL;
      context->bp.memorybreakpoint[i].oldwriteword = NULL;
      context->bp.memorybreakpoint[i].oldwritelong = NULL;
   }
   context->bp.nummemorybreakpoints = 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2HandleBackTrace(SH2_struct *context)
{
   u16 inst = context->instruction;
   if ((inst & 0xF000) == 0xB000 || // BSR 
      (inst & 0xF0FF) == 0x0003 || // BSRF
      (inst & 0xF0FF) == 0x400B)   // JSR
   {
      if (context->bt.numbacktrace < sizeof(context->bt.addr)/sizeof(u32))
      {
         context->bt.addr[context->bt.numbacktrace] = context->regs.PC;
         context->bt.numbacktrace++;
      }
   }
   else if (inst == 0x000B) // RTS
   {
      if (context->bt.numbacktrace > 0)
         context->bt.numbacktrace--;
   }
}

//////////////////////////////////////////////////////////////////////////////

u32 *SH2GetBacktraceList(SH2_struct *context, int *size)
{
   *size = context->bt.numbacktrace;
   return context->bt.addr;
}

//////////////////////////////////////////////////////////////////////////////

void SH2HandleStepOverOut(SH2_struct *context)
{
   if (context->stepOverOut.enabled)
   {
      switch ((int)context->stepOverOut.type)
      {
      case SH2ST_STEPOVER: // Step Over
         if (context->regs.PC == context->stepOverOut.address)
         {
            context->stepOverOut.enabled = 0;
            context->stepOverOut.callBack(context, context->regs.PC, (void *)context->stepOverOut.type);
         }
         break;
      case SH2ST_STEPOUT: // Step Out
         {
            u16 inst;

            if (context->stepOverOut.levels < 0 && context->regs.PC == context->regs.PR)
            {
               context->stepOverOut.enabled = 0;
               context->stepOverOut.callBack(context, context->regs.PC, (void *)context->stepOverOut.type);
               return;
            }

            inst = context->instruction;;

            if ((inst & 0xF000) == 0xB000 || // BSR 
               (inst & 0xF0FF) == 0x0003 || // BSRF
               (inst & 0xF0FF) == 0x400B)   // JSR
               context->stepOverOut.levels++;
            else if (inst == 0x000B || // RTS
                     inst == 0x002B)   // RTE
               context->stepOverOut.levels--;

            break;
         }
      default: break;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

void SH2HandleTrackInfLoop(SH2_struct *context)
{
   if (context->trackInfLoop.enabled)
   {
      // Look for specific bf/bt/bra instructions that branch to address < PC
      if ((context->instruction & 0x8B80) == 0x8B80 || // bf
          (context->instruction & 0x8F80) == 0x8F80 || // bf/s 
          (context->instruction & 0x8980) == 0x8980 || // bt
          (context->instruction & 0x8D80) == 0x8D80 || // bt/s 
          (context->instruction & 0xA800) == 0xA800)   // bra
      {
         int i;

         // See if it's already on match list
         for (i = 0; i < context->trackInfLoop.num; i++)
         {
            if (context->regs.PC == context->trackInfLoop.match[i].addr)
            {
               context->trackInfLoop.match[i].count++;
               return;
            }
         }

         if (context->trackInfLoop.num >= context->trackInfLoop.maxNum)
         {
            context->trackInfLoop.match = realloc(context->trackInfLoop.match, sizeof(tilInfo_struct) * (context->trackInfLoop.maxNum * 2));
            context->trackInfLoop.maxNum *= 2;
         }

         // Add new
         i=context->trackInfLoop.num;
         context->trackInfLoop.match[i].addr = context->regs.PC;
         context->trackInfLoop.match[i].count = 1;
         context->trackInfLoop.num++;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////
// Onchip specific
//////////////////////////////////////////////////////////////////////////////

void OnchipReset(SH2_struct *context) {
   context->onchip.SMR = 0x00;
   context->onchip.BRR = 0xFF;
   context->onchip.SCR = 0x00;
   context->onchip.TDR = 0xFF;
   context->onchip.SSR = 0x84;
   context->onchip.RDR = 0x00;
   context->onchip.TIER = 0x01;
   context->onchip.FTCSR = 0x00;
   context->onchip.FRC.all = 0x0000;
   context->onchip.OCRA = 0xFFFF;
   context->onchip.OCRB = 0xFFFF;
   context->onchip.TCR = 0x00;
   context->onchip.TOCR = 0xE0;
   context->onchip.FICR = 0x0000;
   context->onchip.IPRB = 0x0000;
   context->onchip.VCRA = 0x0000;
   context->onchip.VCRB = 0x0000;
   context->onchip.VCRC = 0x0000;
   context->onchip.VCRD = 0x0000;
   context->onchip.DRCR0 = 0x00;
   context->onchip.DRCR1 = 0x00;
   context->onchip.WTCSR = 0x18;
   context->onchip.WTCSRM = 0x0;
   context->onchip.WTCNT = 0x00;
   context->onchip.RSTCSR = 0x1F;
   context->onchip.SBYCR = 0x60;
   context->onchip.CCR = 0x00;
   context->onchip.ICR = 0x0000;
   context->onchip.IPRA = 0x0000;
   context->onchip.VCRWDT = 0x0000;
   context->onchip.DVCR = 0x00000000;
   context->onchip.VCRDIV = 0x00000000;
   context->onchip.BARA.all = 0x00000000;
   context->onchip.BAMRA.all = 0x00000000;
   context->onchip.BBRA = 0x0000;
   context->onchip.BARB.all = 0x00000000;
   context->onchip.BAMRB.all = 0x00000000;
   context->onchip.BDRB.all = 0x00000000;
   context->onchip.BDMRB.all = 0x00000000;
   context->onchip.BBRB = 0x0000;
   context->onchip.BRCR = 0x0000;
   context->onchip.CHCR0 = 0x00000000;
   context->onchip.CHCR1 = 0x00000000;
   context->onchip.DMAOR = 0x00000000;
   context->onchip.BCR1 &= 0x8000; // preserve MASTER bit
   context->onchip.BCR1 |= 0x03F0;
   context->onchip.BCR2 = 0x00FC;
   context->onchip.WCR = 0xAAFF;
   context->onchip.MCR = 0x0000;
   context->onchip.RTCSR = 0x0000;
   context->onchip.RTCNT = 0x0000;
   context->onchip.RTCOR = 0x0000;
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL OnchipReadByte(u32 addr) {
   
   //LOG("[%s] OnchipReadByte %08X\n", CurrentSH2->isslave?"SH2-S":"SH2-M", addr);

   switch(addr)
   {
      case 0x000:
//         LOG("Serial Mode Register read: %02X\n", CurrentSH2->onchip.SMR);
         return CurrentSH2->onchip.SMR;
      case 0x001:
//         LOG("Bit Rate Register read: %02X\n", CurrentSH2->onchip.BRR);
         return CurrentSH2->onchip.BRR;
      case 0x002:
//         LOG("Serial Control Register read: %02X\n", CurrentSH2->onchip.SCR);
         return CurrentSH2->onchip.SCR;
      case 0x003:
//         LOG("Transmit Data Register read: %02X\n", CurrentSH2->onchip.TDR);
         return CurrentSH2->onchip.TDR;
      case 0x004:
//         LOG("Serial Status Register read: %02X\n", CurrentSH2->onchip.SSR);

/*
         // if Receiver is enabled, clear SSR's TDRE bit, set SSR's RDRF and update RDR.

         if (CurrentSH2->onchip.SCR & 0x10)
         {
            CurrentSH2->onchip.RDR = SCIReceiveByte();
            CurrentSH2->onchip.SSR = (CurrentSH2->onchip.SSR & 0x7F) | 0x40;
         }
         // if Transmitter is enabled, clear SSR's RDRF bit, and set SSR's TDRE bit.
         else if (CurrentSH2->onchip.SCR & 0x20)
         {
            CurrentSH2->onchip.SSR = (CurrentSH2->onchip.SSR & 0xBF) | 0x80;
         }
*/
         return CurrentSH2->onchip.SSR;
      case 0x005:
//         LOG("Receive Data Register read: %02X PC = %08X\n", CurrentSH2->onchip.RDR, SH2Core->GetPC(CurrentSH2));
         return CurrentSH2->onchip.RDR;
      case 0x010:
         return CurrentSH2->onchip.TIER;
      case 0x011:
       // if (CurrentSH2->onchip.FTCSR & 0x80) { LOG("Read FTCSR = 0x80"); }
         CurrentSH2->frtFtcsrRead |= CurrentSH2->onchip.FTCSR;   /* [yabause] see the FTCSR write */
         return CurrentSH2->onchip.FTCSR;
      case 0x012:         
         return CurrentSH2->onchip.FRC.part.H;
      case 0x013:
         return CurrentSH2->onchip.FRC.part.L;
      case 0x014:
         if (!(CurrentSH2->onchip.TOCR & 0x10))
            return CurrentSH2->onchip.OCRA >> 8;
         else
            return CurrentSH2->onchip.OCRB >> 8;
      case 0x015:
         if (!(CurrentSH2->onchip.TOCR & 0x10))
            return CurrentSH2->onchip.OCRA & 0xFF;
         else
            return CurrentSH2->onchip.OCRB & 0xFF;
      case 0x016:
         return CurrentSH2->onchip.TCR;
      case 0x017:
         return CurrentSH2->onchip.TOCR;
      case 0x018:
         return CurrentSH2->onchip.FICR >> 8;
      case 0x019:
         return CurrentSH2->onchip.FICR & 0xFF;
      case 0x060:
         return CurrentSH2->onchip.IPRB >> 8;
      case 0x062:
         return CurrentSH2->onchip.VCRA >> 8;
      case 0x063:
         return CurrentSH2->onchip.VCRA & 0xFF;
      case 0x064:
         return CurrentSH2->onchip.VCRB >> 8;
      case 0x065:
         return CurrentSH2->onchip.VCRB & 0xFF;
      case 0x066:
         return CurrentSH2->onchip.VCRC >> 8;
      case 0x067:
         return CurrentSH2->onchip.VCRC & 0xFF;
      case 0x068:
         return CurrentSH2->onchip.VCRD >> 8;
      case 0x080:
         //CurrentSH2->onchip.WTCSR = 0;
        return CurrentSH2->onchip.WTCSR;// &0x18;
      case 0x081:
         return CurrentSH2->onchip.WTCNT;
      case 0x092:
         return CurrentSH2->onchip.CCR;
      case 0x0E0:
         return CurrentSH2->onchip.ICR >> 8;
      case 0x0E1:
         return CurrentSH2->onchip.ICR & 0xFF;
      case 0x0E2:
         return CurrentSH2->onchip.IPRA >> 8;
      case 0x0E3:
         return CurrentSH2->onchip.IPRA & 0xFF;
      case 0x0E4:
         return CurrentSH2->onchip.VCRWDT >> 8;
      case 0x0E5:
         return CurrentSH2->onchip.VCRWDT & 0xFF;
      default:
         LOG("Unhandled Onchip byte read %08X\n", (int)addr);
         break;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL OnchipReadWord(u32 addr) {

   //LOG("[%s] OnchipReadWord %08X\n", CurrentSH2->isslave?"SH2-S":"SH2-M", addr);
         
   switch(addr)
   {
      case 0x012:         
         return CurrentSH2->onchip.FRC.all;      
      case 0x014:
         if (!(CurrentSH2->onchip.TOCR & 0x10))
            return CurrentSH2->onchip.OCRA;
         else
            return CurrentSH2->onchip.OCRB;
      case 0x060:
         return CurrentSH2->onchip.IPRB;
      case 0x062:
         return CurrentSH2->onchip.VCRA;
      case 0x064:
         return CurrentSH2->onchip.VCRB;
      case 0x066:
         return CurrentSH2->onchip.VCRC;
      case 0x068:
         return CurrentSH2->onchip.VCRD;
      case 0x0E0:
         return CurrentSH2->onchip.ICR;
      case 0x0E2:
         return CurrentSH2->onchip.IPRA;
      case 0x0E4:
         return CurrentSH2->onchip.VCRWDT;
      case 0x1E2: // real BCR1 register is located at 0x1E2-0x1E3; Sega Rally OK
         return CurrentSH2->onchip.BCR1;
      case 0x1E6:
         return CurrentSH2->onchip.BCR2;
      case 0x1EA:
         return CurrentSH2->onchip.WCR;
      case 0x1EE:
         return CurrentSH2->onchip.MCR;
      case 0x1F2:
         return CurrentSH2->onchip.RTCSR;
      case 0x1F6:
         return CurrentSH2->onchip.RTCNT;
      case 0x1FA:
         return CurrentSH2->onchip.RTCOR;
      case 0x092:
        return CurrentSH2->onchip.CCR;
      default:
         LOG("Unhandled Onchip word read %08X\n", (int)addr);
         return 0;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL OnchipReadLong(u32 addr) {

   //LOG("[%s] OnchipReadLong %08X@%08X", CurrentSH2->isslave?"SH2-S":"SH2-M", addr, CurrentSH2->regs.PC );
   
   switch(addr)
   {
      case 0x100:
      case 0x120:
         return CurrentSH2->onchip.DVSR;
      case 0x104: // DVDNT
      case 0x124:
         return CurrentSH2->onchip.DVDNTL;
      case 0x108:
      case 0x128:
         return CurrentSH2->onchip.DVCR;
      case 0x10C:
      case 0x12C:
         return CurrentSH2->onchip.VCRDIV;
      case 0x110:
      case 0x130:
         return CurrentSH2->onchip.DVDNTH;
      case 0x114:
      case 0x134:
         return CurrentSH2->onchip.DVDNTL;
      case 0x118: // Acts as a separate register, but is set to the same value
      case 0x138: // as DVDNTH after division
         return CurrentSH2->onchip.DVDNTUH;
      case 0x11C: // Acts as a separate register, but is set to the same value
      case 0x13C: // as DVDNTL after division
         return CurrentSH2->onchip.DVDNTUL;
      case 0x180:
         return CurrentSH2->onchip.SAR0;
      case 0x184:
         return CurrentSH2->onchip.DAR0;
      case 0x188:
         return CurrentSH2->onchip.TCR0;
      case 0x18C:
         DmaPollDrive(CurrentSH2->onchip.CHCR0);
         CurrentSH2->onchip.CHCR0M = 0;
         return CurrentSH2->onchip.CHCR0;
      case 0x190:
         return CurrentSH2->onchip.SAR1;
      case 0x194:
         return CurrentSH2->onchip.DAR1;
      case 0x198:
         return CurrentSH2->onchip.TCR1;
      case 0x19C:
         DmaPollDrive(CurrentSH2->onchip.CHCR1);
          CurrentSH2->onchip.CHCR1M = 0;
         return CurrentSH2->onchip.CHCR1;
      case 0x1A0:
         return CurrentSH2->onchip.VCRDMA0;
      case 0x1A8:
         return CurrentSH2->onchip.VCRDMA1;
      case 0x1B0:
         return CurrentSH2->onchip.DMAOR;
      case 0x1E0:
         return CurrentSH2->onchip.BCR1;
      case 0x1E4:
         return CurrentSH2->onchip.BCR2;
      case 0x1E8:
         return CurrentSH2->onchip.WCR;
      case 0x1EC:
         return CurrentSH2->onchip.MCR;
      case 0x1F0:
         return CurrentSH2->onchip.RTCSR;
      case 0x1F4:
         return CurrentSH2->onchip.RTCNT;
      case 0x1F8:
         return CurrentSH2->onchip.RTCOR;
      default:
         LOG("Unhandled Onchip long read %08X\n", (int)addr);
         return 0;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////


void FASTCALL OnchipWriteByte(u32 addr, u8 val) {
   switch(addr) {
      case 0x000:
//         LOG("Serial Mode Register write: %02X\n", val);
         CurrentSH2->onchip.SMR = val;
         return;
      case 0x001:
//         LOG("Bit Rate Register write: %02X\n", val);
         CurrentSH2->onchip.BRR = val;
         return;
      case 0x002:
//         LOG("Serial Control Register write: %02X\n", val);

         // If Transmitter is getting disabled, set TDRE
         if (!(val & 0x20))
            CurrentSH2->onchip.SSR |= 0x80;

         CurrentSH2->onchip.SCR = val;
         return;
      case 0x003:
//         LOG("Transmit Data Register write: %02X. PC = %08X\n", val, SH2Core->GetPC(CurrentSH2));
         CurrentSH2->onchip.TDR = val;
         return;
      case 0x004:
//         LOG("Serial Status Register write: %02X\n", val);
         
         if (CurrentSH2->onchip.SCR & 0x20)
         {
            // Transmitter Mode

            // If the TDRE bit cleared, let's do a transfer
            if (!(val & 0x80))
               SCITransmitByte(CurrentSH2->onchip.TDR);

            // Generate an interrupt if need be here
         }
         return;
      case 0x010:
        
         CurrentSH2->onchip.TIER = (val & 0x8E) | 0x1;
         if ((val & 0x80) && (CurrentSH2 == SSH2) && (SSH2->onchip.FTCSR & 0x80)){
            SSH2->frtIcIntOwed = 1;
            SH2SendInterrupt(SSH2, (SSH2->onchip.VCRC >> 8) & 0x7F, (SSH2->onchip.IPRB >> 8) & 0xF);
         }

         if ((val & 0x80) && (CurrentSH2 == MSH2) && (MSH2->onchip.FTCSR & 0x80)){
           MSH2->frtIcIntOwed = 1;
           SH2SendInterrupt(MSH2, (MSH2->onchip.VCRC >> 8) & 0x7F, (MSH2->onchip.IPRB >> 8) & 0xF);
         }
         return;
      case 0x011:
         /* [yabause] A flag is cleared only by writing 0 after it was read as 1 (SH7604 manual): the old code
            cleared any flag written as 0. Burning Rangers' slave reads FTCSR (ICF 0), the master rings the
            doorbell (ICF 1) and the slave then writes 0: the new ICF was lost, the slave went to sleep with
            four jobs posted and the job slots stayed busy for good, so the master stopped handing work to
            the slave, ran out of VDP1 command space and dropped the far walls and the ceiling. */
         {
            const u8 rd = CurrentSH2->frtFtcsrRead & 0x8E;
            CurrentSH2->onchip.FTCSR = (u8)((CurrentSH2->onchip.FTCSR & 0x8E & ~(rd & ~val)) | (val & 0x1));
            CurrentSH2->frtFtcsrRead = 0;
         }
         /* If this clear swallows an ICF behind which a banked (newer) edge
            is hidden, set ICF again and re-raise the interrupt if needed. */
         if (!(CurrentSH2->onchip.FTCSR & 0x80) && CurrentSH2->frtIcMergedEdges > 0) {
            CurrentSH2->frtIcMergedEdges--;
            CurrentSH2->onchip.FTCSR |= 0x80;
            CurrentSH2->frtIcIntOwed = 1;
            if (CurrentSH2->onchip.TIER & 0x80)
               SH2SendInterrupt(CurrentSH2, (CurrentSH2->onchip.VCRC >> 8) & 0x7F, (CurrentSH2->onchip.IPRB >> 8) & 0xF);
         } else if (!(CurrentSH2->onchip.FTCSR & 0x80)) {
            // ICF retired with an empty bank: the next ICF must come from a
            // new edge.
            CurrentSH2->frtIcIntOwed = 0;
         }
/*
         if( (CurrentSH2->onchip.FTCSR & 0x80) == 0x00 ){
           if (CurrentSH2->depth < 4) {
             CurrentSH2->depth++;
             SH2_struct * tmpCurrentSH2 = CurrentSH2;
             if (CurrentSH2->isslave) {
               //SH2Exec(MSH2, 1);
             }
             else {
               //SH2Exec(SSH2, 1);
             }
             CurrentSH2 = tmpCurrentSH2;
             CurrentSH2->depth--;
           }
         }
*/
         //LOG("Write FTCSR = %X\n", CurrentSH2->onchip.FTCSR);
         return;
      case 0x012:
         CurrentSH2->onchip.FRC.part.H = val;
         return;
      case 0x013:
         CurrentSH2->onchip.FRC.part.L = val;
         return;
      case 0x014:
         if (!(CurrentSH2->onchip.TOCR & 0x10))
            CurrentSH2->onchip.OCRA = (val << 8) | (CurrentSH2->onchip.OCRA & 0xFF);
         else                  
            CurrentSH2->onchip.OCRB = (val << 8) | (CurrentSH2->onchip.OCRB & 0xFF);
         return;
      case 0x015:
         if (!(CurrentSH2->onchip.TOCR & 0x10))
            CurrentSH2->onchip.OCRA = (CurrentSH2->onchip.OCRA & 0xFF00) | val;
         else
            CurrentSH2->onchip.OCRB = (CurrentSH2->onchip.OCRB & 0xFF00) | val;
         return;
      case 0x016:
         CurrentSH2->onchip.TCR = val & 0x83;

         switch (val & 3)
         {
            case 0:
               CurrentSH2->frc.shift = 3;
               break;
            case 1:
               CurrentSH2->frc.shift = 5;
               break;
            case 2:
               CurrentSH2->frc.shift = 7;
               break;
            case 3:
               LOG("FRT external input clock not implemented.\n");
               break;
         }
         return;
      case 0x017:
         CurrentSH2->onchip.TOCR = 0xE0 | (val & 0x13);
         return;
      case 0x060:
         CurrentSH2->onchip.IPRB = (val << 8);
         return;
      case 0x061:
         return;
      case 0x062:
         CurrentSH2->onchip.VCRA = ((val & 0x7F) << 8) | (CurrentSH2->onchip.VCRA & 0x00FF);
         return;
      case 0x063:
         CurrentSH2->onchip.VCRA = (CurrentSH2->onchip.VCRA & 0xFF00) | (val & 0x7F);
         return;
      case 0x064:
         CurrentSH2->onchip.VCRB = ((val & 0x7F) << 8) | (CurrentSH2->onchip.VCRB & 0x00FF);
         return;
      case 0x065:
         CurrentSH2->onchip.VCRB = (CurrentSH2->onchip.VCRB & 0xFF00) | (val & 0x7F);
         return;
      case 0x066:
         CurrentSH2->onchip.VCRC = ((val & 0x7F) << 8) | (CurrentSH2->onchip.VCRC & 0x00FF);
         return;
      case 0x067:
         CurrentSH2->onchip.VCRC = (CurrentSH2->onchip.VCRC & 0xFF00) | (val & 0x7F);
         return;
      case 0x068:
         CurrentSH2->onchip.VCRD = (val & 0x7F) << 8;
         return;
      case 0x069:
         return;
      case 0x071:
         CurrentSH2->onchip.DRCR0 = val & 0x3;
         return;
      case 0x072:
         CurrentSH2->onchip.DRCR1 = val & 0x3;
         return;
      case 0x091:
         CurrentSH2->onchip.SBYCR = val & 0xDF;
         return;
      case 0x092:
         CurrentSH2->onchip.CCR = val & 0xCF;
         if (val & 0x10) SH2DCachePurgeAll(CurrentSH2);   /* [yabause] CCR.CP: purge the data cache */
		 if (val & 0x10){
			 cache_clear(&CurrentSH2->onchip.cache);
		 }
		 if ( (CurrentSH2->onchip.CCR & 0x01)  ){
			 cache_enable(&CurrentSH2->onchip.cache);
		 }
		 else{
			 cache_disable(&CurrentSH2->onchip.cache);
		 }
         return;
      case 0x0E0:
         CurrentSH2->onchip.ICR = ((val & 0x1) << 8) | (CurrentSH2->onchip.ICR & 0xFEFF);
         return;
      case 0x0E1:
         CurrentSH2->onchip.ICR = (CurrentSH2->onchip.ICR & 0xFFFE) | (val & 0x1);
         return;
      case 0x0E2:
         CurrentSH2->onchip.IPRA = (val << 8) | (CurrentSH2->onchip.IPRA & 0x00FF);
         return;
      case 0x0E3:
         CurrentSH2->onchip.IPRA = (CurrentSH2->onchip.IPRA & 0xFF00) | (val & 0xF0);
         return;
      case 0x0E4:
         CurrentSH2->onchip.VCRWDT = ((val & 0x7F) << 8) | (CurrentSH2->onchip.VCRWDT & 0x00FF);
         return;
      case 0x0E5:
         CurrentSH2->onchip.VCRWDT = (CurrentSH2->onchip.VCRWDT & 0xFF00) | (val & 0x7F);
         return;
      default:
         LOG("Unhandled Onchip byte write %08X\n", (int)addr);
   }
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL OnchipWriteWord(u32 addr, u16 val) {
   switch(addr)
   {
      case 0x060:
         CurrentSH2->onchip.IPRB = val & 0xFF00;
         return;
      case 0x062:
         CurrentSH2->onchip.VCRA = val & 0x7F7F;
         return;
      case 0x064:
         CurrentSH2->onchip.VCRB = val & 0x7F7F;
         return;
      case 0x066:
         CurrentSH2->onchip.VCRC = val & 0x7F7F;
         return;
      case 0x068:
         CurrentSH2->onchip.VCRD = val & 0x7F7F;
         return;
      case 0x080:
         // This and RSTCSR have got to be the most wackiest register
         // mappings I've ever seen

         if (val >> 8 == 0xA5)
         {
            // WTCSR
            switch (val & 7)
            {
               case 0:
                  CurrentSH2->wdt.shift = 1;
                  break;
               case 1:
                  CurrentSH2->wdt.shift = 6;
                  break;
               case 2:
                  CurrentSH2->wdt.shift = 7;
                  break;
               case 3:
                  CurrentSH2->wdt.shift = 8;
                  break;
               case 4:
                  CurrentSH2->wdt.shift = 9;
                  break;
               case 5:
                  CurrentSH2->wdt.shift = 10;
                  break;
               case 6:
                  CurrentSH2->wdt.shift = 12;
                  break;
               case 7:
                  CurrentSH2->wdt.shift = 13;
                  break;
            }

            CurrentSH2->wdt.isenable = (val & 0x20);
            CurrentSH2->wdt.isinterval = (~val & 0x40);

            //CurrentSH2->onchip.WTCSR = (u8)(val | 0x18);

            CurrentSH2->onchip.WTCSR = (CurrentSH2->onchip.WTCSR & (CurrentSH2->onchip.WTCSRM | val) & 0x80) | (val & 0x67);
            CurrentSH2->onchip.WTCSR &= ~0x80;
            if(CurrentSH2->onchip.WTCSR & 0x20){
               CurrentSH2->onchip.SBYCR &= 0x7F;
            }else {
               CurrentSH2->onchip.WTCSR &= ~0x80;
               CurrentSH2->onchip.WTCNT = 0;
            }

         }
         else if (val >> 8 == 0x5A)
         {
            // WTCNT
            if(CurrentSH2->onchip.WTCSR & 0x20)
               CurrentSH2->onchip.WTCNT = (u8)val;
         }
         return;
      case 0x082:
         if (val == 0xA500)
            // clear WOVF bit
            CurrentSH2->onchip.RSTCSR &= 0x7F;
         else if (val >> 8 == 0x5A)
            // RSTE and RSTS bits
            CurrentSH2->onchip.RSTCSR = (CurrentSH2->onchip.RSTCSR & 0x80) | (val & 0x60) | 0x1F;
         return;
      case 0x092:
         CurrentSH2->onchip.CCR = val & 0xCF;
         if (val & 0x10) SH2DCachePurgeAll(CurrentSH2);   /* [yabause] CCR.CP: purge the data cache */
		 if (val&0x10){
			 cache_clear( &CurrentSH2->onchip.cache );
		 }
		 if ((CurrentSH2->onchip.CCR & 0x01)){
			 cache_enable(&CurrentSH2->onchip.cache);
		 }
		 else{
			 cache_disable(&CurrentSH2->onchip.cache);
		 }
         return;
      case 0x0E0:
         CurrentSH2->onchip.ICR = val & 0x0101;
         return;
      case 0x0E2:
         CurrentSH2->onchip.IPRA = val & 0xFFF0;
         return;
      case 0x0E4:
      case 0x0E5:
         CurrentSH2->onchip.VCRWDT = val & 0x7F7F;
         return;
      case 0x108:
      case 0x128:
         CurrentSH2->onchip.DVCR = val & 0x3;
         return;
      case 0x148:
         CurrentSH2->onchip.BBRA = val & 0xFF;
         return;
      case 0x178:
         CurrentSH2->onchip.BRCR = val & 0xF4DC;
         return;
      default:
         LOG("Unhandled Onchip word write %08X(%04X)\n", (int)addr, val);
         return;
   }
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL OnchipWriteLong(u32 addr, u32 val)  {
   switch (addr)
   {
   case 0x010:
     CurrentSH2->onchip.TIER = (val & 0x8E) | 0x1;
     break;
   case 0x060:
     CurrentSH2->onchip.IPRB = val & 0xFF00;
     break;
      case 0x100:
      case 0x120:
         CurrentSH2->onchip.DVSR = val;
         return;
      case 0x104: // 32-bit / 32-bit divide operation
      case 0x124:
      {
         s32 divisor = (s32) CurrentSH2->onchip.DVSR;
         if (divisor == 0)
         {
            // Regardless of what DVDNTL is set to, the top 3 bits
            // are used to create the new DVDNTH value
            if (val & 0x80000000)
            {
               CurrentSH2->onchip.DVDNTL = 0x80000000;
               CurrentSH2->onchip.DVDNTH = 0xFFFFFFFC | ((val >> 29) & 0x3);
            }
            else
            {
               CurrentSH2->onchip.DVDNTL = 0x7FFFFFFF;
               CurrentSH2->onchip.DVDNTH = 0 | (val >> 29);
            }
            CurrentSH2->onchip.DVDNTUL = CurrentSH2->onchip.DVDNTL;
            CurrentSH2->onchip.DVDNTUH = CurrentSH2->onchip.DVDNTH;
            CurrentSH2->onchip.DVCR |= 1;

            if (CurrentSH2->onchip.DVCR & 0x2)
               SH2SendInterrupt(CurrentSH2, CurrentSH2->onchip.VCRDIV & 0x7F, (CurrentSH2->onchip.IPRA >> 12) & 0xF);
         }
         else
         {
            s32 quotient = ((s32) val) / divisor;
            s32 remainder = ((s32) val) % divisor;
            CurrentSH2->onchip.DVDNTL = quotient;
            CurrentSH2->onchip.DVDNTUL = quotient;
            CurrentSH2->onchip.DVDNTH = remainder;
            CurrentSH2->onchip.DVDNTUH = remainder;
         }
         return;
      }
      case 0x108:
      case 0x128:
         CurrentSH2->onchip.DVCR = val & 0x3;
         return;
      case 0x10C:
      case 0x12C:
         CurrentSH2->onchip.VCRDIV = val & 0xFFFF;
         return;
      case 0x110:
      case 0x130:
         CurrentSH2->onchip.DVDNTH = val;
         return;
      case 0x114:
      case 0x134: { // 64-bit / 32-bit divide operation
         s32 divisor = (s32) CurrentSH2->onchip.DVSR;
         s64 dividend = CurrentSH2->onchip.DVDNTH;
         dividend <<= 32;
         dividend |= val;

         if (divisor == 0)
         {
            if (CurrentSH2->onchip.DVDNTH & 0x80000000)
            {
               CurrentSH2->onchip.DVDNTL = 0x80000000;
               CurrentSH2->onchip.DVDNTH = CurrentSH2->onchip.DVDNTH << 3; // fix me
            }
            else
            {
               CurrentSH2->onchip.DVDNTL = 0x7FFFFFFF;
               CurrentSH2->onchip.DVDNTH = CurrentSH2->onchip.DVDNTH << 3; // fix me
            }

            CurrentSH2->onchip.DVDNTUL = CurrentSH2->onchip.DVDNTL;
            CurrentSH2->onchip.DVDNTUH = CurrentSH2->onchip.DVDNTH;
            CurrentSH2->onchip.DVCR |= 1;

            if (CurrentSH2->onchip.DVCR & 0x2)
               SH2SendInterrupt(CurrentSH2, CurrentSH2->onchip.VCRDIV & 0x7F, (CurrentSH2->onchip.IPRA >> 12) & 0xF);
         }
         else
         {
            s64 quotient = dividend / divisor;
            s32 remainder = dividend % divisor;
            /* Edge cases (Ymir): +2^31 with negative divisor and zero remainder is valid
               (0x80000000); quotients in [-2^32, -2^31-1], and -2^31 with a negative
               divisor, overflow. */
            int div_edge = 0;
            if (quotient == 0x80000000LL && divisor < 0 && remainder == 0) div_edge = 1;
            else if (quotient < -0x80000000LL && (s32)(quotient >> 32) >= -1) div_edge = 2;
            else if (quotient == -0x80000000LL && divisor < 0) div_edge = 2;

            if (div_edge == 1)
            {
               CurrentSH2->onchip.DVDNTL = 0x80000000;
               CurrentSH2->onchip.DVDNTH = remainder;
            }
            else if (div_edge == 2)
            {
               CurrentSH2->onchip.DVCR |= 1;
               CurrentSH2->onchip.DVDNTL = 0x80000000;
               CurrentSH2->onchip.DVDNTH = 0xFFFFFFFE; // same as the < -1 branch below
               if (CurrentSH2->onchip.DVCR & 0x2)
                  SH2SendInterrupt(CurrentSH2, CurrentSH2->onchip.VCRDIV & 0x7F, (CurrentSH2->onchip.IPRA >> 12) & 0xF);
            }
            else if (quotient > 0x7FFFFFFF)
            {
               CurrentSH2->onchip.DVCR |= 1;
               CurrentSH2->onchip.DVDNTL = 0x7FFFFFFF;
               CurrentSH2->onchip.DVDNTH = 0xFFFFFFFE; // fix me

               if (CurrentSH2->onchip.DVCR & 0x2)
                  SH2SendInterrupt(CurrentSH2, CurrentSH2->onchip.VCRDIV & 0x7F, (CurrentSH2->onchip.IPRA >> 12) & 0xF);
            }
            else if ((s32)(quotient >> 32) < -1)
            {
               CurrentSH2->onchip.DVCR |= 1;
               CurrentSH2->onchip.DVDNTL = 0x80000000;
               CurrentSH2->onchip.DVDNTH = 0xFFFFFFFE; // fix me

               if (CurrentSH2->onchip.DVCR & 0x2)
                  SH2SendInterrupt(CurrentSH2, CurrentSH2->onchip.VCRDIV & 0x7F, (CurrentSH2->onchip.IPRA >> 12) & 0xF);
            }
            else
            {
               CurrentSH2->onchip.DVDNTL = quotient;
               CurrentSH2->onchip.DVDNTH = remainder;
            }

            CurrentSH2->onchip.DVDNTUL = CurrentSH2->onchip.DVDNTL;
            CurrentSH2->onchip.DVDNTUH = CurrentSH2->onchip.DVDNTH;
         }
         return;
      }
      case 0x118:
      case 0x138:
         CurrentSH2->onchip.DVDNTUH = val;
         return;
      case 0x11C:
      case 0x13C:
         CurrentSH2->onchip.DVDNTUL = val;
         return;
      case 0x140:
         CurrentSH2->onchip.BARA.all = val;         
         return;
      case 0x144:
         CurrentSH2->onchip.BAMRA.all = val;         
         return;
      case 0x180:
         CurrentSH2->onchip.SAR0 = val;
         return;
      case 0x184:
         CurrentSH2->onchip.DAR0 = val;
         return;
      case 0x188:
         CurrentSH2->onchip.TCR0 = val & 0xFFFFFF;
         return;
      case 0x18C:
        if (CurrentSH2->onchip.TCR0 != 0) {
          DMAProc(0x7FFFFFFF);
        }
         {
           u32 te_old = CurrentSH2->onchip.CHCR0;   /* remember the old value */
           CurrentSH2->onchip.CHCR0 = val & 0xFFFF;
           /* TE is cleared only if TE=1 was read before, so the old value counts */
           CurrentSH2->onchip.CHCR0 = (val & ~2) | (te_old & (val | CurrentSH2->onchip.CHCR0M) & 2);
         }

         // If the DMAOR DME bit is set and AE and NMIF bits are cleared,
         // and CHCR's DE bit is set and TE bit is cleared,
         // do a dma transfer
         if ((CurrentSH2->onchip.DMAOR & 7) == 1 && (CurrentSH2->onchip.CHCR0 & 0x3) == 1) {

           CurrentSH2->dma_ch0.copy_clock = 0;

           LOG("[%s] DMA %d CHCR Write: CHCR=0x%04x(type=%d) SAR=0x%08x DAR=0x%08x TCR=0x%04x\n", CurrentSH2->isslave ? "SH2-S" : "SH2-M", 0,
             CurrentSH2->onchip.CHCR0,
             (CurrentSH2->onchip.CHCR0 & 0x0C00) >> 10,
             CurrentSH2->onchip.SAR0,
             CurrentSH2->onchip.DAR0,
             CurrentSH2->onchip.TCR0);

           DMAExec();
         }
         return;
      case 0x190:
         CurrentSH2->onchip.SAR1 = val;
         return;
      case 0x194:
         CurrentSH2->onchip.DAR1 = val;
         return;
      case 0x198:
         CurrentSH2->onchip.TCR1 = val & 0xFFFFFF;
         return;
      case 0x19C:
        if (CurrentSH2->onchip.TCR1 != 0) {
          DMAProc(0x7FFFFFFF);
        }
         {
           u32 te_old = CurrentSH2->onchip.CHCR1;   /* remember the old value */
           CurrentSH2->onchip.CHCR1 = val & 0xFFFF;
           /* TE is cleared only if TE=1 was read before, so the old value counts */
           CurrentSH2->onchip.CHCR1 = (val & ~2) | (te_old & (val | CurrentSH2->onchip.CHCR1M) & 2);
         }

         // If the DMAOR DME bit is set and AE and NMIF bits are cleared,
         // and CHCR's DE bit is set and TE bit is cleared,
         // do a dma transfer
         if ((CurrentSH2->onchip.DMAOR & 7) == 1 && (CurrentSH2->onchip.CHCR1 & 0x3) == 1) {

           CurrentSH2->dma_ch1.copy_clock = 0;

           LOG("[%s] DMA %d CHCR Write: CHCR=0x%04x(type:%d) SAR=0x%08x DAR=0x%08x TCR=0x%04x\n", CurrentSH2->isslave ? "SH2-S" : "SH2-M", 1,
             CurrentSH2->onchip.CHCR1,
             (CurrentSH2->onchip.CHCR1 & 0x0C00) >> 10,
             CurrentSH2->onchip.SAR1,
             CurrentSH2->onchip.DAR1,
             CurrentSH2->onchip.TCR1);

           DMAExec();
         }
         return;
      case 0x1A0:
         CurrentSH2->onchip.VCRDMA0 = val & 0xFFFF;
         return;
      case 0x1A8:
         CurrentSH2->onchip.VCRDMA1 = val & 0xFFFF;
         return;
      case 0x1B0:
         //if ((CurrentSH2->onchip.DMAOR & 0x8))
         //   DMAExec();   

         CurrentSH2->onchip.DMAOR = val & 0xF;
         //printf("Wrtie DMAOR %08X\n", CurrentSH2->onchip.DMAOR );

         // If the DMAOR DME bit is set and AE and NMIF bits are cleared,
         // and CHCR's DE bit is set and TE bit is cleared,
         // do a dma transfer
         if ((val & 7) == 1)
            DMAExec();
         return;
      case 0x1E0:
         CurrentSH2->onchip.BCR1 &= 0x8000;
         CurrentSH2->onchip.BCR1 |= val & 0x1FF7;
         return;
      case 0x1E4:
         CurrentSH2->onchip.BCR2 = val & 0xFC;
         return;
      case 0x1E8:
         CurrentSH2->onchip.WCR = val;
         return;
      case 0x1EC:
         CurrentSH2->onchip.MCR = val & 0xFEFC;
         return;
      case 0x1F0:
         CurrentSH2->onchip.RTCSR = val & 0xF8;
         return;
      case 0x1F8:
         CurrentSH2->onchip.RTCOR = val & 0xFF;
         return;
      default:
         LOG("Unhandled Onchip long write %08X,%08X\n", (int)addr, val);
         break;
   }
}

//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
/* [yabause] SH-2 data cache, after Mednafen's sh7095.inc ("Data only" mode).
   Virtua Fighter keeps the pointer of its matrix stack (0x060435E8) and the stack itself in cacheable work RAM and
   uses them from both CPUs at once: each SH-2 works on the copy in its own cache, and the line purges (address array
   writes) decide when one CPU sees what the other one wrote. Without a cache the master and the slave pushed and popped
   on the same pointer, the slave computed with the master's matrices, and depending on how the two CPUs interleaved the
   fighters were thrown across the ring, limbs were drawn apart and the camera pointed at the sky.
   64 entries x 4 ways of 16-byte lines, 6-bit LRU, two-way mode (CCR.TW), no data replacement (CCR.OD), write-through
   without allocation, associative purge, address array, CCR.CP. Tags live in AddressArray[way * 64 + entry] (bit 31:
   invalid), the lines in DataArray at way * 0x400 + entry * 0x10 (the layout of the data array at 0xC0000000) and the
   LRU bits in DcLru, so save states keep the cache. Only the data accesses of the interpreter use it (SH2Cpu*):
   instruction fetches (as in Mednafen's "Data only" mode), DMA and the other bus masters read and write memory. The
   BIOS ROM and the work RAMs are cached; other areas read through a cacheable address go to the bus. */
#define SH2DC_TAGMASK 0x1FFFFC00u
#define SH2DC_INVALID 0x80000000u
#define SH2DC_CACHED(sh, addr) (((addr) >> 29) == 0 && ((sh)->onchip.CCR & 0x01))
static const u8 sh2dc_lru_and[4] = { 0x07, 0x19, 0x2A, 0x34 };
static const u8 sh2dc_lru_or[4]  = { 0x00, 0x20, 0x14, 0x0B };
static const s8 sh2dc_lru_repl[0x40] = {
   3, 2,-1, 2, 3,-1, 1, 1,-1, 2,-1, 2,-1,-1, 1, 1,
   3,-1,-1,-1, 3,-1, 1, 1,-1,-1,-1,-1,-1,-1, 1, 1,
   3, 2,-1, 2, 3,-1,-1,-1,-1, 2,-1, 2,-1,-1,-1,-1,
   3,-1,-1,-1, 3,-1,-1,-1, 0, 0, 0, 0, 0, 0, 0, 0 };
/* wait cycles of a line fill and of a single bus read, per area (1 high work RAM, 2 low work RAM, 3 BIOS ROM);
   Mednafen: SDRAM 7 for the first longword of a burst, low work RAM and ROM per 16-bit access */
static const u8 sh2dc_fill_cyc[4] = { 0, 7, 56, 64 };
static const u8 sh2dc_bus_cyc[4]  = { 0, 7, 12, 16 };

void SH2DCachePurgeAll(SH2_struct *context)
{
   int i;
   for (i = 0; i < 0x100; i++)
      context->AddressArray[i] |= SH2DC_INVALID;
   for (i = 0; i < 64; i++)
      context->DcLru[i] = 0;
}

void SH2DCacheAssocPurge(SH2_struct *context, u32 addr)
{
   const u32 tm = addr & SH2DC_TAGMASK, ent = (addr >> 4) & 0x3F;
   int w;
   for (w = 0; w < 4; w++)
      if (context->AddressArray[(w << 6) | ent] == tm)
         context->AddressArray[(w << 6) | ent] |= SH2DC_INVALID;
}

static INLINE int SH2DCacheArea(u32 addr)
{
   if ((addr & 0x1E000000) == 0x06000000) return 1;   /* high work RAM and its mirror */
   if ((addr & 0x1FE00000) == 0x00200000) return 2;   /* low work RAM */
   if ((addr & 0x1FF00000) == 0x00000000) return 3;   /* BIOS ROM */
   return 0;
}

static INLINE int SH2DCacheFind(const SH2_struct *sh, u32 addr)
{
   const u32 tm = addr & SH2DC_TAGMASK;
   const u32 *const tag = &sh->AddressArray[(addr >> 4) & 0x3F];
   if (tag[0x00] == tm) return 0;
   if (tag[0x40] == tm) return 1;
   if (tag[0x80] == tm) return 2;
   if (tag[0xC0] == tm) return 3;
   return -1;
}

/* way that holds addr after a read (the line is filled on a miss), or -1 when the read bypasses the cache */
static int SH2DCacheLine(SH2_struct *sh, u32 addr, int area, u32 *cycle)
{
   const u32 ent = (addr >> 4) & 0x3F;
   int w = SH2DCacheFind(sh, addr);
   u32 i;
   if (w < 0)
   {
      const u32 ccr = sh->onchip.CCR;
      if (ccr & 0x04)
         w = -1;                                   /* OD: no data replacement */
      else if (ccr & 0x08)
         w = 3 ^ (sh->DcLru[ent] & 1);             /* two-way mode: ways 2 and 3 */
      else
         w = sh2dc_lru_repl[sh->DcLru[ent]];
      if (w < 0)
      {
         if (cycle) *cycle = sh2dc_bus_cyc[area];
         return -1;
      }
      sh->AddressArray[(w << 6) | ent] = addr & SH2DC_TAGMASK;
      for (i = 0; i < 4; i++)
         T2WriteLong(sh->DataArray, (w << 10) | (ent << 4) | (i << 2), MappedMemoryReadLong((addr & ~0xFu) + (i << 2), NULL));
      if (cycle) *cycle = sh2dc_fill_cyc[area];
   }
   else if (cycle)
      *cycle = 0;
   sh->DcLru[ent] = (sh->DcLru[ent] & sh2dc_lru_and[w]) | sh2dc_lru_or[w];
   return w;
}

/* write-through: a hit also updates the line (no allocation on a miss) */
static INLINE void SH2DCacheWriteHit(SH2_struct *sh, u32 addr, int size, u32 val)
{
   const u32 ent = (addr >> 4) & 0x3F;
   const int w = SH2DCacheFind(sh, addr);
   if (w < 0) return;
   sh->DcLru[ent] = (sh->DcLru[ent] & sh2dc_lru_and[w]) | sh2dc_lru_or[w];
   if (size == 1)
      T2WriteByte(sh->DataArray, (w << 10) | (addr & 0x3FF), (u8)val);
   else if (size == 2)
      T2WriteWord(sh->DataArray, (w << 10) | (addr & 0x3FE), (u16)val);
   else
      T2WriteLong(sh->DataArray, (w << 10) | (addr & 0x3FC), val);
}

/* Mednafen: a cache-through read of high work RAM waits 7 cycles, a write 2 (as the recompiler charges) */
static INLINE void SH2DCacheReadCost(u32 addr, u32 *cycle)
{
   if (cycle && (addr >> 29) == 1 && (addr & 0x1E000000) == 0x06000000)
      *cycle = 7;
}

static INLINE void SH2DCacheWriteCost(u32 addr, u32 *cycle)
{
   if (cycle && (addr >> 29) == 0)
   {
      const int area = SH2DCacheArea(addr);
      if (area == 1) *cycle = 2;
      else if (area == 2) *cycle = 7;
   }
   else if (cycle && (addr >> 29) == 3)
      *cycle = 1;   /* address array write: one more cycle, as Mednafen */
}

u8 FASTCALL SH2CpuReadByte(u32 addr, u32 * cycle)
{
   SH2_struct *const sh = CurrentSH2;
   u8 v;
   if (SH2DC_CACHED(sh, addr))
   {
      const int area = SH2DCacheArea(addr);
      if (area)
      {
         const int w = SH2DCacheLine(sh, addr, area, cycle);
         if (w >= 0)
            return T2ReadByte(sh->DataArray, (w << 10) | (addr & 0x3FF));
         return MappedMemoryReadByte(addr, NULL);
      }
   }
   v = MappedMemoryReadByte(addr, cycle);
   SH2DCacheReadCost(addr, cycle);
   return v;
}

/* TAS.B: the read goes to the bus (Mednafen: ExtBusRead), the write through the cache */
u8 FASTCALL SH2CpuReadByteBus(u32 addr, u32 * cycle)
{
   const u8 v = MappedMemoryReadByte(addr, cycle);
   if (cycle && (addr >> 29) <= 1 && (addr & 0x1E000000) == 0x06000000)
      *cycle = 7;
   return v;
}

u16 FASTCALL SH2CpuReadWord(u32 addr, u32 * cycle)
{
   SH2_struct *const sh = CurrentSH2;
   u16 v;
   if (SH2DC_CACHED(sh, addr))
   {
      const int area = SH2DCacheArea(addr);
      if (area)
      {
         const int w = SH2DCacheLine(sh, addr, area, cycle);
         if (w >= 0)
            return T2ReadWord(sh->DataArray, (w << 10) | (addr & 0x3FE));
         return MappedMemoryReadWord(addr, NULL);
      }
   }
   v = MappedMemoryReadWord(addr, cycle);
   SH2DCacheReadCost(addr, cycle);
   return v;
}

u32 FASTCALL SH2CpuReadLong(u32 addr, u32 * cycle)
{
   SH2_struct *const sh = CurrentSH2;
   u32 v;
   if (SH2DC_CACHED(sh, addr))
   {
      const int area = SH2DCacheArea(addr);
      if (area)
      {
         const int w = SH2DCacheLine(sh, addr, area, cycle);
         if (w >= 0)
            return T2ReadLong(sh->DataArray, (w << 10) | (addr & 0x3FC));
         return MappedMemoryReadLong(addr, NULL);
      }
   }
   v = MappedMemoryReadLong(addr, cycle);
   SH2DCacheReadCost(addr, cycle);
   return v;
}

void FASTCALL SH2CpuWriteByte(u32 addr, u8 val, u32 * cycle)
{
   if (SH2DC_CACHED(CurrentSH2, addr))
      SH2DCacheWriteHit(CurrentSH2, addr, 1, val);
   MappedMemoryWriteByte(addr, val, cycle);
   SH2DCacheWriteCost(addr, cycle);
}

void FASTCALL SH2CpuWriteWord(u32 addr, u16 val, u32 * cycle)
{
   if (SH2DC_CACHED(CurrentSH2, addr))
      SH2DCacheWriteHit(CurrentSH2, addr, 2, val);
   MappedMemoryWriteWord(addr, val, cycle);
   SH2DCacheWriteCost(addr, cycle);
}

void FASTCALL SH2CpuWriteLong(u32 addr, u32 val, u32 * cycle)
{
   if (SH2DC_CACHED(CurrentSH2, addr))
      SH2DCacheWriteHit(CurrentSH2, addr, 4, val);
   MappedMemoryWriteLong(addr, val, cycle);
   SH2DCacheWriteCost(addr, cycle);
}


u32 FASTCALL AddressArrayReadLong(u32 addr) {
#ifdef CACHE_ENABLE
   int way = (CurrentSH2->onchip.CCR >> 6) & 3;
   int entry = (addr & 0x3FC) >> 4;
   u32 data = CurrentSH2->onchip.cache.way[way][entry].tag;
   data |= CurrentSH2->onchip.cache.lru[entry] << 4;
   data |= CurrentSH2->onchip.cache.way[way][entry].v << 2;
   return data;
#else
   {   /* [yabause] tag of way CCR.W, valid bit (bit 2), LRU (bits 4-9), as Mednafen */
      const u32 ent = (addr >> 4) & 0x3F;
      const u32 t = CurrentSH2->AddressArray[(((CurrentSH2->onchip.CCR >> 6) & 3) << 6) | ent];
      return (t & SH2DC_TAGMASK) | ((t & SH2DC_INVALID) ? 0 : 4) | ((u32)CurrentSH2->DcLru[ent] << 4);
   }
#endif
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL AddressArrayWriteLong(u32 addr, u32 val)  {
#ifdef CACHE_ENABLE
   int way = (CurrentSH2->onchip.CCR >> 6) & 3;
   int entry = (addr & 0x3FC) >> 4;
   CurrentSH2->onchip.cache.way[way][entry].tag = addr & 0x1FFFFC00;
   CurrentSH2->onchip.cache.way[way][entry].v = (addr >> 2) & 1;
   CurrentSH2->onchip.cache.lru[entry] = (val >> 4) & 0x3f;
#else
   {   /* [yabause] tag and valid bit from the address, LRU from the data, as Mednafen */
      const u32 ent = (addr >> 4) & 0x3F;
      CurrentSH2->AddressArray[(((CurrentSH2->onchip.CCR >> 6) & 3) << 6) | ent] = (addr & SH2DC_TAGMASK) | ((addr & 4) ? 0 : SH2DC_INVALID);
      CurrentSH2->DcLru[ent] = (val >> 4) & 0x3F;
   }
#endif
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL DataArrayReadByte(u32 addr) {
#ifdef CACHE_ENABLE
   int way = (addr >> 10) & 3;
   int entry = (addr >> 4) & 0x3f;
   return CurrentSH2->onchip.cache.way[way][entry].data[addr&0xf];
#else
   return T2ReadByte(CurrentSH2->DataArray, addr & 0xFFF);
#endif
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL DataArrayReadWord(u32 addr) {
#ifdef CACHE_ENABLE
   int way = (addr >> 10) & 3;
   int entry = (addr >> 4) & 0x3f;
   return ((u16)(CurrentSH2->onchip.cache.way[way][entry].data[addr&0xf]) << 8) | CurrentSH2->onchip.cache.way[way][entry].data[(addr&0xf) + 1];
#else
   return T2ReadWord(CurrentSH2->DataArray, addr & 0xFFF);
#endif
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL DataArrayReadLong(u32 addr) {
#ifdef CACHE_ENABLE
   int way = (addr >> 10) & 3;
   int entry = (addr >> 4) & 0x3f;
   u32 data = ((u32)(CurrentSH2->onchip.cache.way[way][entry].data[addr&0xf]) << 24) |
      ((u32)(CurrentSH2->onchip.cache.way[way][entry].data[(addr& 0xf) + 1]) << 16) |
      ((u32)(CurrentSH2->onchip.cache.way[way][entry].data[(addr& 0xf) + 2]) << 8) |
      ((u32)(CurrentSH2->onchip.cache.way[way][entry].data[(addr& 0xf) + 3]) << 0);
   return data;
#else
   return T2ReadLong(CurrentSH2->DataArray, addr & 0xFFF);
#endif
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL DataArrayWriteByte(u32 addr, u8 val)  {
#ifdef CACHE_ENABLE
   int way = (addr >> 10) & 3;
   int entry = (addr >> 4) & 0x3f;
   CurrentSH2->onchip.cache.way[way][entry].data[addr&0xf] = val;
#else
   T2WriteByte(CurrentSH2->DataArray, addr & 0xFFF, val);
#endif
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL DataArrayWriteWord(u32 addr, u16 val)  {
#ifdef CACHE_ENABLE
   int way = (addr >> 10) & 3;
   int entry = (addr >> 4) & 0x3f;
   CurrentSH2->onchip.cache.way[way][entry].data[addr&0xf] = val >> 8;
   CurrentSH2->onchip.cache.way[way][entry].data[(addr&0xf) + 1] = val;
#else
   T2WriteWord(CurrentSH2->DataArray, addr & 0xFFF, val);
#endif
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL DataArrayWriteLong(u32 addr, u32 val)  {
#ifdef CACHE_ENABLE
   int way = (addr >> 10) & 3;
   int entry = (addr >> 4) & 0x3f;
   CurrentSH2->onchip.cache.way[way][entry].data[(addr& 0xf)] = ((val >> 24) & 0xFF);
   CurrentSH2->onchip.cache.way[way][entry].data[(addr& 0xf) + 1] = ((val >> 16) & 0xFF);
   CurrentSH2->onchip.cache.way[way][entry].data[(addr& 0xf) + 2] = ((val >> 8) & 0xFF);
   CurrentSH2->onchip.cache.way[way][entry].data[(addr& 0xf) + 3] = ((val >> 0) & 0xFF);
#else
   T2WriteLong(CurrentSH2->DataArray, addr & 0xFFF, val);
#endif
}

//////////////////////////////////////////////////////////////////////////////

void FRTExec(u32 cycles)
{
   u32 frcold;
   u32 frctemp;
   u32 mask;

   int frc_overflow;
   frcold = frctemp = (u32)CurrentSH2->onchip.FRC.all;
   mask = (1 << CurrentSH2->frc.shift) - 1;

   if ((CurrentSH2->onchip.TCR & 3) == 3) return;   /* external clock: FRT stands still */
   // Increment FRC
   frctemp += ((cycles + CurrentSH2->frc.leftover) >> CurrentSH2->frc.shift);
   CurrentSH2->frc.leftover = (cycles + CurrentSH2->frc.leftover) & mask;

   /* Detect the overflow before a compare match A with CCLRA clears the
      counter (as Ymir and Mednafen do). Otherwise, with OCRA=FFFF and CCLRA,
      no OVI is raised after the first overflow, and games that build a clock
      from (overflow count << 16 | FRC) see it jump back (DragonHeart). */
   frc_overflow = (frctemp > 0xFFFF);

   // Check to see if there is or was a Output Compare A match
   if ((u32)((CurrentSH2->onchip.OCRA - frcold - 1) & 0xFFFF) < (frctemp - frcold))   /* also handles FRC wraparound */
   {
      // Do we need to trigger an interrupt?
      if (CurrentSH2->onchip.TIER & 0x8)
         SH2SendInterrupt(CurrentSH2, CurrentSH2->onchip.VCRC & 0x7F, (CurrentSH2->onchip.IPRB & 0xF00) >> 8);

      // Do we need to clear the FRC?
      if (CurrentSH2->onchip.FTCSR & 0x1)
      {
         frctemp = 0;
         CurrentSH2->frc.leftover = 0;
      }

      // Set OCFA flag
      CurrentSH2->onchip.FTCSR |= 0x8;
   }

   // Check to see if there is or was a Output Compare B match
   if ((u32)((CurrentSH2->onchip.OCRB - frcold - 1) & 0xFFFF) < (frctemp - frcold))   /* also handles FRC wraparound */
   {
      // Do we need to trigger an interrupt?
      if (CurrentSH2->onchip.TIER & 0x4)
         SH2SendInterrupt(CurrentSH2, CurrentSH2->onchip.VCRC & 0x7F, (CurrentSH2->onchip.IPRB & 0xF00) >> 8);

      // Set OCFB flag
      CurrentSH2->onchip.FTCSR |= 0x4;
   }

   // If FRC overflows, set overflow flag
   if (frc_overflow)
   {
      // Do we need to trigger an interrupt?
      if (CurrentSH2->onchip.TIER & 0x2)
         SH2SendInterrupt(CurrentSH2, (CurrentSH2->onchip.VCRD >> 8) & 0x7F, (CurrentSH2->onchip.IPRB & 0xF00) >> 8);


      CurrentSH2->onchip.FTCSR |= 2;
   }

   // Write new FRC value
   CurrentSH2->onchip.FRC.all = frctemp;
}

//////////////////////////////////////////////////////////////////////////////

void WDTExec(u32 cycles) {
   u32 wdttemp;
   u32 mask;

   /* keeps counting while WTCSR.OVF is set (Ymir, Mednafen) */
   if (!CurrentSH2->wdt.isenable || CurrentSH2->onchip.RSTCSR & 0x80)
      return;

   wdttemp = (u32)CurrentSH2->onchip.WTCNT;
   mask = (1 << CurrentSH2->wdt.shift) - 1;
   wdttemp += ((cycles + CurrentSH2->wdt.leftover) >> CurrentSH2->wdt.shift);
   CurrentSH2->wdt.leftover = (cycles + CurrentSH2->wdt.leftover) & mask;

   // Are we overflowing?
   if (wdttemp > 0xFF)
   {
      // Obviously depending on whether or not we're in Watchdog or Interval
      // Modes, they'll handle an overflow differently.

      if (CurrentSH2->wdt.isinterval)
      {
         // Interval Timer Mode

         // Set OVF flag
         CurrentSH2->onchip.WTCSR |= 0x80;

         // Trigger interrupt
         SH2SendInterrupt(CurrentSH2, (CurrentSH2->onchip.VCRWDT >> 8) & 0x7F, (CurrentSH2->onchip.IPRA >> 4) & 0xF);
      }
      else
      {
         // Watchdog Timer Mode(untested)
         LOG("Watchdog timer(WDT mode) overflow not implemented\n");
      }
   }

   // Write new WTCNT value
   CurrentSH2->onchip.WTCNT = (u8)wdttemp;
}

//////////////////////////////////////////////////////////////////////////////

void DMAExec(void) {
#if OLD_DMA
   // If AE and NMIF bits are set, we can't continue
   if (CurrentSH2->onchip.DMAOR & 0x6)
      return;

   printf("DMAExec: CHCR0 = %d, CHCR1 = %d\n", (CurrentSH2->onchip.CHCR0 & 0x3), (CurrentSH2->onchip.CHCR1 & 0x3) );

   if ( ((CurrentSH2->onchip.CHCR0 & 0x3)==0x01)  && ((CurrentSH2->onchip.CHCR1 & 0x3)==0x01) ) { // both channel wants DMA
      if (CurrentSH2->onchip.DMAOR & 0x8) { // round robin priority
         LOG("dma\t: FIXME: two channel dma - round robin priority not properly implemented\n");
         DMATransfer(&CurrentSH2->onchip.CHCR0, &CurrentSH2->onchip.SAR0,
		     &CurrentSH2->onchip.DAR0,  &CurrentSH2->onchip.TCR0,
		     &CurrentSH2->onchip.VCRDMA0);

         CurrentSH2->onchip.CHCR0M |= 2;

         DMATransfer(&CurrentSH2->onchip.CHCR1, &CurrentSH2->onchip.SAR1,
		     &CurrentSH2->onchip.DAR1,  &CurrentSH2->onchip.TCR1,
                     &CurrentSH2->onchip.VCRDMA1);

         CurrentSH2->onchip.CHCR1M |= 2;
      }
      else { // channel 0 > channel 1 priority
         DMATransfer(&CurrentSH2->onchip.CHCR0, &CurrentSH2->onchip.SAR0,
		     &CurrentSH2->onchip.DAR0,  &CurrentSH2->onchip.TCR0,
		     &CurrentSH2->onchip.VCRDMA0);
           CurrentSH2->onchip.CHCR0M |= 2;
         DMATransfer(&CurrentSH2->onchip.CHCR1, &CurrentSH2->onchip.SAR1,
		     &CurrentSH2->onchip.DAR1,  &CurrentSH2->onchip.TCR1,
		     &CurrentSH2->onchip.VCRDMA1);
         CurrentSH2->onchip.CHCR1M |= 2;
      }
   }
   else { // only one channel wants DMA
	   if (((CurrentSH2->onchip.CHCR0 & 0x3) == 0x01)) { // DMA for channel 0
         DMATransfer(&CurrentSH2->onchip.CHCR0, &CurrentSH2->onchip.SAR0,
		     &CurrentSH2->onchip.DAR0,  &CurrentSH2->onchip.TCR0,
		     &CurrentSH2->onchip.VCRDMA0);
           CurrentSH2->onchip.CHCR0M |= 2;
         return;
      }
	   if (((CurrentSH2->onchip.CHCR1 & 0x3) == 0x01)) { // DMA for channel 1
         DMATransfer(&CurrentSH2->onchip.CHCR1, &CurrentSH2->onchip.SAR1,
		     &CurrentSH2->onchip.DAR1,  &CurrentSH2->onchip.TCR1,
		     &CurrentSH2->onchip.VCRDMA1);
         CurrentSH2->onchip.CHCR1M |= 2;
         return;
      }
   }
#else
   DMAProc(180);
#endif   
}

#if OLD_DMA
int DMAProc(int cycles) {
  return 0;
}
#else
/* DMAOR.DME (bit 0) = 0 halts all channels on the hardware (SH7604 manual). */
int DMAProc( int cycles ){


   if (CurrentSH2->onchip.DMAOR & 0x6)
      return 0;
   if (!(CurrentSH2->onchip.DMAOR & 0x1))
      return 0;

   
   if ( ((CurrentSH2->onchip.CHCR0 & 0x3)==0x01)  && ((CurrentSH2->onchip.CHCR1 & 0x3)==0x01) ) { // both channel wants DMA
      if (CurrentSH2->onchip.DMAOR & 0x8) { // round robin priority

        if ((CurrentSH2->onchip.CHCR0 & 0x08) == 0) { cycles = DmaScaleCycles(cycles); } //Dual Chanel

        DMATransferCycles(&CurrentSH2->dma_ch0, cycles);
        DMATransferCycles(&CurrentSH2->dma_ch1, cycles);

       }
      else { // channel 0 > channel 1 priority

         if( (CurrentSH2->onchip.CHCR0 & 0x03) == 0x01 ){
           if ((CurrentSH2->onchip.CHCR0 & 0x08) == 0) { cycles = DmaScaleCycles(cycles); } //Dual Chanel
           DMATransferCycles(&CurrentSH2->dma_ch0, cycles);
         }else if( (CurrentSH2->onchip.CHCR1 &0x03) == 0x01 ) {
           if ((CurrentSH2->onchip.CHCR1 & 0x08) == 0) { cycles = DmaScaleCycles(cycles); } //Dual Chanel
           DMATransferCycles(&CurrentSH2->dma_ch1, cycles);
         }
      }
   }
   else { // only one channel wants DMA
	   if (((CurrentSH2->onchip.CHCR0 & 0x3) == 0x01)) { // DMA for channel 0

       if ((CurrentSH2->onchip.CHCR0 & 0x08) == 0) { cycles = DmaScaleCycles(cycles); } //Dual Chanel
       DMATransferCycles(&CurrentSH2->dma_ch0, cycles);
       return 0;
      }else if (((CurrentSH2->onchip.CHCR1 & 0x3) == 0x01)) { // DMA for channel 1
         if ((CurrentSH2->onchip.CHCR1 & 0x08) == 0) { cycles = DmaScaleCycles(cycles); } //Dual Chanel
         DMATransferCycles(&CurrentSH2->dma_ch1, cycles);
         return 0;
      }
   }
   return 0;
}
#endif

int getEatClock(u32 src, u32 dst) {
  switch (src & 0x0FF00000) {
  case 0x05800000:
    return 1;
    break;
  case 0x05E00000: // VDP2 RAM
    switch (dst & 0x0FF00000) {
    case 0x06000000: // High
      return 44;
      break;
    case 0x00200000: // Low
      return 50;
      break;
    case 0x05A00000: // SOUND RAM
    case 0x05B00000: // SOUND REG
      return 427;
      break;
    case 0x05C00000: // VDP1 RAM
      return 427;
    case 0x05D00000: // VDP1 REG
      return 427;
      break;
    case 0x05E00000: // VDP2 RAM
      return 1;
      break;
    case 0x05F00000: // VDP2 REG
      return 50;
      break;
    default:
      return 44;
      break;
    }
    break;
  case 0x05C00000: // VDP1 RAM
    switch (dst & 0x0FF00000) {
    case 0x06000000: // High
      return 50;
      break;
    case 0x00200000: // Low
      return 50;
      break;
    case 0x05A00000: // SOUND RAM
    case 0x05B00000: // SOUND REG
      return 50;
      break;
    case 0x05C00000: // VDP1 RAM
      return 570;
    case 0x05D00000: // VDP1 REG
      return 570;
      break;
    case 0x05E00000: // VDP2 RAM
      return 225;
      break;
    case 0x05F00000: // VDP2 REG
      return 50;
      break;
    default:
      return 44;
      break;
    }
    break;
  case 0x06000000: // High
  case 0x00200000: // Low
  default: 
    switch (dst & 0x0FF00000) {
    case 0x06000000: // High
    case 0x00200000: // Low
      return 14;
      break;
    case 0x05A00000: // SOUND RAM
    case 0x05B00000: // SOUND REG
      return 20;
      break;
    case 0x05C00000: // VDP1 RAM
      return 14;
    case 0x05D00000: // VDP1 REG
      return 30;
      break;
    case 0x05E00000: // VDP2 RAM
      return 82;
      break;
    case 0x05F00000: // VDP2 REG
      return 14;
      break;
    default:
      return 14;
      break;
    }
    break;
  }

  return 14;

}



static void DMATransferCyclesRun(Dmac * dmac, int cycles ){
   int size;
   u32 i = 0;
   int count;

   //LOG("sh2 dma src=%08X,dst=%08X,%d type:%d cycle:%d\n", *dmac->SAR, *dmac->DAR, *dmac->TCR, ((*dmac->CHCR & 0x0C00) >> 10), cycles);

   if (!(*dmac->CHCR & 0x2)) { // TE is not set
      int srcInc;
      int destInc;

      int type = ((*dmac->CHCR & 0x0C00) >> 10);
      int eat = getEatClock(*dmac->SAR, *dmac->DAR);

      if (dmac->copy_clock > 0 && cycles > 0x7FFFFFFF - dmac->copy_clock)   /* [yabause] no int overflow */
         dmac->copy_clock = 0x7FFFFFFF;
      else
         dmac->copy_clock += cycles;
      if (dmac->copy_clock < eat) return;

      switch(*dmac->CHCR & 0x3000) {
         case 0x0000: srcInc = 0; break;
         case 0x1000: srcInc = 1; break;
         case 0x2000: srcInc = -1; break;
         default: srcInc = 0; break;
      }

      switch(*dmac->CHCR & 0xC000) {
         case 0x0000: destInc = 0; break;
         case 0x4000: destInc = 1; break;
         case 0x8000: destInc = -1; break;
         default: destInc = 0; break;
      }

      switch (type) {
         case 0:
            while( dmac->copy_clock >= 0 )  {
               dmac->copy_clock -= eat;
				       MappedMemoryWriteByteNocache(*dmac->DAR, MappedMemoryReadByteNocache(*dmac->SAR));
               *dmac->SAR += srcInc;
               *dmac->DAR += destInc;
               *dmac->TCR = (*dmac->TCR - 1) & 0xFFFFFF;   /* [yabause] 24-bit counter: 0 means 0x1000000 units, it does not wrap to 0xFFFFFFFF */
               i++;
               if( *dmac->TCR <= 0 ){
                 LOG("DMA finished");
                  if (*dmac->CHCR & 0x4){
                     SH2SendInterrupt(CurrentSH2, *dmac->VCRDMA, (CurrentSH2->onchip.IPRA & 0xF00) >> 8);
                  }
                  // Set Transfer End bit
                  *dmac->CHCR |= 0x2;
                  *dmac->CHCRM |= 0x2;
                  SH2WriteNotify(destInc<0 ? *dmac->DAR : *dmac->DAR - i*destInc, i*abs(destInc));
                  return;
               }
            }
            break;
         case 1:
            destInc *= 2;
            srcInc *= 2;
            while (dmac->copy_clock >= 0) {
              dmac->copy_clock -= eat;
				      MappedMemoryWriteWordNocache(*dmac->DAR, MappedMemoryReadWordNocache(*dmac->SAR));
               *dmac->SAR += srcInc;
               *dmac->DAR += destInc;
               *dmac->TCR = (*dmac->TCR - 1) & 0xFFFFFF;   /* [yabause] 24-bit counter: 0 means 0x1000000 units, it does not wrap to 0xFFFFFFFF */
               i++;
               if( *dmac->TCR <= 0 ){
                  LOG("DMA finished");
                  if (*dmac->CHCR & 0x4){
                     SH2SendInterrupt(CurrentSH2, *dmac->VCRDMA, (CurrentSH2->onchip.IPRA & 0xF00) >> 8);
                  }
                  // Set Transfer End bit
                  *dmac->CHCR |= 0x2;
                  *dmac->CHCRM |= 0x2;
                  SH2WriteNotify(destInc<0 ? *dmac->DAR : *dmac->DAR - i*destInc, i*abs(destInc));
                  return;
               }
            }
            break;
         case 2:
            destInc *= 4;
            srcInc *= 4;
            while (dmac->copy_clock >= 0) {
              u32 val;
              dmac->copy_clock -= eat;
               val = MappedMemoryReadLongNocache(*dmac->SAR);
               //printf("CPU DMA src:%08X dst:%08X val:%08X\n", *SAR, *DAR, val);
				       MappedMemoryWriteLongNocache(*dmac->DAR,val);
               *dmac->DAR += destInc;
               *dmac->SAR += srcInc;
               *dmac->TCR = (*dmac->TCR - 1) & 0xFFFFFF;   /* [yabause] 24-bit counter: 0 means 0x1000000 units, it does not wrap to 0xFFFFFFFF */
               i++;
               if( *dmac->TCR <= 0 ){
                 LOG("DMA finished");
                  if (*dmac->CHCR & 0x4){
                     SH2SendInterrupt(CurrentSH2, *dmac->VCRDMA, (CurrentSH2->onchip.IPRA & 0xF00) >> 8);
                  }
                  *dmac->CHCR |= 0x2;
                  *dmac->CHCRM |= 0x2;
                  SH2WriteNotify(destInc<0 ? *dmac->DAR : *dmac->DAR - i*destInc, i*abs(destInc));
                  return;
               }
            }
            break;
         case 3:
           destInc *= 4;
           srcInc *= 4;
           while (dmac->copy_clock >= 0) {
             u32 val;
             dmac->copy_clock -= (eat>>2);
             val = MappedMemoryReadLongNocache(*dmac->SAR);
             //printf("CPU DMA src:%08X dst:%08X val:%08X\n", *SAR, *DAR, val);
             MappedMemoryWriteLongNocache(*dmac->DAR, val);
             *dmac->DAR += destInc;
             *dmac->SAR += srcInc;
             *dmac->TCR = (*dmac->TCR - 1) & 0xFFFFFF;   /* [yabause] 24-bit counter: 0 means 0x1000000 units, it does not wrap to 0xFFFFFFFF */
             i++;
             if (*dmac->TCR <= 0) {
               LOG("DMA finished");
               if (*dmac->CHCR & 0x4) {
                 SH2SendInterrupt(CurrentSH2, *dmac->VCRDMA, (CurrentSH2->onchip.IPRA & 0xF00) >> 8);
               }
               *dmac->CHCR |= 0x2;
               *dmac->CHCRM |= 0x2;
               SH2WriteNotify(destInc<0 ? *dmac->DAR : *dmac->DAR - i*destInc, i*abs(destInc));
               return;
             }
           }
           break;
      }
      SH2WriteNotify(destInc<0?*dmac->DAR:*dmac->DAR-i*destInc,i*abs(destInc));
   }

}

#if YAB_DIAG_ENABLED
void YuiMsg(const char *format, ...);   /* libretro.c */
/* [yabause] diagnostics: an SH2 DMA step that takes more than 20 ms of host time is reported with its
   registers before and after (stalls of Castlevania SOTN on the Xbox 360) */
void DMATransferCycles(Dmac * dmac, int cycles)
{
   const u32 chcr = *dmac->CHCR, sar = *dmac->SAR, dar = *dmac->DAR, tcr = *dmac->TCR;
   const u64 t0 = YabauseGetTicks();
   u64 dt;
   DMATransferCyclesRun(dmac, cycles);
   dt = YabauseGetTicks() - t0;
   if (yabsys.tickfreq && dt * 1000 > yabsys.tickfreq * 20)
      YuiMsg("[SH2DMA] slow: %.1f ms, %s, cycles %d, CHCR %04X, SAR %08X->%08X, DAR %08X->%08X, TCR %06X->%06X\n",
         (double)dt * 1000.0 / (double)yabsys.tickfreq, CurrentSH2->isslave ? "slave" : "master", cycles,
         (unsigned)chcr, (unsigned)sar, (unsigned)*dmac->SAR, (unsigned)dar, (unsigned)*dmac->DAR,
         (unsigned)tcr, (unsigned)*dmac->TCR);
}
#else
void DMATransferCycles(Dmac * dmac, int cycles)
{
   DMATransferCyclesRun(dmac, cycles);
}
#endif

//////////////////////////////////////////////////////////////////////////////

void DMATransfer(u32 *CHCR, u32 *SAR, u32 *DAR, u32 *TCR, u32 *VCRDMA)
{
   int size;
   u32 i, i2;


   if (!(*CHCR & 0x2)) { // TE is not set
      int srcInc;
      int destInc;

      switch(*CHCR & 0x3000) {
         case 0x0000: srcInc = 0; break;
         case 0x1000: srcInc = 1; break;
         case 0x2000: srcInc = -1; break;
         default: srcInc = 0; break;
      }

      switch(*CHCR & 0xC000) {
         case 0x0000: destInc = 0; break;
         case 0x4000: destInc = 1; break;
         case 0x8000: destInc = -1; break;
         default: destInc = 0; break;
      }

      LOG("sh2 dma src=%08X,dst=%08X,%d,%d\n", *SAR, *DAR, *TCR, ((*CHCR & 0x0C00) >> 10));

      switch (size = ((*CHCR & 0x0C00) >> 10)) {
         case 0:
            for (i = 0; i < *TCR; i++) {
				MappedMemoryWriteByteNocache(*DAR, MappedMemoryReadByteNocache(*SAR));
               *SAR += srcInc;
               *DAR += destInc;
            }

            *TCR = 0;
            break;
         case 1:
            destInc *= 2;
            srcInc *= 2;

            for (i = 0; i < *TCR; i++) {
				MappedMemoryWriteWordNocache(*DAR, MappedMemoryReadWordNocache(*SAR));
               *SAR += srcInc;
               *DAR += destInc;
            }

            *TCR = 0;
            break;
         case 2:
            destInc *= 4;
            srcInc *= 4;
            for (i = 0; i < *TCR; i++) {
               u32 val = MappedMemoryReadLongNocache(*SAR);
               //printf("CPU DMA src:%08X dst:%08X val:%08X\n", *SAR, *DAR, val);
				   MappedMemoryWriteLongNocache(*DAR,val);
               *DAR += destInc;
               *SAR += srcInc;
            }
            *TCR = 0;
            break;
         case 3: {
           u32 buffer[4];
           u32 show = 0;
           if (*DAR == 0x260A90F8) {
             show = 1;
           }
           destInc *= 4;
           srcInc *= 4;
           for (i = 0; i < *TCR; i += 4) {
             for (i2 = 0; i2 < 4; i2++) {
               buffer[i2] = MappedMemoryReadLongNocache((*SAR + (i2 << 2) & 0x07FFFFFC));
             }
             *SAR += 0x10;
             for (i2 = 0; i2 < 4; i2++) {
               MappedMemoryWriteLongNocache(*DAR & 0x07FFFFFC, buffer[i2]);
               if (show) {
                 LOG("mov %08X @%08X", buffer[i2], *DAR);
               }
               *DAR += destInc;
             }
           }
           *TCR = 0;
         }
         break;
      }
      SH2WriteNotify(destInc<0?*DAR:*DAR-i*destInc,i*abs(destInc));
   }

   if (*CHCR & 0x4)
      SH2SendInterrupt(CurrentSH2, *VCRDMA, (CurrentSH2->onchip.IPRA & 0xF00) >> 8);

   // Set Transfer End bit
   *CHCR |= 0x2;
}

//////////////////////////////////////////////////////////////////////////////
// Input Capture Specific
//////////////////////////////////////////////////////////////////////////////

/* Adaptive time-slice splitting after an FRT doorbell (master <-> slave):
   after each doorbell the next 263 lines (~1 frame) run with 3 slices per line
   instead of 2, so that the other CPU does not see intermediate states of the
   sender too early. Without a doorbell the cost is one comparison per line. */
#define DBF3_LINES 263            /* ~1 NTSC frame */
int g_db_fine = 0;                 /* remaining lines with 3 slices (yabause.c) */
unsigned int g_db_field_n = 0;      /* doorbells in the current field (reset at VBlankOUT in yabause.c) */
static void DbFineTrigger(int von_master)
{
   g_db_field_n++;
   g_db_fine = DBF3_LINES;
}

/* Lower bound for the catch-up run after a doorbell. syncCycle compares
   CurrentSH2->cycles with the target SH2, but the dynarec only updates ->cycles
   at the end of ExecuteCount, so in mid-slice the difference is ~0 or negative
   and the catch-up would almost never run. The target CPU then reacts only in
   its next slice, while the other CPU may reset and refill its command ring
   (ABA on read/write pointers), which deadlocks (Last Bronx). */
static int IcfAfterMin(void)
{
   return 256;   /* fixed lower bound */
}
static int IcfAfterRaise(int syncCycle, int target_slave)
{
   const int m = IcfAfterMin();
   if (m > 0 && syncCycle < m) {
      return m;
   }
   return syncCycle;
}

/* Doorbell catch-up with the real cycle distance (dynarec only). The old way above raised the
   catch-up blindly to 256 cycles even when the target CPU was already ahead, and the nested
   cycles were never credited, so the target drifted further ahead on every doorbell. Sea Bass
   Fishing hung at boot that way (target 9 cycles ahead, sent 265 cycles into the future), while
   Last Bronx needs the catch-up. Now the target runs up to the caller's position (at least 32 cycles, see below)
   (capped at 2048) and the cycles are credited to its next regular slice.
   The interpreter and the pico DRC keep the old way, but credit the nested cycles through pre_cycle. */
#ifdef DYNAREC_DEVMIYAX
extern long long SH2DynCyclesNow(SH2_struct *context);
extern void SH2DynSyncCredit(SH2_struct *context, u32 n);
static int SyncDynamic(void)
{
   return SH2Core && SH2Core->id == 3;   /* SH2CORE_DYNAMIC */
}
#else
static long long SH2DynCyclesNow(SH2_struct *context) { (void)context; return 0; }
static void SH2DynSyncCredit(SH2_struct *context, u32 n) { (void)context; (void)n; }
static int SyncDynamic(void) { return 0; }
#endif
/* The target always runs at least SYNC_MIN_CYCLES, also when its clock is already level or ahead.
   Without that it does not react to the doorbell in time, and both CPUs can end up waiting for
   each other (Resident Evil hangs after the first door). 32 cycles are far below the blind 256 of
   the old way that broke Sea Bass Fishing. */
#define SYNC_MIN_CYCLES 32
static int SyncDistance(SH2_struct *target)
{
   long long d = SH2DynCyclesNow(CurrentSH2) - SH2DynCyclesNow(target);
   if (d < SYNC_MIN_CYCLES) d = SYNC_MIN_CYCLES;
   if (d > 2048) d = 2048;
   return (int)d;
}

void FASTCALL MSH2InputCaptureWriteWord(UNUSED u32 addr, UNUSED u16 data)
{
   DbFineTrigger(1);
   /* If this edge arrives while ICF is still set and a handler run is still
      pending, bank it instead of letting the next FTCSR clear swallow it.
      Gated on frtIcIntOwed rather than TIER.ICIE: an ICI handler typically
      masks ICIE first, and an edge arriving in that window must still be banked. */
   if ((MSH2->onchip.FTCSR & 0x80) && MSH2->frtIcIntOwed &&
       MSH2->frtIcMergedEdges < 8) {
      MSH2->frtIcMergedEdges++;
   }
   if (MSH2->onchip.TIER & 0x80)
      MSH2->frtIcIntOwed = 1;

   // Set Input Capture Flag
   MSH2->onchip.FTCSR |= 0x80;


   // Copy FRC register to FICR
   MSH2->onchip.FICR = MSH2->onchip.FRC.all;

   //LOG("MSH2InputCapture\n");

   // Time for an Interrupt?
   if (MSH2->onchip.TIER & 0x80)
      SH2SendInterrupt(MSH2, (MSH2->onchip.VCRC >> 8) & 0x7F, (MSH2->onchip.IPRB >> 8) & 0xF);

   /* Demand-driven synchronous catch-up of the master SH2 so that the doorbell
      reaches it promptly. Never re-enter a CPU that is in the middle of a store
      (depth == 0): opcode handlers advance the PC only after the memory access
      returns, so a nested run would re-execute the store. The length is the
      cycle difference to the calling SH2. */
   if (CurrentSH2->depth < 4 && MSH2->depth == 0 && CurrentSH2 != MSH2) {
      const int dyn = SyncDynamic();
      int syncCycle;
      if (dyn)
         syncCycle = SyncDistance(MSH2);
      else
         syncCycle = IcfAfterRaise((int)(CurrentSH2->cycles - MSH2->cycles), 0);
      if (syncCycle > 0) {
         SH2_struct * tmpCurrentSH2 = CurrentSH2;
         tmpCurrentSH2->depth++;
         SH2Exec(MSH2, syncCycle);
         if (dyn) SH2DynSyncCredit(MSH2, (u32)syncCycle);
         /* [yabause] interpreter and pico DRC: the nested cycles count against the next regular slice
            (both Exec paths subtract pre_cycle). Without that the target CPU gained up to a slice per
            doorbell and the slave of Virtua Fighter ran ahead of the master: fighters thrown across the
            ring, limbs drawn apart, RING OUT. */
         else MSH2->pre_cycle += (u32)syncCycle;
         CurrentSH2 = tmpCurrentSH2;
         CurrentSH2->depth--;
      }
   }
/*
   if (CurrentSH2->depth < 4) {
     CurrentSH2->depth++;
     SH2_struct * tmpCurrentSH2 = CurrentSH2;
     if (CurrentSH2->isslave) {
       SH2Exec(MSH2, 32);
     }
     else {
       SH2Exec(SSH2, 32);
     }
     CurrentSH2 = tmpCurrentSH2;
     CurrentSH2->depth--;
   }
*/
}

//////////////////////////////////////////////////////////////////////////////


void FASTCALL SSH2InputCaptureWriteWord(UNUSED u32 addr, UNUSED u16 data)
{
   DbFineTrigger(0);
   /* Same bank logic as in MSH2InputCaptureWriteWord, for the other direction. */
   if ((SSH2->onchip.FTCSR & 0x80) && SSH2->frtIcIntOwed &&
       SSH2->frtIcMergedEdges < 8) {
      SSH2->frtIcMergedEdges++;
   }
   if (SSH2->onchip.TIER & 0x80)
      SSH2->frtIcIntOwed = 1;

   // Set Input Capture Flag
   SSH2->onchip.FTCSR |= 0x80;


   // Copy FRC register to FICR
   SSH2->onchip.FICR = SSH2->onchip.FRC.all;

   //LOG("SSH2InputCapture\n");

   // Time for an Interrupt?
   if (SSH2->onchip.TIER & 0x80)
      SH2SendInterrupt(SSH2, (SSH2->onchip.VCRC >> 8) & 0x7F, (SSH2->onchip.IPRB >> 8) & 0xF);

   /* Demand-driven catch-up with a re-entrancy guard, as in
      MSH2InputCaptureWriteWord. */
   /* [yabause] only a running slave: a stopped one (SSHOFF, clock change) would run from its reset state */
   if (yabsys.IsSSH2Running && CurrentSH2->depth < 4 && SSH2->depth == 0 && CurrentSH2 != SSH2) {
      const int dyn = SyncDynamic();
      int syncCycle;
      if (dyn)
         syncCycle = SyncDistance(SSH2);
      else
         syncCycle = IcfAfterRaise((int)(CurrentSH2->cycles - SSH2->cycles), 1);
      if (syncCycle > 0) {
         SH2_struct * tmpCurrentSH2 = CurrentSH2;
         tmpCurrentSH2->depth++;
         SH2Exec(SSH2, syncCycle);
         if (dyn) SH2DynSyncCredit(SSH2, (u32)syncCycle);
         else SSH2->pre_cycle += (u32)syncCycle;   /* [yabause] see MSH2InputCaptureWriteWord */
         CurrentSH2 = tmpCurrentSH2;
         CurrentSH2->depth--;
      }
   }

}

//////////////////////////////////////////////////////////////////////////////
// SCI Specific
//////////////////////////////////////////////////////////////////////////////

u8 SCIReceiveByte(void) {
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void SCITransmitByte(UNUSED u8 val) {
}

//////////////////////////////////////////////////////////////////////////////

int SH2SaveState(SH2_struct *context, FILE *fp)
{
   int offset;
   IOCheck_struct check = { 0, 0 };
   sh2regs_struct regs;

   // Write header
   if (context->isslave == 0)
      offset = StateWriteHeader(fp, "MSH2", 5);   /* [yabause] 5: data cache LRU bits (DcLru) */
   else
   {
      offset = StateWriteHeader(fp, "SSH2", 5);
      ywrite(&check, (void *)&yabsys.IsSSH2Running, 1, 1, fp);
   }

   // Write registers
   SH2GetRegisters(context, &regs);
   ywrite(&check, (void *)&regs, sizeof(sh2regs_struct), 1, fp);

   // Write onchip registers
   ywrite(&check, (void *)&context->onchip, sizeof(Onchip_struct), 1, fp);

   // Write internal variables
   // FIXME: write the clock divisor rather than the shift amount for
   // backward compatibility (fix this next time the save state version
   // is updated)
   context->frc.shift = 1 << context->frc.shift;
   ywrite(&check, (void *)&context->frc, sizeof(context->frc), 1, fp);
   {
      u32 div = context->frc.shift;
      context->frc.shift = 0;
      while ((div >>= 1) != 0)
         context->frc.shift++;
   }
   context->NumberOfInterrupts = SH2Core->GetInterrupts(context, context->interrupts);
   ywrite(&check, (void *)context->interrupts, sizeof(interrupt_struct), MAX_INTERRUPTS, fp);
   ywrite(&check, (void *)&context->NumberOfInterrupts, sizeof(u32), 1, fp);
   ywrite(&check, (void *)context->AddressArray, sizeof(u32), 0x100, fp);
   ywrite(&check, (void *)context->DataArray, sizeof(u8), 0x1000, fp);
   ywrite(&check, (void *)&context->delay, sizeof(u32), 1, fp);
   ywrite(&check, (void *)&context->cycles, sizeof(u32), 1, fp);
   ywrite(&check, (void *)&context->isslave, sizeof(u8), 1, fp);
   ywrite(&check, (void *)&context->isIdle, sizeof(u8), 1, fp);
   ywrite(&check, (void *)&context->instruction, sizeof(u16), 1, fp);

   ywrite(&check, (void *)&context->dma_ch0.copy_clock, sizeof(u32), 1, fp);
   ywrite(&check, (void *)&context->dma_ch1.copy_clock, sizeof(u32), 1, fp);
   ywrite(&check, (void *)context->DcLru, sizeof(u8), 64, fp);

   return StateFinishHeader(fp, offset);
}

//////////////////////////////////////////////////////////////////////////////

int SH2LoadState(SH2_struct *context, FILE *fp, UNUSED int version, int size)
{
   IOCheck_struct check = { 0, 0 };
   sh2regs_struct regs;

   SH2Reset(context);

   LOG("*********** LOAD STATE *************");

   if (context->isslave == 1)
      yread(&check, (void *)&yabsys.IsSSH2Running, 1, 1, fp);

   // Read registers
   yread(&check, (void *)&regs, sizeof(sh2regs_struct), 1, fp);
   SH2SetRegisters(context, &regs);

   /* Loading a state sets yabsys.IsSSH2Running and the slave registers directly,
      without YabauseStartSlave(). The is_ssh2_running field is stored in
      addition to the standard format. */

   // Read onchip registers
   if (version < 2) {
     yread(&check, (void *)&context->onchip, sizeof(Onchip_struct)-sizeof(u32)/*CHCR0M*/-sizeof(u32)/*WTCSRM*/ , 1, fp);
   }else if (version == 3) {
      yread(&check, (void *)&context->onchip, sizeof(Onchip_struct)-sizeof(u32)/*WTCSRM*/, 1, fp);
   }else {
     yread(&check, (void *)&context->onchip, sizeof(Onchip_struct), 1, fp);
   }

   // Read internal variables
   yread(&check, (void *)&context->frc, sizeof(context->frc), 1, fp);
   {  // FIXME: backward compatibility hack (see SH2SaveState() comment)
      u32 div = context->frc.shift;
      context->frc.shift = 0;
      while ((div >>= 1) != 0)
         context->frc.shift++;
   }
   yread(&check, (void *)context->interrupts, sizeof(interrupt_struct), MAX_INTERRUPTS, fp);
   yread(&check, (void *)&context->NumberOfInterrupts, sizeof(u32), 1, fp);
   SH2Core->SetInterrupts(context, context->NumberOfInterrupts, context->interrupts);
   yread(&check, (void *)context->AddressArray, sizeof(u32), 0x100, fp);
   yread(&check, (void *)context->DataArray, sizeof(u8), 0x1000, fp);
   yread(&check, (void *)&context->delay, sizeof(u32), 1, fp);
   yread(&check, (void *)&context->cycles, sizeof(u32), 1, fp);
   yread(&check, (void *)&context->isslave, sizeof(u8), 1, fp);
   yread(&check, (void *)&context->isIdle, sizeof(u8), 1, fp);
   yread(&check, (void *)&context->instruction, sizeof(u16), 1, fp);

   #if 0 //defined(SH2_DYNAREC)
   if(SH2Core->id==2) {
     invalidate_all_pages();
     if (context->isslave == 1) {
       // If the slave SH2 isn't running, make sure the dynarec stops it
       if(!yabsys.IsSSH2Running) SH2Core->Reset(SSH2);
     }
   }
   #endif

   if (version >= 3) {
     yread(&check, (void *)&context->dma_ch0.copy_clock, sizeof(u32), 1, fp);
     yread(&check, (void *)&context->dma_ch1.copy_clock, sizeof(u32), 1, fp);
   }
   /* [yabause] the data cache: AddressArray and DataArray hold it since version 5; older states had other
      contents there, so their cache starts empty */
   if (version >= 5)
     yread(&check, (void *)context->DcLru, sizeof(u8), 64, fp);
   else
     SH2DCachePurgeAll(context);
   yabsys.frame_count = 0;
   return size;
}



void SH2DumpHistory(SH2_struct *context){

#ifdef DMPHISTORY
	FILE * history = NULL;
#if defined(ANDROID)
	history = fopen("/mnt/sdcard/history.txt", "w");
#else
        history = fopen("history.txt", "w");
#endif
	if (history){
		int i;
		int index = context->pchistory_index;
		for (i = 0; i < (MAX_DMPHISTORY - 1); i++){
		  char lineBuf[128];
		  SH2Disasm(context->pchistory[(index & (MAX_DMPHISTORY - 1))], MappedMemoryReadWord(context->pchistory[(index & (MAX_DMPHISTORY - 1))],NULL), 0, NULL /*&context->regshistory[index & 0xFF]*/, lineBuf);
		  fprintf(history,lineBuf);
		  fprintf(history, "\n");
		  index--;
	    }
		fclose(history);
	}
#endif
}

//////////////////////////////////////////////////////////////////////////////
