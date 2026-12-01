#include <cstdio> // Necesario para sprintf_s en VS2010
#include "RomDatabase.h"
#include <cctype>

RomDatabase::RomDatabase() : m_db(NULL) {}

RomDatabase::~RomDatabase() {
    close();
}

bool RomDatabase::executeSQL(const char* sql) {
    if (!m_db) return false;
    char* errMsg = NULL;
    int rc = sqlite3_exec(m_db, sql, NULL, NULL, &errMsg);
    if (rc != SQLITE_OK) {
        if (errMsg) sqlite3_free(errMsg);
        return false;
    }
    return true;
}

std::string RomDatabase::toLower(const std::string& str) {
    std::string result = str;
    for (size_t i = 0; i < result.length(); ++i) {
        result[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(result[i])));
    }
    return result;
}

bool RomDatabase::open(const std::string& dbPath) {
    close();
    m_dbPath = dbPath;

    if (sqlite3_open(m_dbPath.c_str(), &m_db) != SQLITE_OK) {
        return false;
    }

    executeSQL("PRAGMA synchronous = NORMAL;");
    executeSQL("PRAGMA journal_mode = MEMORY;");
    executeSQL("PRAGMA foreign_keys = ON;");
	executeSQL("PRAGMA temp_store = MEMORY;");
	executeSQL("PRAGMA cache_size = -4000;"); // 4 MB de cache en RAM

    const char* createTablesSQL = 
        "CREATE TABLE IF NOT EXISTS game_data ("
        "    id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "    year INTEGER DEFAULT 0,"
        "    cloneof TEXT,"
        "    romof TEXT,"
        "    sourcefile TEXT,"
        "    manufacturer TEXT,"
        "    description TEXT"
        ");"
        "CREATE TABLE IF NOT EXISTS games ("
        "    id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "    system_id INTEGER NOT NULL,"
        "    long_file_name TEXT NOT NULL UNIQUE,"
        "    game_title TEXT NOT NULL,"
        "    file_type INTEGER DEFAULT 0,"
        "    is_favorite INTEGER DEFAULT 0,"
        "    play_time INTEGER DEFAULT 0,"
        "    game_data_id INTEGER,"
        "    FOREIGN KEY(game_data_id) REFERENCES game_data(id) ON DELETE SET NULL"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_games_title ON games(system_id, game_title COLLATE NOCASE);";

    if (!executeSQL(createTablesSQL)) {
        return false;
    }

    // Migración segura por si el .db ya existía sin estas columnas (si ya existen, SQLite ignora el error)
    executeSQL("ALTER TABLE games ADD COLUMN is_favorite INTEGER DEFAULT 0;");
    executeSQL("ALTER TABLE games ADD COLUMN play_time INTEGER DEFAULT 0;");

    return true;
}

void RomDatabase::close() {
    if (m_db) {
        sqlite3_close(m_db);
        m_db = NULL;
    }
}

bool RomDatabase::beginTransaction() {
    return executeSQL("BEGIN TRANSACTION;");
}

bool RomDatabase::commitTransaction() {
    return executeSQL("COMMIT;");
}

bool RomDatabase::rollbackTransaction() {
    return executeSQL("ROLLBACK;");
}

