#ifndef ROM_DATABASE_H
#define ROM_DATABASE_H

#include <string>
#include <vector>
#include <memory> // Necesario para std::unique_ptr en VS2010
#include "sqlite3.h"

// cabecera donde estan definidas GameFile y GameData
#include <beans/structures.h> 

// Estructura para combinar cualquier filtro de forma opcional
struct GameDbFilter {
    int year;                   // 0 = todos los años
    std::string manufacturer;   // "" = todos los fabricantes
    std::string sourcefile;     // "" = todos los drivers/sourcefiles
    bool onlyParents;           // true = solo juegos originales (cloneof vacío)
	bool onlyFavorites;		    // false = mostrar solo favoritos 

    GameDbFilter() : year(0), onlyParents(true), onlyFavorites(false) {}
};

class RomDatabase {
private:
    sqlite3* m_db;
    std::string m_dbPath;

    bool executeSQL(const char* sql);
    std::string toLower(const std::string& str);
	std::unique_ptr<GameFile> readGameRow(sqlite3_stmt* stmt);

public:
    RomDatabase();
    ~RomDatabase();

    // Abre (o crea) el .db del core y genera las tablas si no existen
    bool open(const std::string& dbPath);
    void close();

    // Control de transacciones (Vital para rendimiento en Xbox 360)
    bool beginTransaction();
    bool commitTransaction();
    bool rollbackTransaction();

    // Inserta un GameFile y su GameData asociado (si existe)
    bool insertGame(const GameFile& game);

    // Recupera todos los juegos de un sistema ordenados por sort_key
    // Nota: Reserva memoria dinámica para GameData si existe en BD
    bool loadGamesBySystem(int systemId, std::vector<std::unique_ptr<GameFile>>& outGames);

	 // Borra los metadatos antiguos antes de reinsertar el juego
    bool deleteGameDataByFile(const std::string& longFileName);

	// Limpia cualquier registro en game_data que ya no esté referenciado por ningún juego
    bool cleanOrphanGameData();

	// Elimina de la BD los juegos de un sistema que no estén en la lista actual del disco
    bool syncRemovedGames(int systemId, const std::vector<std::unique_ptr<GameFile>>& currentDiskGames);

	// Rellena todos los filtros de una sola vez
    bool loadFiltersBySystem(
        int systemId, 
        std::vector<std::string>& outYears, 
        std::vector<std::string>& outManufacturers, 
        std::vector<std::string>& outSourcefiles
    );

	// Carga los filtros disponibles respetando los criterios activos en GameFilter
    bool loadFiltersBySystem(
        int systemId, 
        const GameDbFilter& filter,
        std::vector<std::string>& outYears, 
        std::vector<std::string>& outManufacturers, 
        std::vector<std::string>& outSourcefiles
    );

	// Versión con unique_ptr
    bool loadGamesFiltered(
        int systemId, 
        const GameDbFilter& filter, 
        std::vector<std::unique_ptr<GameFile>>& outGames
    );

	// Métodos individuales auxiliares con soporte para GameFilter
    bool getDistinctYears(int systemId, const GameDbFilter& filter, std::vector<std::string>& outYears);
    bool getDistinctManufacturers(int systemId, const GameDbFilter& filter, std::vector<std::string>& outManufacturers);
    bool getDistinctSourcefiles(int systemId, const GameDbFilter& filter, std::vector<std::string>& outSourcefiles);

	// Marca o desmarca un juego como favorito al instante
    bool setFavorite(const std::string& longFileName, bool favorite);

    // Suma segundos jugados al salir del emulador
    bool addPlayTime(const std::string& longFileName, uint32_t secondsPlayed);

	 // Busca un único juego por su ruta exacta (devuelve nullptr si no existe)
    std::unique_ptr<GameFile> getGameByFileName(const std::string& longFileName);
};

#endif // ROM_DATABASE_H
