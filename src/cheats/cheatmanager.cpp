#include <cheats/cheatmanager.h>

#include <map>
#include <cstdio>
#include <cstdlib>

#include <io/filelist.h>
#include <libretro/libretro.h>
#include <utils/logger.h>

/* Declarado en salvia.cpp: descriptores que el core envio via SET_MEMORY_MAPS. */
extern const struct retro_memory_descriptor* get_core_memory_descriptors(unsigned* out_count);

// ---------------------------------------------------------------------------
// Helpers locales
// ---------------------------------------------------------------------------
static std::string trimStr(const std::string& s) {
	const char* ws = " \t\r\n";
	std::size_t a = s.find_first_not_of(ws);
	if (a == std::string::npos) return "";
	std::size_t b = s.find_last_not_of(ws);
	return s.substr(a, b - a + 1);
}

// Quita comillas dobles envolventes si las hay.
static std::string unquote(const std::string& s) {
	std::string t = trimStr(s);
	if (t.size() >= 2 && t[0] == '"' && t[t.size() - 1] == '"')
		return t.substr(1, t.size() - 2);
	return t;
}

// Descompone una clave "cheat<idx>_<field>" en su indice y su campo.
// Devuelve false si no encaja (p.ej. la clave "cheats" no tiene digitos).
static bool parseCheatKey(const std::string& key, int& idx, std::string& field) {
	const std::string prefix = "cheat";
	if (key.size() <= prefix.size()) return false;
	if (key.compare(0, prefix.size(), prefix) != 0) return false;

	std::size_t start = prefix.size();
	std::size_t p = start;
	while (p < key.size() && key[p] >= '0' && key[p] <= '9') ++p;

	if (p == start) return false;                 // no hay digitos ("cheats", ...)
	if (p >= key.size() || key[p] != '_') return false;

	idx   = std::atoi(key.substr(start, p - start).c_str());
	field = key.substr(p + 1);
	return true;
}

// Numero de un .cht: decimal, o hexadecimal con 0x.
static uint32_t parseNumber(const std::string& s) {
	return (uint32_t)std::strtoul(s.c_str(), NULL, 0);
}

// Un cheat del fichero antes de decidir de que clase es.
struct RawCheat {
	Cheat    cheat;
	unsigned handler;      // 0 = lo aplica el core, 1 = lo aplica el frontend en la RAM
	unsigned cheatType;    // 0 = desactivado, 1 = fijar valor, 4..7 = condicion
	bool     hasAddress;

	RawCheat() : handler(0), cheatType(1), hasAddress(false) {}
};

// La RAM del sistema tal como la numera RetroArch (cheat_manager_init_memory): los
// descriptores del core marcados SYSTEM_RAM, uno detras de otro; si no hay ninguno, la
// de retro_get_memory_data. El `address` de un cheat es un indice sobre ese conjunto.
struct RamRegion {
	uint8_t* ptr;
	uint32_t offset;       // donde empiezan los datos dentro de ptr
	uint32_t size;
};

static const unsigned MAX_RAM_REGIONS = 32;

static unsigned getRamRegions(RamRegion* out) {
	unsigned count = 0;
	unsigned n = 0;
	const struct retro_memory_descriptor* desc = get_core_memory_descriptors(&n);

	for (unsigned i = 0; i < n && count < MAX_RAM_REGIONS; ++i) {
		if (!(desc[i].flags & RETRO_MEMDESC_SYSTEM_RAM) || !desc[i].ptr || desc[i].len == 0)
			continue;
		out[count].ptr    = (uint8_t*)desc[i].ptr;
		out[count].offset = (uint32_t)desc[i].offset;
		out[count].size   = (uint32_t)desc[i].len;
		++count;
	}
	if (count > 0) return count;

	uint8_t* ram = (uint8_t*)retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
	const std::size_t size = retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
	if (!ram || size == 0) return 0;

	out[0].ptr    = ram;
	out[0].offset = 0;
	out[0].size   = (uint32_t)size;
	return 1;
}

// Region que contiene entero [address, address + bytes) y su posicion dentro de ella.
static const RamRegion* findRegion(const RamRegion* regions, unsigned count,
                                   uint32_t address, unsigned bytes, uint32_t& local) {
	for (unsigned i = 0; i < count; ++i) {
		if (address < regions[i].size) {
			if (bytes > regions[i].size - address) return NULL;
			local = address;
			return &regions[i];
		}
		address -= regions[i].size;
	}
	return NULL;
}

