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

#define FORBIDDEN_SYMBOL_ALLOW_ALL

#include <libretro.h>
#include <features/features_cpu.h>

#include "common/scummsys.h"
#include "backends/platform/libretro/include/libretro-d3d9.h"
#include "backends/platform/libretro/include/libretro-savestate.h"
#include "backends/platform/libretro/include/libretro-core.h"
#include "backends/platform/libretro/include/libretro-threads.h"

#include "backends/saves/default/default-saves.h"
#include "common/array.h"
#include "common/compression/deflate.h"
#include "common/config-manager.h"
#include "common/endian.h"
#include "common/memstream.h"
#include "common/ptr.h"
#include "common/system.h"
#include "engines/engine.h"
#include "engines/metaengine.h"
#include "gui/gui-manager.h"

#define STATE_MAGIC        MKTAG('S', 'V', 'L', 'S')
#define STATE_VERSION      1
#define STATE_TARGET_LEN   64
#define STATE_HEADER_LEN   (4 + 4 + 4 + 4 + STATE_TARGET_LEN)

/* How long the game is given to reach a point where it can save or load, and
 * to do it. Scripts disable saving for a moment quite often. */
#define STATE_ALLOWED_MS   500
#define STATE_DONE_MS      10000

struct StateFile {
	Common::String name;
	Common::Array<byte> data;
};
typedef Common::SharedPtr<StateFile> StateFilePtr;

enum StateMode {
	kStateIdle,
	kStateSaving,
	kStateLoading
};

enum StatePhase {
	kPhaseRequested, /* waiting for the engine to allow it */
	kPhaseRunning,   /* the engine was told, it may do it later (SCUMM) */
	kPhaseDone,
	kPhaseFailed
};

static struct {
	StateMode mode;
	StatePhase phase;
	bool busy;        /* inside the engine's save / load function */
	int open;         /* streams open right now */
	int closed;       /* streams already finished */
	Common::Array<StateFilePtr> files;
	Common::String error;
} state;

static StateFilePtr find_state_file(const Common::String &name) {
	for (uint i = 0; i < state.files.size(); ++i) {
		if (state.files[i]->name.equalsIgnoreCase(name))
			return state.files[i];
	}
	return StateFilePtr();
}

/* ------------------------------------------------------------------ */
/* Save files in memory                                                */
/* ------------------------------------------------------------------ */

class LibretroSaveFileManager : public DefaultSaveFileManager {
public:
	Common::InSaveFile *openForLoading(const Common::String &filename) override;
	Common::InSaveFile *openRawFile(const Common::String &filename) override;
	Common::OutSaveFile *openForSaving(const Common::String &filename, bool compress = true) override;
	bool removeSavefile(const Common::String &filename) override;
	bool exists(const Common::String &filename) override;
	Common::StringArray listSavefiles(const Common::String &pattern) override;
};

class StateWriteStream : public Common::MemoryWriteStreamDynamic {
public:
	explicit StateWriteStream(const StateFilePtr &file)
		: Common::MemoryWriteStreamDynamic(DisposeAfterUse::YES), _file(file) {
		state.open++;
	}

	~StateWriteStream() {
		if (size() > 0)
			_file->data = Common::Array<byte>(getData(), (uint)size());
		else
			_file->data.clear();
		state.open--;
		state.closed++;
	}

private:
	StateFilePtr _file;
};

class StateReadStream : public Common::MemoryReadStream {
public:
	explicit StateReadStream(const StateFilePtr &file)
		: Common::MemoryReadStream(file->data.empty() ? nullptr : &file->data[0], file->data.size()), _file(file) {
		state.open++;
	}

	~StateReadStream() {
		state.open--;
		state.closed++;
	}

private:
	StateFilePtr _file; /* keeps the data */
};

