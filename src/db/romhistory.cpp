#include "romhistory.h"


RomHistory::RomHistory(void) : m_db(NULL) {}


RomHistory::~RomHistory(void){
	close();
}

bool RomHistory::executeSQL(const char* sql) {
    if (!m_db) return false;
    char* errMsg = NULL;
    int rc = sqlite3_exec(m_db, sql, NULL, NULL, &errMsg);
    if (rc != SQLITE_OK) {
        if (errMsg) sqlite3_free(errMsg);
        return false;
    }
    return true;
}

bool RomHistory::open(){
	std::string dbHistoryPath = dirutil::getPathPrefix("history.db");
	return open(dbHistoryPath);
}

bool RomHistory::open(const std::string& dbPath) {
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
        "CREATE TABLE IF NOT EXISTS history ("
        "    id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "    system TEXT NOT NULL,"
        "    long_file_name TEXT NOT NULL UNIQUE,"
        "    game_title TEXT NOT NULL"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_games_title ON games(system, game_title COLLATE NOCASE);";

    if (!executeSQL(createTablesSQL)) {
        return false;
    }

	return true;
}

void RomHistory::close() {
    if (m_db) {
        sqlite3_close(m_db);
        m_db = NULL;
    }
}

bool RomHistory::beginTransaction() {
    return executeSQL("BEGIN TRANSACTION;");
}

bool RomHistory::commitTransaction() {
    return executeSQL("COMMIT;");
}

bool RomHistory::rollbackTransaction() {
    return executeSQL("ROLLBACK;");
}

bool RomHistory::insertGame(const GameHistory& game) {
    const char* sqlGame = 
        "INSERT INTO history (system, long_file_name, game_title) "
        "VALUES (?, ?, ?);";

    sqlite3_stmt* stmtGame = NULL;
    if (sqlite3_prepare_v2(m_db, sqlGame, -1, &stmtGame, NULL) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_text(stmtGame, 1, game.system.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmtGame, 2, game.longFileName.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmtGame, 3, game.gameTitle.c_str(), -1, SQLITE_STATIC);

    bool success = (sqlite3_step(stmtGame) == SQLITE_DONE);
    sqlite3_finalize(stmtGame);

    return success;
}

bool RomHistory::deleteSystem(const GameHistory& game) {
    const char* sql = 
        "DELETE FROM history WHERE system = ?;";

    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

	sqlite3_bind_text(stmt, 1, game.system.c_str(), -1, SQLITE_STATIC);

    bool success = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);

    return success;
}

bool RomHistory::loadHistory(std::vector<std::unique_ptr<GameHistory>>& outHistory) 
{
    if (!m_db) return false;

    std::string sql = 
		"SELECT "
		"CASE "
		"  WHEN IFNULL(INSTR(h.system, '_'), 0) > 0 THEN substr(h.system, INSTR(h.system, '_') + 1) "
		"  ELSE h.system "
		"END system, "
		"h.long_file_name, h.game_title "
		"FROM history h ";

    sql += "ORDER BY 1 COLLATE NOCASE ASC, h.game_title COLLATE NOCASE ASC;";

    sqlite3_stmt* stmt = NULL;
    if (sqlite3_prepare_v2(m_db, sql.c_str(), -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        outHistory.push_back(readHistoryRow(stmt));
    }

    sqlite3_finalize(stmt);
    return true;
}

std::unique_ptr<GameHistory> RomHistory::readHistoryRow(sqlite3_stmt* stmt) {
    std::unique_ptr<GameHistory> gf(new GameHistory());

	const unsigned char* system = sqlite3_column_text(stmt, 0);
	if (system) gf->system = reinterpret_cast<const char*>(system);

    const unsigned char* path = sqlite3_column_text(stmt, 1);
    if (path) gf->longFileName = reinterpret_cast<const char*>(path);

    const unsigned char* title = sqlite3_column_text(stmt, 2);
    if (title) {
        gf->gameTitle = reinterpret_cast<const char*>(title);
    }

    return gf; // VS2010 aplica move semantics automáticamente al retornar un local unique_ptr
}