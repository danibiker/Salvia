/*
 *    Stack-less Just-In-Time compiler
 *
 *    Copyright Zoltan Herczeg (hzmester@freemail.hu). All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without modification, are
 * permitted provided that the following conditions are met:
 *
 *   1. Redistributions of source code must retain the above copyright notice, this list of
 *      conditions and the following disclaimer.
 *
 *   2. Redistributions in binary form must reproduce the above copyright notice, this list
 *      of conditions and the following disclaimer in the documentation and/or other materials
 *      provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER(S) AND CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT
 * SHALL THE COPYRIGHT HOLDER(S) OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
 * TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
 * BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 * ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
   Executable memory for the Xbox 360 (added for mame2003-plus / Salvia).

   Two ways to get the chunks, chosen when the core is built:

   - default: the chunks come from a static array of
     SLJIT_XBOX_EXEC_ARENA_SIZE bytes in the image (the way the PowerPC
     dynarec of pcsxr-360 gets its code memory), handed out in pages of
     CHUNK_SIZE bytes. The array costs its size in memory as soon as the
     module is loaded, used or not.

   - SLJIT_XBOX_EXEC_VIRTUALALLOC: VirtualAlloc(PAGE_EXECUTE_READWRITE)
     for each chunk, as the Windows allocator of sljit does. On the console
     it was tested on, the memory it returns (at 0x00080000) does not run
     code: the first instruction fetch faults (access violation).

   Which one runs code depends on the console's memory protection: the
   sljit self test (sljit_mame_selftest) tells.

   SLJIT_XBOX_EXEC_ALLOC_HOOK (tests only): alloc_chunk/free_chunk are
   provided by the program, for running this file outside the console.
*/

#define SLJIT_UPDATE_WX_FLAGS(from, to, enable_exec)

#if defined(SLJIT_XBOX_EXEC_ALLOC_HOOK)

void *sljit_xbox_test_alloc_chunk(sljit_uw size);
void sljit_xbox_test_free_chunk(void *chunk, sljit_uw size);

static SLJIT_INLINE void* alloc_chunk(sljit_uw size)
{
	return sljit_xbox_test_alloc_chunk(size);
}

static SLJIT_INLINE void free_chunk(void *chunk, sljit_uw size)
{
	sljit_xbox_test_free_chunk(chunk, size);
}

#elif !defined(SLJIT_XBOX_EXEC_VIRTUALALLOC)

#ifndef SLJIT_XBOX_EXEC_ARENA_SIZE
#define SLJIT_XBOX_EXEC_ARENA_SIZE	(32 * 1024 * 1024)	/* Killer Instinct filled 16 MB */
#endif

#define SLJIT_XBOX_EXEC_PAGE		0x10000
#define SLJIT_XBOX_EXEC_PAGES		(SLJIT_XBOX_EXEC_ARENA_SIZE / SLJIT_XBOX_EXEC_PAGE)

__declspec(align(128)) static sljit_u8 sljit_xbox_exec_arena[SLJIT_XBOX_EXEC_ARENA_SIZE + SLJIT_XBOX_EXEC_PAGE];
/* number of pages of the chunk that starts at a page, 0 = free */
static sljit_u16 sljit_xbox_exec_used[SLJIT_XBOX_EXEC_PAGES];

static sljit_u8 *sljit_xbox_exec_base(void)
{
	return (sljit_u8 *)(((size_t)sljit_xbox_exec_arena + SLJIT_XBOX_EXEC_PAGE - 1) & ~(size_t)(SLJIT_XBOX_EXEC_PAGE - 1));
}

static void* alloc_chunk(sljit_uw size)
{
	sljit_uw pages = (size + SLJIT_XBOX_EXEC_PAGE - 1) / SLJIT_XBOX_EXEC_PAGE;
	sljit_uw start = 0, i;

	while (start + pages <= SLJIT_XBOX_EXEC_PAGES) {
		for (i = 0; i < pages; i++)
			if (sljit_xbox_exec_used[start + i])
				break;

		if (i == pages) {
			for (i = 0; i < pages; i++)
				sljit_xbox_exec_used[start + i] = (sljit_u16)(i == 0 ? pages : 0xffff);
			return sljit_xbox_exec_base() + start * SLJIT_XBOX_EXEC_PAGE;
		}

		/* skip the page in use */
		start += i + 1;
	}

	return NULL;
}

static void free_chunk(void *chunk, sljit_uw size)
{
	sljit_uw start = (sljit_uw)((sljit_u8 *)chunk - sljit_xbox_exec_base()) / SLJIT_XBOX_EXEC_PAGE;
	sljit_uw pages = sljit_xbox_exec_used[start], i;
	SLJIT_UNUSED_ARG(size);

	for (i = 0; i < pages; i++)
		sljit_xbox_exec_used[start + i] = 0;
}

#else /* VirtualAlloc */

static SLJIT_INLINE void* alloc_chunk(sljit_uw size)
{
	return VirtualAlloc(NULL, (SIZE_T)size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
}

static SLJIT_INLINE void free_chunk(void *chunk, sljit_uw size)
{
	SLJIT_UNUSED_ARG(size);
	VirtualFree(chunk, 0, MEM_RELEASE);
}

#endif

#include "sljitExecAllocatorCore.c"