Common::OutSaveFile *LibretroSaveFileManager::openForSaving(const Common::String &filename, bool compress) {
	/* While loading, an autosave of the current game goes to the disk as usual */
	if (state.mode != kStateSaving)
		return DefaultSaveFileManager::openForSaving(filename, compress);

	clearError();
	StateFilePtr file = find_state_file(filename);
	if (!file) {
		file = StateFilePtr(new StateFile());
		file->name = filename;
		state.files.push_back(file);
	}
	/* Not compressed: the frontend does it, in the background */
	return new Common::OutSaveFile(new StateWriteStream(file));
}

Common::InSaveFile *LibretroSaveFileManager::openForLoading(const Common::String &filename) {
	if (state.mode != kStateIdle) {
		StateFilePtr file = find_state_file(filename);
		if (file) {
			clearError();
			return Common::wrapCompressedReadStream(new StateReadStream(file));
		}
	}
	return DefaultSaveFileManager::openForLoading(filename);
}

Common::InSaveFile *LibretroSaveFileManager::openRawFile(const Common::String &filename) {
	if (state.mode != kStateIdle) {
		StateFilePtr file = find_state_file(filename);
		if (file) {
			clearError();
			return new StateReadStream(file);
		}
	}
	return DefaultSaveFileManager::openRawFile(filename);
}

bool LibretroSaveFileManager::removeSavefile(const Common::String &filename) {
	if (state.mode == kStateSaving) {
		/* The one of the disk is not to be touched */
		for (uint i = 0; i < state.files.size(); ++i) {
			if (state.files[i]->name.equalsIgnoreCase(filename)) {
				state.files.remove_at(i);
				break;
			}
		}
		return true;
	}
	return DefaultSaveFileManager::removeSavefile(filename);
}

bool LibretroSaveFileManager::exists(const Common::String &filename) {
	if (state.mode != kStateIdle && find_state_file(filename))
		return true;
	return DefaultSaveFileManager::exists(filename);
}

Common::StringArray LibretroSaveFileManager::listSavefiles(const Common::String &pattern) {
	Common::StringArray list = DefaultSaveFileManager::listSavefiles(pattern);
	if (state.mode != kStateIdle) {
		for (uint i = 0; i < state.files.size(); ++i) {
			const Common::String &name = state.files[i]->name;
			bool known = false;
			for (uint j = 0; j < list.size() && !known; ++j)
				known = list[j].equalsIgnoreCase(name);
			if (!known && name.matchString(pattern, true))
				list.push_back(name);
		}
	}
	return list;
}

Common::SaveFileManager *retro_create_savefile_manager(void) {
	return new LibretroSaveFileManager();
}

/* ------------------------------------------------------------------ */
/* Emulation thread                                                    */
/* ------------------------------------------------------------------ */

/* SCUMM shows a message after saving to any slot but the one of the autosaves.
 * For the rest, the last one: some engines treat the first slots in a special
 * way. Anyway no file of the user is involved. */
static int state_slot(void) {
	if (ConfMan.get("engineid").equalsIgnoreCase("scumm"))
		return 0;
	const MetaEngine *meta = g_engine->getMetaEngine();
	const int last = meta ? meta->getMaximumSaveSlot() : 0;
	return last > 0 ? last : 99;
}

static Common::String state_target(void) {
	Common::String id = ConfMan.get("engineid") + ":" + ConfMan.get("gameid");
	if (id.size() >= STATE_TARGET_LEN)
		id = Common::String(id.c_str(), STATE_TARGET_LEN - 1);
	return id;
}

static void state_finish(StatePhase phase, const Common::String &error = Common::String()) {
	state.phase = phase;
	if (!error.empty())
		state.error = error;
}

