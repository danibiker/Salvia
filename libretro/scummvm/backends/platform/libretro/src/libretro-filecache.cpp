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

/* This file does not use any ScummVM header on purpose: it needs the native
 * threads, whose headers clash with them. */

#if defined(_XBOX)
#include <xtl.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <errno.h>
#include <pthread.h>
#include <time.h>
#include <strings.h>
#endif

#include <stdlib.h>
#include <string.h>

#include <streams/file_stream.h>
#include <features/features_cpu.h>

#include "backends/platform/libretro/include/libretro-filecache.h"

#define BLOCK_SIZE       LIBRETRO_FILECACHE_BLOCK
#define HASH_SIZE        1024
#define HI_QUEUE         64     /* blocks somebody waits for */
#define LO_QUEUE         32     /* read ahead */
#define REQUEST_BLOCKS   16     /* blocks of one read queued at once */
#define READ_AHEAD_MAX   4
#define IDLE_FILES       8      /* closed files kept open */
#define IDLE_FILE_MIN    (4 * 1024 * 1024)
#define MIN_BLOCKS       32     /* enough for the queues, whatever the size asked for */
#define KEEP_ALIVE_MS    5000
#define KEEP_ALIVE_STOP  60000  /* no keep alive when nobody reads */

/* ------------------------------------------------------------------ */
/* Threads                                                             */
/* ------------------------------------------------------------------ */

static void reader_main(void);

/* The names below are too common to let them out of this file */
namespace {

#if defined(_WIN32) || defined(_XBOX)

class Lock {
public:
	Lock() { InitializeCriticalSection(&_cs); }
	~Lock() { DeleteCriticalSection(&_cs); }
	void enter() { EnterCriticalSection(&_cs); }
	void leave() { LeaveCriticalSection(&_cs); }
private:
	CRITICAL_SECTION _cs;
};

/* Auto reset event */
class Signal {
public:
	Signal() { _h = CreateEvent(NULL, FALSE, FALSE, NULL); }
	~Signal() { CloseHandle(_h); }
	void set() { SetEvent(_h); }
	void wait(unsigned ms) { WaitForSingleObject(_h, ms); }
private:
	HANDLE _h;
};

DWORD WINAPI reader_entry(LPVOID) {
	reader_main();
	return 0;
}

class ReaderThread {
public:
	ReaderThread() : _h(NULL) {}
	bool start() {
#ifdef _XBOX
		_h = CreateThread(NULL, 64 * 1024, reader_entry, NULL, CREATE_SUSPENDED, NULL);
		if (!_h)
			return false;
		/* Hardware thread of the frontend's own disk work (IO_THREAD in Salvia);
		 * it is asleep in the disk driver most of the time. */
		XSetThreadProcessor(_h, 4);
		SetThreadPriority(_h, THREAD_PRIORITY_ABOVE_NORMAL);
		ResumeThread(_h);
#else
		_h = CreateThread(NULL, 0, reader_entry, NULL, 0, NULL);
#endif
		return _h != NULL;
	}
	void join() {
		if (_h) {
			WaitForSingleObject(_h, INFINITE);
			CloseHandle(_h);
			_h = NULL;
		}
	}
private:
	HANDLE _h;
};

int path_compare(const char *a, const char *b) { return _stricmp(a, b); }

#else

class Lock {
public:
	Lock() { pthread_mutex_init(&_m, NULL); }
	~Lock() { pthread_mutex_destroy(&_m); }
	void enter() { pthread_mutex_lock(&_m); }
	void leave() { pthread_mutex_unlock(&_m); }
private:
	pthread_mutex_t _m;
};

class Signal {
public:
	Signal() : _set(false) {
		pthread_mutex_init(&_m, NULL);
		pthread_cond_init(&_c, NULL);
	}
	~Signal() {
		pthread_cond_destroy(&_c);
		pthread_mutex_destroy(&_m);
	}
	void set() {
		pthread_mutex_lock(&_m);
		_set = true;
		pthread_cond_signal(&_c);
		pthread_mutex_unlock(&_m);
	}
	void wait(unsigned ms) {
		struct timespec t;
		clock_gettime(CLOCK_REALTIME, &t);
		t.tv_sec += ms / 1000;
		t.tv_nsec += (long)(ms % 1000) * 1000000;
		if (t.tv_nsec >= 1000000000) {
			t.tv_sec++;
			t.tv_nsec -= 1000000000;
		}
		pthread_mutex_lock(&_m);
		while (!_set) {
			if (pthread_cond_timedwait(&_c, &_m, &t) == ETIMEDOUT)
				break;
		}
		_set = false;
		pthread_mutex_unlock(&_m);
	}
private:
	pthread_mutex_t _m;
	pthread_cond_t _c;
	bool _set;
};

void *reader_entry(void *) {
	reader_main();
	return NULL;
}

class ReaderThread {
public:
	ReaderThread() : _started(false) {}
	bool start() {
		_started = pthread_create(&_t, NULL, reader_entry, NULL) == 0;
		return _started;
	}
	void join() {
		if (_started)
			pthread_join(_t, NULL);
		_started = false;
	}
private:
	pthread_t _t;
	bool _started;
};

int path_compare(const char *a, const char *b) { return strcmp(a, b); }

#endif

/* ------------------------------------------------------------------ */
/* State                                                               */
/* ------------------------------------------------------------------ */

enum BlockState {
	kBlockFree,
	kBlockQueued,
	kBlockLoading,
	kBlockReady,
	kBlockError
};

struct Block {
	LibretroCacheFile *file;
	int64_t index;
	uint32_t len;
	uint32_t last_use;
	BlockState state;
	bool urgent;         /* already in the queue of the wanted ones */
	Block *hash_next;
	Block *list_next;
	uint8_t *data;
};

} // End of anonymous namespace