// ---------------------------------------------------------------------------
// CheatManager
// ---------------------------------------------------------------------------
int CheatManager::loadFromFile(const std::string& path) {
	cheats.clear();
	activeMemory.clear();
	currentPath = path;

	std::vector<std::string> lines;
	if (path.empty() || !FileList::cargarVector(path, lines))
		return 0;

	// Acumulamos por indice. El estado "enable" del fichero se ignora a proposito: todos
	// los cheats arrancan desactivados. La vibracion (rumble_*) tampoco se usa.
	std::map<int, RawCheat> byIndex;
	for (std::size_t i = 0; i < lines.size(); ++i) {
		std::string line = trimStr(lines[i]);
		if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;

		std::size_t eq = line.find('=');
		if (eq == std::string::npos) continue;

		std::string key = trimStr(line.substr(0, eq));
		std::string val = line.substr(eq + 1);

		int idx;
		std::string field;
		if (!parseCheatKey(key, idx, field)) continue;   // ignora "cheats = N", basura, etc.

		RawCheat& raw = byIndex[idx];
		Cheat&    c   = raw.cheat;
		val = unquote(val);

		if (field == "desc")      { c.desc = val; continue; }
		if (field == "code")      { c.code = val; continue; }
		if (val.empty()) continue;

		if (field == "address")   { c.address = parseNumber(val); raw.hasAddress = true; }
		else if (field == "handler")               raw.handler = parseNumber(val);
		else if (field == "cheat_type")            raw.cheatType = parseNumber(val);
		else if (field == "value")                 c.value = parseNumber(val);
		else if (field == "memory_search_size")    c.searchSize = parseNumber(val);
		else if (field == "address_bit_position")  c.bitMask = parseNumber(val) & 0xFF;
		else if (field == "big_endian")            c.bigEndian = (val == "true" || val == "1");
		else if (field == "repeat_count")          c.repeatCount = parseNumber(val);
		else if (field == "repeat_add_to_value")   c.repeatAddValue = parseNumber(val);
		else if (field == "repeat_add_to_address") c.repeatAddAddress = parseNumber(val);
	}

	// Aplanamos ordenado por indice, descartando lo que no se puede aplicar: lo que no
	// tiene ni codigo ni direccion, y los de memoria que no son "fijar valor".
	unsigned ignored = 0;
	bool guarded = false;   // el anterior de memoria era una condicion
	for (std::map<int, RawCheat>::iterator it = byIndex.begin(); it != byIndex.end(); ++it) {
		const RawCheat& raw = it->second;
		Cheat c = raw.cheat;

		if (c.code.empty()) {
			if (raw.handler != 1 || !raw.hasAddress) continue;

			// "Ejecutar el siguiente solo si...": no se soporta, y el cheat al que protege
			// se descarta con ella, porque sin la condicion se aplicaria siempre.
			if (raw.cheatType >= 4) {
				guarded = true;
				++ignored;
				continue;
			}
			const bool skip = guarded || raw.cheatType != 1 || c.searchSize > 5 || c.repeatCount == 0;
			guarded = false;
			if (skip) {
				++ignored;
				continue;
			}

			c.isMemory = true;
			if (c.desc.empty()) {
				char buf[48];
				_snprintf(buf, sizeof(buf), "0x%X = %u", (unsigned)c.address, (unsigned)c.value);
				buf[sizeof(buf) - 1] = '\0';
				c.desc = buf;
			}
		}

		if (c.desc.empty()) c.desc = c.code;
		cheats.push_back(c);
	}
	if (ignored > 0)
		LOG_DEBUG("Cheats: %u de memoria ignorados (condiciones, desactivados o de tipo no soportado)", ignored);

	return (int)cheats.size();
}

void CheatManager::applyToCore() {
	// Misma semantica que RetroArch: reset y luego indice compactado solo de los
	// cheats habilitados.
	retro_cheat_reset();
	unsigned idx = 0;
	activeMemory.clear();
	for (std::size_t i = 0; i < cheats.size(); ++i) {
		if (!cheats[i].enabled) continue;
		if (cheats[i].isMemory) {
			activeMemory.push_back(i);
		} else if (!cheats[i].code.empty()) {
			retro_cheat_set(idx, true, cheats[i].code.c_str());
			++idx;
		}
	}

	if (!activeMemory.empty()) {
		RamRegion regions[MAX_RAM_REGIONS];
		if (getRamRegions(regions) == 0)
			LOG_WARN("Cheats: el core no expone su RAM; los cheats de memoria no tienen efecto");
	}
}

void CheatManager::applyMemoryCheats() {
	if (activeMemory.empty()) return;

	// Se piden en cada frame porque el core puede reservar otra RAM (reset, savestate...)
	// y son un par de llamadas triviales.
	RamRegion regions[MAX_RAM_REGIONS];
	const unsigned count = getRamRegions(regions);
	if (count == 0) return;

	for (std::size_t k = 0; k < activeMemory.size(); ++k) {
		const Cheat& c = cheats[activeMemory[k]];
		const unsigned bytes = (c.searchSize == 5) ? 4 : (c.searchSize == 4) ? 2 : 1;
		// Con menos de 8 bits las repeticiones avanzan bit a bit: no se soportan.
		const unsigned repeats = (c.searchSize < 3) ? 1 : c.repeatCount;
		uint32_t address = c.address;
		uint32_t value   = c.value;

		for (unsigned r = 0; r < repeats; ++r) {
			uint32_t local = 0;
			const RamRegion* region = findRegion(regions, count, address, bytes, local);
			if (!region) break;

			for (unsigned b = 0; b < bytes; ++b) {
				const unsigned shift = 8 * (c.bigEndian ? (bytes - 1 - b) : b);
				const uint8_t  byte  = (uint8_t)(value >> shift);
				const uint32_t pos   = (region->offset + local + b) ^ byteXor;
				if (pos < region->offset || pos - region->offset >= region->size) continue;

				uint8_t* p = region->ptr + pos;
				if (c.searchSize < 3)
					*p = (uint8_t)((*p & ~c.bitMask) | (byte & c.bitMask));
				else
					*p = byte;
			}

			value   += c.repeatAddValue;
			address += c.repeatAddAddress * bytes;
		}
	}
}

void CheatManager::clear() {
	// Se llama en closeGame con el core aun cargado, asi que el reset es seguro.
	retro_cheat_reset();
	cheats.clear();
	activeMemory.clear();
	currentPath.clear();
	sourceName.clear();
}