void retro_state_poll(void) {
	if (state.mode == kStateIdle || state.busy)
		return;

	if (state.phase == kPhaseRunning) {
		/* Back in the main loop of the engine with everything closed */
		if (state.closed > 0 && state.open == 0)
			state_finish(kPhaseDone);
		return;
	}

	if (state.phase != kPhaseRequested || !g_engine || g_gui.isActive() || g_engine->isPaused())
		return;

	const bool saving = state.mode == kStateSaving;
	if (!g_engine->hasFeature(saving ? Engine::kSupportsSavingDuringRuntime : Engine::kSupportsLoadingDuringRuntime)) {
		state_finish(kPhaseFailed, saving ? "this game can only be saved from its own menu" : "this game can only be loaded from its own menu");
		return;
	}

	Common::U32String msg;
	if (!(saving ? g_engine->canSaveGameStateCurrently(&msg) : g_engine->canLoadGameStateCurrently(&msg))) {
		if (!msg.empty())
			state.error = msg.encode();
		return; /* maybe in the next one */
	}
	state.error.clear();

	state.busy = true;
	state.phase = kPhaseRunning;
	const Common::Error result = saving ? g_engine->saveGameState(state_slot(), "libretro", false) : g_engine->loadGameState(state_slot());
	state.busy = false;

	if (result.getCode() != Common::kNoError)
		state_finish(kPhaseFailed, result.getDesc());
	else if (state.closed > 0 && state.open == 0)
		state_finish(kPhaseDone);
}

/* ------------------------------------------------------------------ */
/* Frontend thread                                                     */
/* ------------------------------------------------------------------ */

static uint32 elapsed_ms(retro_time_t since) {
	return (uint32)((cpu_features_get_time_usec() - since) / 1000);
}

/* Lets the engine run until the request is done */
static bool run_request(StateMode mode) {
	const retro_time_t start = cpu_features_get_time_usec();
	state.mode = mode;
	state.phase = kPhaseRequested;
	state.busy = false;
	state.open = 0;
	state.closed = 0;
	state.error.clear();

	while (state.phase == kPhaseRequested || state.phase == kPhaseRunning) {
		retro_switch_to_emu_thread();
		rd3d_main_poll();
		if (retro_emu_thread_exited()) {
			state.phase = kPhaseFailed;
			state.error = "the game has finished";
			break;
		}
		const uint32 elapsed = elapsed_ms(start);
		if ((state.phase == kPhaseRequested && elapsed > STATE_ALLOWED_MS) || elapsed > STATE_DONE_MS) {
			if (state.error.empty())
				state.error = state.phase == kPhaseRequested ? "not possible at this moment of the game" : "the game does not answer";
			break;
		}
	}

	const bool ok = state.phase == kPhaseDone;
	/* From here on the save files are the ones of the disk again. A stream that
	 * is still open keeps its data on its own. */
	state.mode = kStateIdle;

	const char *what = mode == kStateSaving ? "save" : "load";
	if (ok) {
		if (retro_log_cb)
			retro_log_cb(RETRO_LOG_INFO, "[scummvm] State %s: %u ms\n", what, elapsed_ms(start));
	} else {
		if (retro_log_cb)
			retro_log_cb(RETRO_LOG_WARN, "[scummvm] State %s failed: %s\n", what, state.error.c_str());
		Common::String osd = Common::String::format("State %s failed: %s", what, state.error.c_str());
		retro_osd_notification(osd.c_str(), RETRO_LOG_WARN);
	}
	return ok;
}

/* Also false while the content is starting, so that a frontend that asks just
 * after loading it does not use savestates for rewinding: every one of them is
 * a full saved game. */
bool retro_state_available(void) {
	return g_system && g_engine && retro_emu_thread_initialized() && !retro_emu_thread_exited();
}

static uint32 state_files_size(void) {
	uint32 total = STATE_HEADER_LEN;
	for (uint i = 0; i < state.files.size(); ++i)
		total += 8 + state.files[i]->name.size() + state.files[i]->data.size();
	return total;
}

/* Only for the rare saved games that do not fit as they are */
static void compress_state_files(void) {
	for (uint i = 0; i < state.files.size(); ++i) {
		Common::Array<byte> &data = state.files[i]->data;
		if (data.size() < 1024)
			continue;
		Common::MemoryWriteStreamDynamic *mem = new Common::MemoryWriteStreamDynamic(DisposeAfterUse::NO);
		Common::WriteStream *zip = Common::wrapCompressedWriteStream(mem);
		if (!zip)
			continue;
		zip->write(&data[0], data.size());
		zip->finalize();
		byte *packed = mem->getData();
		const uint32 packed_size = (uint32)mem->size();
		if (packed && packed_size && packed_size < data.size())
			data = Common::Array<byte>(packed, packed_size);
		delete zip; /* and mem */
		free(packed);
	}
}