struct LibretroCacheFile {
	char *path;
	RFILE *handle;      /* only the reader thread moves it once open */
	int64_t size;
	int64_t handle_pos; /* reader thread */
	int refs;
	uint32_t last_use;
	bool stale;         /* written meanwhile: not to be shared with new opens */
	LibretroCacheFile *next;
};

namespace {

struct Queue {
	Block *items[HI_QUEUE];
	unsigned head, count, capacity;

	void init(unsigned cap) { head = count = 0; capacity = cap; }
	bool push(Block *b) {
		if (count >= capacity)
			return false;
		items[(head + count++) % HI_QUEUE] = b;
		return true;
	}
	Block *pop() {
		if (!count)
			return NULL;
		Block *b = items[head];
		head = (head + 1) % HI_QUEUE;
		count--;
		return b;
	}
};

struct Cache {
	Lock lock;
	Signal work; /* something queued */
	Signal done; /* a block was finished */
	ReaderThread thread;
	bool thread_ok;
	bool quit;
	Queue hi, lo;
	Block *hash[HASH_SIZE];
	Block *blocks;       /* every block, whatever its state */
	unsigned num_blocks;
	uint32_t tick;
	LibretroCacheFile *files;
	uint32_t last_request_ms;
	LibretroCacheStats stats;
};

} // End of anonymous namespace

static Cache *cache = NULL;
static size_t cache_max_blocks = 0;
static void (*cache_wait_hook)(void) = NULL;

static uint32_t now_ms(void) {
	return (uint32_t)(cpu_features_get_time_usec() / 1000);
}

static unsigned hash_of(const LibretroCacheFile *file, int64_t index) {
	return (unsigned)((((size_t)file >> 4) * 31 + (size_t)index) % HASH_SIZE);
}

static Block *find_block(LibretroCacheFile *file, int64_t index) {
	for (Block *b = cache->hash[hash_of(file, index)]; b; b = b->hash_next) {
		if (b->file == file && b->index == index)
			return b;
	}
	return NULL;
}

static void unhash_block(Block *b) {
	if (!b->file)
		return;
	for (Block **p = &cache->hash[hash_of(b->file, b->index)]; *p; p = &(*p)->hash_next) {
		if (*p == b) {
			*p = b->hash_next;
			break;
		}
	}
	b->hash_next = NULL;
	b->file = NULL;
	b->state = kBlockFree;
}

/* Lock held. The stream went somewhere else: what was about to be read ahead
 * for it would only make the disk go back and forth. */
static void drop_read_ahead(LibretroCacheFile *file) {
	for (unsigned i = 0; i < cache->lo.count; ++i) {
		Block *b = cache->lo.items[(cache->lo.head + i) % HI_QUEUE];
		/* An outdated entry may point to a block now wanted, leave it alone */
		if (b->file == file && b->state == kBlockQueued && !b->urgent)
			unhash_block(b);
	}
}

