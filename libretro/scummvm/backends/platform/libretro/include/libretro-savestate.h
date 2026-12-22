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

#ifndef LIBRETRO_SAVESTATE_H
#define LIBRETRO_SAVESTATE_H

/* No ScummVM headers here: libretro-core.cpp includes the Xbox 360 SDK first,
 * which redefines FORCEINLINE as static, and common/stream.h does not compile
 * after that. */
#include <stddef.h>

/*
 * libretro savestates on top of the saved games of the engines.
 *
 * ScummVM can't dump its memory, but almost every engine can save and load a
 * game at (nearly) any moment, the way the Global Main Menu does. A savestate
 * is that saved game: the engine is asked to save to a slot, and while it does
 * the save file manager keeps in memory whatever is written instead of
 * creating files. Loading works the other way round. The real slots of the
 * user are never touched.
 */

/* Fixed size of a state: the frontend asks for it before saving and before
 * loading, and both have to match. */
#define LIBRETRO_STATE_SIZE (4 * 1024 * 1024)

namespace Common {
class SaveFileManager;
}

/* The save file manager that does it */
Common::SaveFileManager *retro_create_savefile_manager(void);

/* Emulation thread, at the point where the engine polls the events: runs the
 * pending request, if any. */
void retro_state_poll(void);

/* Frontend thread */
bool retro_state_available(void);
bool retro_state_save(void *data, size_t size);
bool retro_state_load(const void *data, size_t size);

#endif