bool retro_state_save(void *data, size_t size) {
	if (!data || size < STATE_HEADER_LEN || !retro_state_available())
		return false;

	state.files.clear();
	if (!run_request(kStateSaving)) {
		state.files.clear();
		return false;
	}

	if (state_files_size() > size)
		compress_state_files();

	const uint32 total = state_files_size();
	if (total > size) {
		if (retro_log_cb)
			retro_log_cb(RETRO_LOG_ERROR, "[scummvm] The saved game (%u KB) does not fit in a state (%u KB)\n", total / 1024, (uint32)(size / 1024));
		state.files.clear();
		return false;
	}

	/* Little endian, so that PC and Xbox 360 states are interchangeable as far
	 * as the saved games of the engine are */
	byte *p = (byte *)data;
	const Common::String target = state_target();
	memset(p, 0, size);
	WRITE_BE_UINT32(p, STATE_MAGIC);
	WRITE_LE_UINT32(p + 4, STATE_VERSION);
	WRITE_LE_UINT32(p + 8, total);
	WRITE_LE_UINT32(p + 12, state.files.size());
	memcpy(p + 16, target.c_str(), target.size());
	p += STATE_HEADER_LEN;
	for (uint i = 0; i < state.files.size(); ++i) {
		const StateFile &file = *state.files[i];
		WRITE_LE_UINT32(p, file.name.size());
		WRITE_LE_UINT32(p + 4, file.data.size());
		p += 8;
		memcpy(p, file.name.c_str(), file.name.size());
		p += file.name.size();
		if (!file.data.empty())
			memcpy(p, &file.data[0], file.data.size());
		p += file.data.size();
	}
	if (retro_log_cb)
		retro_log_cb(RETRO_LOG_INFO, "[scummvm] State of %u KB, %u file(s)\n", total / 1024, state.files.size());
	state.files.clear();
	return true;
}

bool retro_state_load(const void *data, size_t size) {
	const byte *p = (const byte *)data;
	if (!data || size < STATE_HEADER_LEN || !retro_state_available())
		return false;

	const char *problem = nullptr;
	const uint32 total = READ_LE_UINT32(p + 8);
	const uint32 count = READ_LE_UINT32(p + 12);
	char target[STATE_TARGET_LEN + 1];
	memcpy(target, p + 16, STATE_TARGET_LEN);
	target[STATE_TARGET_LEN] = '\0';

	if (READ_BE_UINT32(p) != STATE_MAGIC || READ_LE_UINT32(p + 4) != STATE_VERSION || total > size || total < STATE_HEADER_LEN)
		problem = "it is not a state of this core";
	else if (state_target() != target)
		problem = "it belongs to another game";

	state.files.clear();
	uint32 pos = STATE_HEADER_LEN;
	for (uint32 i = 0; i < count && !problem; ++i) {
		if (total - pos < 8) {
			problem = "it is damaged";
			break;
		}
		const uint32 name_size = READ_LE_UINT32(p + pos);
		const uint32 data_size = READ_LE_UINT32(p + pos + 4);
		pos += 8;
		if (name_size > total - pos || data_size > total - pos - name_size) {
			problem = "it is damaged";
			break;
		}
		StateFilePtr file(new StateFile());
		file->name = Common::String((const char *)p + pos, name_size);
		pos += name_size;
		file->data = Common::Array<byte>(p + pos, data_size);
		pos += data_size;
		state.files.push_back(file);
	}
	if (!problem && state.files.empty())
		problem = "it is empty";

	if (problem) {
		if (retro_log_cb)
			retro_log_cb(RETRO_LOG_WARN, "[scummvm] The state can't be loaded: %s\n", problem);
		state.files.clear();
		return false;
	}

	const bool ok = run_request(kStateLoading);
	state.files.clear();
	return ok;
}
