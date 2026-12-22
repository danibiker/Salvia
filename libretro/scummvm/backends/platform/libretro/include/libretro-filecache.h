/*
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef LIBRETRO_FILECACHE_H
#define LIBRETRO_FILECACHE_H

#include <stddef.h>
#include <stdint.h>

/*
 * RAM cache and background reader for the files opened for reading.
 *
 * Why: engines read their data files with lots of tiny seek + read pairs (the
 * iMUSE Digital bundles of The Curse of Monkey Island read the block table of
 * a song with ~1500 seeks). Every fseek() throws the stdio buffer away, so
 * each one costs a real 4 KB disk read. A PC hides that behind the system's
 * file cache; an Xbox 360 does not, and the whole core (audio included) stops
 * meanwhile.
 *
 * How: files are read in blocks of LIBRETRO_FILECACHE_BLOCK bytes which are
 * kept in RAM (least recently used ones are recycled). A reader thread does
 * all the disk work and also fetches the next blocks of the streams that are
 * read sequentially. While the emulation waits for a block, the wait hook lets
 * the core keep the audio and the video going.
 *
 * The functions are called from the frontend's thread(s) one at a time; only
 * the internal reader thread runs concurrently.
 */

#define LIBRETRO_FILECACHE_BLOCK (64 * 1024)

struct LibretroCacheFile;

struct LibretroCacheStats {
	uint32_t blocks_read;  /* blocks read from disk */
	uint32_t waits;        /* times the caller had to wait for the disk */
	uint64_t wait_usec;    /* total time waited */
	uint32_t opens;        /* files really opened */
};

/* Size of the cache in bytes; 0 disables it (files already open keep using
 * the blocks they need). */
void libretro_filecache_set_size(size_t bytes);
bool libretro_filecache_enabled(void);

/* Called repeatedly while waiting for the disk, never with a lock held. */
void libretro_filecache_set_wait_hook(void (*hook)(void));

/* NULL if the file can't be opened (or can't be cached: size unknown). */
LibretroCacheFile *libretro_filecache_open(const char *path);
void libretro_filecache_close(LibretroCacheFile *file);
int64_t libretro_filecache_size(const LibretroCacheFile *file);

/* Reads up to len bytes at pos; returns the bytes read or -1. last_block is a
 * per stream value, initially -1, used to detect sequential reads. */
int64_t libretro_filecache_read(LibretroCacheFile *file, int64_t pos, void *buf, size_t len, int64_t *last_block);

/* The file is about to be written: forget what is known about it. */
void libretro_filecache_invalidate(const char *path);

void libretro_filecache_get_stats(LibretroCacheStats *stats);

/* Stops the reader thread and frees everything. No stream may be open. */
void libretro_filecache_deinit(void);

#endif