bool RomDatabase::insertGame(const GameFile& game) {
    if (!m_db) return false;

	// Eliminar el game_data antiguo si el fichero ya existía en la BD
    deleteGameDataByFile(game.longFileName);

    sqlite3_int64 gameDataId = 0;
    bool hasGameData = game.hasGameData;

    // 1. Insertar GameData si existe
    if (hasGameData) {
        const char* sqlData = 
            "INSERT INTO game_data (year, cloneof, romof, sourcefile, manufacturer, description) "
            "VALUES (?, ?, ?, ?, ?, ?);";

        sqlite3_stmt* stmtData = NULL;
        if (sqlite3_prepare_v2(m_db, sqlData, -1, &stmtData, NULL) != SQLITE_OK) {
            return false;
        }

        sqlite3_bind_int(stmtData, 1, static_cast<int>(game.gameData.year));
        sqlite3_bind_text(stmtData, 2, game.gameData.cloneof, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmtData, 3, game.gameData.romof, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmtData, 4, game.gameData.sourcefile, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmtData, 5, game.gameData.manufacturer, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmtData, 6, game.gameData.description, -1, SQLITE_STATIC);

        if (sqlite3_step(stmtData) != SQLITE_DONE) {
            sqlite3_finalize(stmtData);
            return false;
        }

        gameDataId = sqlite3_last_insert_rowid(m_db);
        sqlite3_finalize(stmtData);
    }

    // SQLite borra la fila vieja y crea una nueva, lo que pondria a 0 los favoritos 
	// y el tiempo jugado cada vez que se re-escaneen las ROMs.
	// Para evitarlo, usamos ON CONFLICT(long_file_name) DO UPDATE (soportado por SQLite desde la versión 3.24). 
	// Asi actualizamos titulo y metadatos manteniendo intactos is_favorite y play_time:
    const char* sqlGame = 
        "INSERT INTO games (system_id, long_file_name, game_title, file_type, is_favorite, play_time, game_data_id) "
        "VALUES (?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(long_file_name) DO UPDATE SET "
        "    system_id = excluded.system_id, "
        "    game_title = excluded.game_title, "
        "    file_type = excluded.file_type, "
        "    game_data_id = excluded.game_data_id;";

    sqlite3_stmt* stmtGame = NULL;
    if (sqlite3_prepare_v2(m_db, sqlGame, -1, &stmtGame, NULL) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_int(stmtGame, 1, game.systemid);
    sqlite3_bind_text(stmtGame, 2, game.longFileName.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmtGame, 3, game.gameTitle.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_int(stmtGame, 4, static_cast<int>(game.fileType));
	sqlite3_bind_int(stmtGame, 5, static_cast<int>(game.isFavorite ? 1 : 0));
	sqlite3_bind_int64(stmtGame, 6, static_cast<sqlite3_int64>(game.playTimeSec));

    if (hasGameData) {
        sqlite3_bind_int64(stmtGame, 7, gameDataId);
    } else {
        sqlite3_bind_null(stmtGame, 7);
    }

    bool success = (sqlite3_step(stmtGame) == SQLITE_DONE);
    sqlite3_finalize(stmtGame);

    return success;
}

bool RomDatabase::loadGamesBySystem(int systemId, std::vector<std::unique_ptr<GameFile>>& outGames) {
    // Reutilizamos loadGamesFiltered con un filtro vacío para evitar duplicar código SQL
    GameDbFilter emptyFilter;
    return loadGamesFiltered(systemId, emptyFilter, outGames);
}

bool RomDatabase::loadGamesFiltered(
    int systemId, 
    const GameDbFilter& filter, 
    std::vector<std::unique_ptr<GameFile>>& outGames) 
{
    if (!m_db) return false;

    std::string sql = 
		"SELECT g.system_id, g.long_file_name, g.game_title, g.file_type, "
		"       g.is_favorite, g.play_time, "
		"       d.id, d.year, d.cloneof, d.romof, d.sourcefile, d.manufacturer, d.description "
		"FROM games g "
		"LEFT JOIN game_data d ON g.game_data_id = d.id "
		"WHERE g.system_id = ? ";

    if (filter.year > 0) {
        sql += "AND d.year = ? ";
    }
    if (!filter.manufacturer.empty()) {
        sql += "AND d.manufacturer = ? ";
    }
    if (!filter.sourcefile.empty()) {
        sql += "AND d.sourcefile = ? ";
    }
    if (filter.onlyParents) {
        sql += "AND (d.cloneof IS NULL OR d.cloneof = '') ";
    }
	if (filter.onlyFavorites) {
		sql += "AND g.is_favorite = 1 ";
	}

    sql += "ORDER BY g.file_type ASC, g.game_title COLLATE NOCASE ASC;";

    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql.c_str(), -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    int paramIndex = 1;
    sqlite3_bind_int(stmt, paramIndex++, systemId);

    if (filter.year > 0) {
        sqlite3_bind_int(stmt, paramIndex++, filter.year);
    }
    if (!filter.manufacturer.empty()) {
        sqlite3_bind_text(stmt, paramIndex++, filter.manufacturer.c_str(), -1, SQLITE_STATIC);
    }
    if (!filter.sourcefile.empty()) {
        sqlite3_bind_text(stmt, paramIndex++, filter.sourcefile.c_str(), -1, SQLITE_STATIC);
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        outGames.push_back(readGameRow(stmt));
    }

    sqlite3_finalize(stmt);
    return true;
}

std::unique_ptr<GameFile> RomDatabase::readGameRow(sqlite3_stmt* stmt) {
    std::unique_ptr<GameFile> gf(new GameFile());
    gf->systemid = sqlite3_column_int(stmt, 0);

    const unsigned char* path = sqlite3_column_text(stmt, 1);
    if (path) gf->longFileName = reinterpret_cast<const char*>(path);

    const unsigned char* title = sqlite3_column_text(stmt, 2);
    if (title) {
        gf->gameTitle = reinterpret_cast<const char*>(title);
        gf->sortKey = toLower(gf->gameTitle);
    }

    gf->fileType = static_cast<FILE_TYPE>(sqlite3_column_int(stmt, 3));
	gf->isFavorite  = (sqlite3_column_int(stmt, 4) != 0);
	gf->playTimeSec = static_cast<uint32_t>(sqlite3_column_int64(stmt, 5));

    if (sqlite3_column_type(stmt, 6) != SQLITE_NULL) {
		gf->hasGameData = true;
		GameData* gd = &gf->gameData;

        gd->year = static_cast<uint16_t>(sqlite3_column_int(stmt, 7));

        const unsigned char* cloneof = sqlite3_column_text(stmt, 8);
        if (cloneof) gd->setCloneof(reinterpret_cast<const char*>(cloneof));

        const unsigned char* romof = sqlite3_column_text(stmt, 9);
        if (romof) gd->setRomof(reinterpret_cast<const char*>(romof));

        const unsigned char* source = sqlite3_column_text(stmt, 10);
        if (source) gd->setSourcefile(reinterpret_cast<const char*>(source));

        const unsigned char* manuf = sqlite3_column_text(stmt, 11);
        if (manuf) gd->setManufacturer(reinterpret_cast<const char*>(manuf));

        const unsigned char* desc = sqlite3_column_text(stmt, 12);
        if (desc) gd->setDescription(reinterpret_cast<const char*>(desc));

    }

    return gf; // VS2010 aplica move semantics automáticamente al retornar un local unique_ptr
}

bool RomDatabase::deleteGameDataByFile(const std::string& longFileName) {
    if (!m_db) return false;

    const char* sql = 
        "DELETE FROM game_data "
        "WHERE id IN (SELECT game_data_id FROM games WHERE long_file_name = ?);";

    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_text(stmt, 1, longFileName.c_str(), -1, SQLITE_STATIC);

    bool success = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);

    return success;
}

bool RomDatabase::cleanOrphanGameData() {
    if (!m_db) return false;

    // Elimina de game_data cualquier fila cuyo ID no exista en la tabla games
    const char* sql = 
        "DELETE FROM game_data "
        "WHERE id NOT IN (SELECT DISTINCT game_data_id FROM games WHERE game_data_id IS NOT NULL);";

    return executeSQL(sql);
}

bool RomDatabase::syncRemovedGames(int systemId, const std::vector<std::unique_ptr<GameFile>>& currentDiskGames) {
    if (!m_db) return false;

    // 1. Crear tabla temporal en memoria para guardar las rutas actuales del disco
    const char* createTempSQL = 
        "CREATE TEMP TABLE IF NOT EXISTS temp_disk_files ("
        "    long_file_name TEXT PRIMARY KEY"
        ");"
        "DELETE FROM temp_disk_files;";

    if (!executeSQL(createTempSQL)) {
        return false;
    }

    // 2. Insertar todas las rutas que acabas de encontrar en el disco
    const char* insertTempSQL = "INSERT OR IGNORE INTO temp_disk_files (long_file_name) VALUES (?);";
    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, insertTempSQL, -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    for (size_t i = 0; i < currentDiskGames.size(); ++i) {
        // Comprobamos que el unique_ptr no sea nulo
        if (currentDiskGames[i].get() != NULL) {
            sqlite3_bind_text(stmt, 1, currentDiskGames[i]->longFileName.c_str(), -1, SQLITE_STATIC);
            sqlite3_step(stmt);
            sqlite3_reset(stmt);
        }
    }
    sqlite3_finalize(stmt);

    // 3. Borrar de 'games' los registros de ese sistema que NO estén en la tabla temporal
    const char* deleteMissingSQL = 
        "DELETE FROM games "
        "WHERE system_id = ? "
        "AND long_file_name NOT IN (SELECT long_file_name FROM temp_disk_files);";

    sqlite3_stmt* delStmt = NULL;
    if (sqlite3_prepare_v2(m_db, deleteMissingSQL, -1, &delStmt, NULL) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_int(delStmt, 1, systemId);
    bool success = (sqlite3_step(delStmt) == SQLITE_DONE);
    sqlite3_finalize(delStmt);

    // 4. Eliminar la tabla temporal y limpiar game_data huérfanos
    executeSQL("DROP TABLE IF EXISTS temp_disk_files;");
    if (success) {
        cleanOrphanGameData();
    }

    return success;
}

bool RomDatabase::loadFiltersBySystem(
    int systemId, 
    std::vector<std::string>& outYears, 
    std::vector<std::string>& outManufacturers, 
    std::vector<std::string>& outSourcefiles) 
{
    GameDbFilter emptyFilter;
    return loadFiltersBySystem(systemId, emptyFilter, outYears, outManufacturers, outSourcefiles);
}

bool RomDatabase::loadFiltersBySystem(
    int systemId, 
    const GameDbFilter& filter,
    std::vector<std::string>& outYears, 
    std::vector<std::string>& outManufacturers, 
    std::vector<std::string>& outSourcefiles) 
{
    if (!m_db) return false;

    outYears.clear();
    outManufacturers.clear();
    outSourcefiles.clear();

    bool okYears  = getDistinctYears(systemId, filter, outYears);
    bool okManuf  = getDistinctManufacturers(systemId, filter, outManufacturers);
    bool okSource = getDistinctSourcefiles(systemId, filter, outSourcefiles);

    return okYears && okManuf && okSource;
}

bool RomDatabase::getDistinctYears(int systemId, const GameDbFilter& filter, std::vector<std::string>& outYears) {
    if (!m_db) return false;

    std::string sql = 
        "SELECT DISTINCT d.year "
        "FROM games g "
        "INNER JOIN game_data d ON g.game_data_id = d.id "
        "WHERE g.system_id = ? AND d.year IS NOT NULL AND d.year > 0 ";

    if (!filter.manufacturer.empty()) sql += "AND d.manufacturer = ? ";
    if (!filter.sourcefile.empty())   sql += "AND d.sourcefile = ? ";
    if (filter.onlyParents)           sql += "AND (d.cloneof IS NULL OR d.cloneof = '') ";

    sql += "ORDER BY d.year ASC;";

    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql.c_str(), -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    int paramIndex = 1;
    sqlite3_bind_int(stmt, paramIndex++, systemId);
    if (!filter.manufacturer.empty()) {
        sqlite3_bind_text(stmt, paramIndex++, filter.manufacturer.c_str(), -1, SQLITE_STATIC);
    }
    if (!filter.sourcefile.empty()) {
        sqlite3_bind_text(stmt, paramIndex++, filter.sourcefile.c_str(), -1, SQLITE_STATIC);
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        int year = sqlite3_column_int(stmt, 0);
		outYears.push_back(Constant::TipoToStr(year));
    }

    sqlite3_finalize(stmt);
    return true;
}

bool RomDatabase::getDistinctManufacturers(int systemId, const GameDbFilter& filter, std::vector<std::string>& outManufacturers) {
    if (!m_db) return false;

    std::string sql = 
        "SELECT DISTINCT d.manufacturer "
        "FROM games g "
        "INNER JOIN game_data d ON g.game_data_id = d.id "
        "WHERE g.system_id = ? AND d.manufacturer IS NOT NULL AND d.manufacturer != '' ";

    if (filter.year > 0)            sql += "AND d.year = ? ";
    if (!filter.sourcefile.empty()) sql += "AND d.sourcefile = ? ";
    if (filter.onlyParents)         sql += "AND (d.cloneof IS NULL OR d.cloneof = '') ";

    sql += "ORDER BY d.manufacturer COLLATE NOCASE ASC;";

    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql.c_str(), -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    int paramIndex = 1;
    sqlite3_bind_int(stmt, paramIndex++, systemId);
    if (filter.year > 0) {
        sqlite3_bind_int(stmt, paramIndex++, filter.year);
    }
    if (!filter.sourcefile.empty()) {
        sqlite3_bind_text(stmt, paramIndex++, filter.sourcefile.c_str(), -1, SQLITE_STATIC);
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* val = sqlite3_column_text(stmt, 0);
        if (val) {
            outManufacturers.push_back(reinterpret_cast<const char*>(val));
        }
    }

    sqlite3_finalize(stmt);
    return true;
}

bool RomDatabase::getDistinctSourcefiles(int systemId, const GameDbFilter& filter, std::vector<std::string>& outSourcefiles) {
    if (!m_db) return false;

    std::string sql = 
        "SELECT DISTINCT d.sourcefile "
        "FROM games g "
        "INNER JOIN game_data d ON g.game_data_id = d.id "
        "WHERE g.system_id = ? AND d.sourcefile IS NOT NULL AND d.sourcefile != '' ";

    if (filter.year > 0)              sql += "AND d.year = ? ";
    if (!filter.manufacturer.empty()) sql += "AND d.manufacturer = ? ";
    if (filter.onlyParents)           sql += "AND (d.cloneof IS NULL OR d.cloneof = '') ";

    sql += "ORDER BY d.sourcefile COLLATE NOCASE ASC;";

    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql.c_str(), -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    int paramIndex = 1;
    sqlite3_bind_int(stmt, paramIndex++, systemId);
    if (filter.year > 0) {
        sqlite3_bind_int(stmt, paramIndex++, filter.year);
    }
    if (!filter.manufacturer.empty()) {
        sqlite3_bind_text(stmt, paramIndex++, filter.manufacturer.c_str(), -1, SQLITE_STATIC);
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* val = sqlite3_column_text(stmt, 0);
        if (val) {
            outSourcefiles.push_back(reinterpret_cast<const char*>(val));
        }
    }

    sqlite3_finalize(stmt);
    return true;
}

bool RomDatabase::setFavorite(const std::string& longFileName, bool favorite) {
    if (!m_db) return false;

    const char* sql = "UPDATE games SET is_favorite = ? WHERE long_file_name = ?;";
    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_int(stmt, 1, favorite ? 1 : 0);
    sqlite3_bind_text(stmt, 2, longFileName.c_str(), -1, SQLITE_STATIC);

    bool success = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return success;
}

bool RomDatabase::addPlayTime(const std::string& longFileName, uint32_t secondsPlayed) {
    if (!m_db || secondsPlayed == 0) return false;

    const char* sql = "UPDATE games SET play_time = COALESCE(play_time, 0) + ? WHERE long_file_name = ?;";
    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(secondsPlayed));
    sqlite3_bind_text(stmt, 2, longFileName.c_str(), -1, SQLITE_STATIC);

    bool success = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return success;
}

std::unique_ptr<GameFile> RomDatabase::getGameByFileName(const std::string& longFileName) {
    if (!m_db || longFileName.empty()) {
        return std::unique_ptr<GameFile>(); // Devuelve puntero nulo en VS2010
    }

    const char* sql = 
        "SELECT g.system_id, g.long_file_name, g.game_title, g.file_type, "
        "       g.is_favorite, g.play_time, "
        "       d.id, d.year, d.cloneof, d.romof, d.sourcefile, d.manufacturer, d.description "
        "FROM games g "
        "LEFT JOIN game_data d ON g.game_data_id = d.id "
        "WHERE g.long_file_name = ? "
        "LIMIT 1;";

    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return std::unique_ptr<GameFile>();
    }

    sqlite3_bind_text(stmt, 1, longFileName.c_str(), -1, SQLITE_STATIC);

    std::unique_ptr<GameFile> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = readGameRow(stmt);
    }

    sqlite3_finalize(stmt);
    return result;
}
