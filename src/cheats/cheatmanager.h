#ifndef CHEATS_CHEATMANAGER_H
#define CHEATS_CHEATMANAGER_H

#include <stdint.h>
#include <string>
#include <vector>

// Un cheat leido de un .cht (formato RetroArch). Hay dos clases:
//
//  - De CODIGO (cheatN_code): el core los decodifica via retro_cheat_set (Game
//    Genie / GameShark / Action Replay / PAR ...).
//  - De MEMORIA (cheatN_code vacio y cheatN_handler = 1): los que crea la busqueda
//    de cheats de RetroArch, y los unicos que traen los .cht oficiales de MSX, Atari
//    5200, Lynx, FBNeo... El core no interviene: el frontend escribe `value` en la
//    RAM del core despues de cada frame (applyMemoryCheats). Solo se soporta el tipo
//    "fijar valor" (cheatN_cheat_type = 1).
//
// Los cheats arrancan SIEMPRE desactivados y no se aplica nada en la carga (igual
// que RetroArch con "Apply Cheats After Load" desactivado). El usuario los activa a
// mano desde el menu, con el juego ya arrancado, y se aplican al instante. Asi se
// evita parchear la ROM antes de su checksum de arranque, que colgaba a juegos como
// Sonic 1 (pantalla roja).
struct Cheat {
	std::string desc;
	std::string code;             // vacio en los de memoria
	bool        enabled;

	// Solo para los de memoria
	bool        isMemory;
	uint32_t    address;          // indice dentro de la RAM del sistema (como RetroArch)
	uint32_t    value;
	unsigned    searchSize;       // 0..5 = 1, 2, 4, 8, 16 y 32 bits
	unsigned    bitMask;          // que bits del byte se tocan (searchSize < 3)
	bool        bigEndian;
	unsigned    repeatCount;
	uint32_t    repeatAddValue;
	uint32_t    repeatAddAddress;

	Cheat() : enabled(false), isMemory(false), address(0), value(0), searchSize(3),
	          bitMask(0xFF), bigEndian(false), repeatCount(1), repeatAddValue(0),
	          repeatAddAddress(1) {}
};

// Gestor de cheats por juego (singleton, estilo Achievements::instance()).
// En cores que dejan retro_cheat_set vacio (beetle-vb, beetle-lynx, stella, atari800,
// 3dox/opera, dosbox-pure, D3DQuakeX360, FBNeo/MAME) los cheats de codigo se listan
// pero activarlos no tiene efecto; los de memoria funcionan si el core expone su RAM.
class CheatManager {
public:
	static CheatManager* instance() {
		static CheatManager _instance;
		return &_instance;
	}

	// Carga el .cht de la ruta dada (todos los cheats quedan desactivados).
	// Devuelve el numero de cheats utilizables. Si no existe, lista vacia y 0.
	int loadFromFile(const std::string& path);
	int reload() { return loadFromFile(currentPath); }

	// retro_cheat_reset() + retro_cheat_set() de los cheats de codigo habilitados, y
	// recalcula cuales de memoria estan activos. Llamar siempre que cambie `enabled`.
	void applyToCore();

	// Escribe en la RAM del core los cheats de memoria activos. Una vez por frame,
	// despues de retro_run. Si no hay ninguno activo no hace nada.
	void applyMemoryCheats();

	// XOR de las direcciones para ver la RAM del core como en un PC, donde se hicieron
	// los .cht (ver Achievements::memoryByteXor). Lo fija la carga del juego.
	void setMemoryByteXor(uint32_t mask) { byteXor = mask; }

	// retro_cheat_reset() + vaciar la lista. Llamar al cerrar el juego, con el
	// core todavia cargado (antes de retro_unload_game).
	void clear();

	std::vector<Cheat>& list()        { return cheats; }
	bool                empty() const { return cheats.empty(); }

	// Nombre (basename) del .cht cargado actualmente; "" si no hay ninguno.
	std::string currentFilename() const {
		std::size_t p = currentPath.find_last_of("\\/");
		return (p == std::string::npos) ? currentPath : currentPath.substr(p + 1);
	}

	// Nombre REAL del .cht en el repo de GitHub que se descargo (lo fija descargarCheats tras
	// una descarga con exito). Se conserva entre recargas; se limpia en clear() (cierre de juego).
	void setSourceName(const std::string& n) { sourceName = n; }

	// Nombre a mostrar en el menu: el real de GitHub si se conoce (descarga), si no el basename
	// local (nombre de ROM, con el que se guarda romPaths.cht).
	std::string displayFilename() const {
		return sourceName.empty() ? currentFilename() : sourceName;
	}

private:
	CheatManager() : byteXor(0) {}
	CheatManager(const CheatManager&);
	CheatManager& operator=(const CheatManager&);

	std::vector<Cheat> cheats;
	std::vector<std::size_t> activeMemory;   // indices en `cheats` de los de memoria habilitados
	uint32_t           byteXor;
	std::string        currentPath;
	std::string        sourceName;   // nombre real del .cht en GitHub (solo tras descarga)
};

#endif // CHEATS_CHEATMANAGER_H