/* Lock held. Takes a new or recycled block and queues it. */
static Block *request_block(LibretroCacheFile *file, int64_t index, bool wanted) {
	Block *b = find_block(file, index);
	if (b) {
		/* Somebody is waiting now for a block that was only read ahead. The old
		 * entry of the other queue is ignored when its turn comes. */
		if (wanted && b->state == kBlockQueued && !b->urgent)
			b->urgent = cache->hi.push(b);
		return b;
	}

	if (!wanted && cache->lo.count >= cache->lo.capacity)
		return NULL;
	if (wanted && cache->hi.count >= cache->hi.capacity)
		return NULL;

	b = NULL;
	if (cache->num_blocks < cache_max_blocks || cache->num_blocks < MIN_BLOCKS) {
		b = (Block *)calloc(1, sizeof(Block));
		if (b) {
			b->data = (uint8_t *)malloc(BLOCK_SIZE);
			if (!b->data) {
				free(b);
				b = NULL;
			} else {
				b->list_next = cache->blocks;
				cache->blocks = b;
				cache->num_blocks++;
			}
		}
	}
	if (!b) {
		for (Block *i = cache->blocks; i; i = i->list_next) {
			if (i->state == kBlockFree) {
				b = i;
				break;
			}
			if ((i->state == kBlockReady || i->state == kBlockError) &&
			        (!b || (int32_t)(i->last_use - b->last_use) < 0))
				b = i;
		}
		if (!b)
			return NULL;
		unhash_block(b);
	}

	b->file = file;
	b->index = index;
	b->len = 0;
	b->last_use = ++cache->tick;
	b->state = kBlockQueued;
	b->urgent = wanted;
	const unsigned h = hash_of(file, index);
	b->hash_next = cache->hash[h];
	cache->hash[h] = b;
	if (wanted)
		cache->hi.push(b);
	else
		cache->lo.push(b);
	return b;
}

/* ------------------------------------------------------------------ */
/* Reader thread                                                       */
/* ------------------------------------------------------------------ */

static int64_t read_at(LibretroCacheFile *file, int64_t pos, void *buf, int64_t len) {
	if (file->handle_pos != pos) {
		if (filestream_seek(file->handle, pos, RETRO_VFS_SEEK_POSITION_START) < 0) {
			file->handle_pos = -1;
			return -1;
		}
	}
	const int64_t got = filestream_read(file->handle, buf, len);
	file->handle_pos = got < 0 ? -1 : pos + got;
	return got;
}

#ifdef _XBOX
/* A hard disk (or USB drive) left alone for ~15 s takes ~330 ms to answer the
 * next read. With the music coming from RAM that would happen quite often, so
 * read a bit now and then, each time from a different place because the system
 * also has a small cache. Lock held on entry and on exit. */
static void keep_alive(void) {
	static uint8_t dummy[4096];
	static int64_t where = 0;
	LibretroCacheFile *file = NULL;
	if (now_ms() - cache->last_request_ms > KEEP_ALIVE_STOP)
		return;
	for (LibretroCacheFile *i = cache->files; i; i = i->next) {
		if (!file || i->size > file->size)
			file = i;
	}
	if (!file || file->size < IDLE_FILE_MIN)
		return;
	file->refs++;
	cache->lock.leave();
	where += 1024 * 1024 + 4096;
	read_at(file, (where % (file->size - 4096)) & ~(int64_t)4095, dummy, sizeof(dummy));
	cache->lock.enter();
	file->refs--;
}
#endif

static void reader_main(void) {
	cache->lock.enter();
	while (!cache->quit) {
		Block *b = cache->hi.pop();
		if (!b)
			b = cache->lo.pop();
		if (!b) {
			cache->lock.leave();
#ifdef _XBOX
			const uint32_t t = now_ms();
			cache->work.wait(KEEP_ALIVE_MS);
			cache->lock.enter();
			if (!cache->quit && !cache->hi.count && !cache->lo.count && now_ms() - t >= KEEP_ALIVE_MS)
				keep_alive();
#else
			cache->work.wait(1000);
			cache->lock.enter();
#endif
			continue;
		}
		if (b->state != kBlockQueued)
			continue; /* already read through the other queue, or dropped */

		LibretroCacheFile *file = b->file;
		const int64_t pos = b->index * BLOCK_SIZE;
		const int64_t left = file->size - pos;
		const int64_t want = left < BLOCK_SIZE ? left : BLOCK_SIZE;
		b->state = kBlockLoading;
		cache->stats.blocks_read++;
		cache->lock.leave();

		const int64_t got = read_at(file, pos, b->data, want);

		cache->lock.enter();
		b->len = got > 0 ? (uint32_t)got : 0;
		b->state = got == want ? kBlockReady : kBlockError;
		cache->done.set();
	}
	cache->lock.leave();
}

/* ------------------------------------------------------------------ */
/* Interface                                                           */
/* ------------------------------------------------------------------ */

