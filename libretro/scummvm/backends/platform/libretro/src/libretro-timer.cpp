/* Copyright (C) 2023 Giovanni Cascione <ing.cascione@gmail.com>
 *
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

#if defined(__LIBRETRO__)
#include "common/scummsys.h"
#include "common/timer.h"
#include "backends/platform/libretro/include/libretro-os.h"
#include "backends/platform/libretro/include/libretro-threads.h"
#include "backends/platform/libretro/include/libretro-timer.h"
#include "backends/platform/libretro/include/libretro-defs.h"
#include "backends/platform/libretro/include/libretro-d3d9.h"
#include "engines/engine.h"

/* Longest time without giving the frontend a frame while loading. Every one
 * can cost a whole frame (the frontend waits for the vertical blank), hence
 * not as often as in normal operation, but still well below what the audio
 * queues of the engines and of the frontend hold. */
#define IO_YIELD_MS 24

int retro_mutex_depth = 0;

LibretroTimerManager::LibretroTimerManager(uint32 refresh_rate) {
	_interval = 1000 / refresh_rate / 2;
	_nextSwitchTime = _interval + g_system->getMillis();
	_resumeTime = g_system->getMillis();
	_spentOnMainThread = 0;
	_threadSwitchCaller = 0;
	_inHandler = false;
}

void LibretroTimerManager::resumed(uint32 left) {
	_resumeTime = g_system->getMillis();
	_spentOnMainThread = _resumeTime - left;
	_nextSwitchTime = _resumeTime + _interval;
	const bool nested = _inHandler;
	_inHandler = true;
	handler();
	_inHandler = nested;
}

void LibretroTimerManager::switchThread(uint8 caller) {
	const uint32 left = g_system->getMillis();
	_threadSwitchCaller = caller;
#ifdef USE_OPENGL
	if (retro_consume_context_reset())
		LIBRETRO_G_SYSTEM->resetGraphicsContext();
#endif
	LIBRETRO_G_SYSTEM->refreshScreen();
	retro_switch_to_main_thread();
	resumed(left);
}

/* The engine is in the middle of reading a file: like a switch, but the screen
 * is not refreshed because it may be half drawn. */
void LibretroTimerManager::ioYield(void) {
	if (_inHandler)
		return;
	const uint32 left = g_system->getMillis();
	if (left - _resumeTime < IO_YIELD_MS)
		return;
	retro_switch_to_main_thread();
	resumed(left);
}

/* On other platforms the timers and the mixer run in their own threads, so the
 * engines already protect what they share with them with mutexes. This is the
 * same, only that the "other threads" get their turn here: never with a mutex
 * held, which includes the timer procedures themselves. Neither in the middle
 * of drawing with Direct3D, which would have to be interrupted. */
void retro_io_yield(void) {
	if (retro_mutex_depth > 0 || rd3d_frame_open() || !g_engine || !g_system || !retro_emu_thread_is_current())
		return;
	((LibretroTimerManager *)g_system->getTimerManager())->ioYield();
}

bool LibretroTimerManager::checkThread(uint8 caller) {
	if (g_system->getMillis() >= _nextSwitchTime) {
		switchThread(caller);
		return true;
	} else
		return false;
}

uint32 LibretroTimerManager::timeToNextSwitch(void) {
	uint32 now = g_system->getMillis();
	return _nextSwitchTime > now ? _nextSwitchTime - now : 0;
}

uint32 LibretroTimerManager::spentOnMainThread(void) {
	return _spentOnMainThread;
}

uint8 LibretroTimerManager::getThreadSwitchCaller(void) {
	return _threadSwitchCaller;
}
#endif