static bool cache_init(void) {
	if (cache)
		return cache->thread_ok;
	cache = new Cache;
	cache->quit = false;
	cache->hi.init(HI_QUEUE);
	cache->lo.init(LO_QUEUE);
	memset(cache->hash, 0, sizeof(cache->hash));
	cache->blocks = NULL;
	cache->num_blocks = 0;
	cache->tick = 0;
	cache->files = NULL;
	cache->last_request_ms = now_ms();
	memset(&cache->stats, 0, sizeof(cache->stats));
	cache->thread_ok = cache->thread.start();
	return cache->thread_ok;
}

/* Lock held. Waits until no block of the file is being read and drops them all. */
static void drop_blocks(LibretroCacheFile *file) {
	for (;;) {
		bool busy = false;
		for (Block *b = cache->blocks; b; b = b->list_next) {
			if (b->file != file)
				continue;
			if (b->state == kBlockLoading)
				busy = true;
			else
				unhash_block(b);
		}
		/* The keep alive read holds a reference, too */
		if (!busy && file->refs == 0)
			return;
		cache->lock.leave();
		cache->done.wait(1);
		cache->lock.enter();
	}
}

/* Lock held, refs == 0 */
static void destroy_file(LibretroCacheFile *file) {
	for (LibretroCacheFile **p = &cache->files; *p; p = &(*p)->next) {
		if (*p == file) {
			*p = file->next;
			break;
		}
	}
	drop_blocks(file);
	filestream_close(file->handle);
	free(file->path);
	delete file;
}

/* Lock held. Closes the least recently used files nobody has open. */
static void trim_idle_files(unsigned keep) {
	for (;;) {
		unsigned idle = 0;
		LibretroCacheFile *oldest = NULL;
		for (LibretroCacheFile *i = cache->files; i; i = i->next) {
			if (i->refs)
				continue;
			idle++;
			if (!oldest || (int32_t)(i->last_use - oldest->last_use) < 0)
				oldest = i;
		}
		if (idle <= keep)
			return;
		destroy_file(oldest);
	}
}

void libretro_filecache_set_size(size_t bytes) {
	cache_max_blocks = bytes / BLOCK_SIZE;
	if (!cache)
		return;
	cache->lock.enter();
	if (!cache_max_blocks)
		trim_idle_files(0);
	/* Give memory back if it was made smaller */
	Block **p = &cache->blocks;
	while (*p) {
		Block *b = *p;
		if (cache->num_blocks > cache_max_blocks && cache->num_blocks > MIN_BLOCKS && b->state != kBlockQueued && b->state != kBlockLoading) {
			unhash_block(b);
			/* It may still be in a queue with an outdated entry */
			bool queued = false;
			for (unsigned i = 0; i < cache->hi.count; ++i)
				queued |= cache->hi.items[(cache->hi.head + i) % HI_QUEUE] == b;
			for (unsigned i = 0; i < cache->lo.count; ++i)
				queued |= cache->lo.items[(cache->lo.head + i) % HI_QUEUE] == b;
			if (!queued) {
				*p = b->list_next;
				cache->num_blocks--;
				free(b->data);
				free(b);
				continue;
			}
		}
		p = &b->list_next;
	}
	cache->lock.leave();
}

bool libretro_filecache_enabled(void) {
	return cache_max_blocks != 0;
}

void libretro_filecache_set_wait_hook(void (*hook)(void)) {
	cache_wait_hook = hook;
}

LibretroCacheFile *libretro_filecache_open(const char *path) {
	if (!libretro_filecache_enabled() || !cache_init())
		return NULL;

	cache->lock.enter();
	for (LibretroCacheFile *i = cache->files; i; i = i->next) {
		if (!i->stale && !path_compare(i->path, path)) {
			i->refs++;
			i->last_use = ++cache->tick;
			cache->lock.leave();
			return i;
		}
	}
	cache->lock.leave();

	RFILE *handle = filestream_open(path, RETRO_VFS_FILE_ACCESS_READ, RETRO_VFS_FILE_ACCESS_HINT_NONE);
	if (!handle)
		return NULL;
	const int64_t size = filestream_get_size(handle);
	if (size < 0) {
		filestream_close(handle);
		return NULL;
	}

	LibretroCacheFile *file = new LibretroCacheFile;
	file->path = strdup(path);
	file->handle = handle;
	file->size = size;
	file->handle_pos = -1;
	file->refs = 1;
	file->stale = false;

	cache->lock.enter();
	cache->stats.opens++;
	file->last_use = ++cache->tick;
	file->next = cache->files;
	cache->files = file;
	cache->lock.leave();
	return file;
}

void libretro_filecache_close(LibretroCacheFile *file) {
	if (!cache)
		return; /* already released by libretro_filecache_deinit() */
	cache->lock.enter();
	file->last_use = ++cache->tick;
	file->refs--;
	/* Big files are data files, which the engines tend to open again and again.
	 * They stay open with their blocks. */
	if (file->refs <= 0 && (file->stale || file->size < IDLE_FILE_MIN || !libretro_filecache_enabled()))
		destroy_file(file);
	else
		trim_idle_files(IDLE_FILES);
	cache->lock.leave();
}

int64_t libretro_filecache_size(const LibretroCacheFile *file) {
	return file->size;
}

int64_t libretro_filecache_read(LibretroCacheFile *file, int64_t pos, void *buf, size_t len, int64_t *last_block) {
	uint8_t *out = (uint8_t *)buf;
	int64_t done = 0;

	if (pos < 0)
		return -1;
	if (pos >= file->size)
		return 0;
	if ((int64_t)len > file->size - pos)
		len = (size_t)(file->size - pos);

	const int64_t file_blocks = (file->size + BLOCK_SIZE - 1) / BLOCK_SIZE;
	uint64_t wait_start = 0;

	if (!cache)
		return -1;

	while (len) {
		const int64_t index = pos / BLOCK_SIZE;
		const uint32_t offset = (uint32_t)(pos % BLOCK_SIZE);
		bool queued = false;

		cache->lock.enter();
		if (index != *last_block && index != *last_block + 1 && !find_block(file, index))
			drop_read_ahead(file);
		Block *b = request_block(file, index, true);

		if (b && b->state != kBlockReady && b->state != kBlockError) {
			/* The rest of this read, so the reader does not stop between blocks */
			const int64_t last = (pos + (int64_t)len - 1) / BLOCK_SIZE;
			for (int64_t i = index + 1; i <= last && i < index + REQUEST_BLOCKS; ++i)
				request_block(file, i, true);
			queued = true;
		}

		if (index != *last_block) {
			/* New block for this stream: read ahead, more if it is sequential */
			const int64_t ahead = index == *last_block + 1 ? READ_AHEAD_MAX : 1;
			for (int64_t i = index + 1; i <= index + ahead && i < file_blocks; ++i)
				queued |= request_block(file, i, false) != NULL;
			*last_block = index;
			cache->last_request_ms = now_ms();
		}

		if (b && b->state == kBlockReady) {
			b->last_use = ++cache->tick;
			uint32_t chunk = b->len - offset;
			if (chunk > len)
				chunk = (uint32_t)len;
			memcpy(out, b->data + offset, chunk);
			cache->lock.leave();
			if (queued)
				cache->work.set();
			if (wait_start) {
				cache->stats.wait_usec += cpu_features_get_time_usec() - wait_start;
				wait_start = 0;
			}
			out += chunk;
			pos += chunk;
			len -= chunk;
			done += chunk;
			continue;
		}

		if (!b && !cache->num_blocks) {
			/* Not even one block of memory */
			cache->lock.leave();
			return done ? done : -1;
		}

		if (b && b->state == kBlockError) {
			unhash_block(b);
			cache->lock.leave();
			return done ? done : -1;
		}
		cache->lock.leave();
		cache->work.set();

		if (!wait_start) {
			wait_start = cpu_features_get_time_usec();
			cache->stats.waits++;
		}
		/* The hook may run other code of the core that also reads files, so
		 * everything is looked up again afterwards. */
		if (cache_wait_hook)
			cache_wait_hook();
		cache->done.wait(2);
	}
	return done;
}

void libretro_filecache_invalidate(const char *path) {
	if (!cache)
		return;
	cache->lock.enter();
	for (LibretroCacheFile *i = cache->files; i; i = i->next) {
		if (i->stale || path_compare(i->path, path))
			continue;
		if (i->refs)
			i->stale = true;
		else
			destroy_file(i);
		break;
	}
	cache->lock.leave();
}

void libretro_filecache_get_stats(LibretroCacheStats *stats) {
	if (cache)
		*stats = cache->stats;
	else
		memset(stats, 0, sizeof(*stats));
}

void libretro_filecache_deinit(void) {
	if (!cache)
		return;
	cache->lock.enter();
	cache->quit = true;
	cache->lock.leave();
	cache->work.set();
	cache->thread.join();

	while (cache->files) {
		LibretroCacheFile *file = cache->files;
		cache->files = file->next;
		filestream_close(file->handle);
		free(file->path);
		delete file;
	}
	while (cache->blocks) {
		Block *b = cache->blocks;
		cache->blocks = b->list_next;
		free(b->data);
		free(b);
	}
	delete cache;
	cache = NULL;
}
