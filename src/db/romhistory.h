#pragma once


#include <string>
#include <vector>

#include <beans/structures.h>
#include "sqlite3.h"
#include <io/dirutil.h>

class RomHistory {
public:
	RomHistory(void);
	~RomHistory(void);
	bool executeSQL(const char* sql);
	bool open();
	bool open(const std::string& dbPath);
	bool deleteByName(const string& consoleName);

	// Control de transacciones (Vital para rendimiento en Xbox 360)
    bool beginTransaction();
    bool commitTransaction();
    bool rollbackTransaction();

	bool insertGame(const GameHistory& game);
	bool loadHistory(std::vector<std::unique_ptr<GameHistory>>& outHistory);
	

private:
	sqlite3* m_db;
    std::string m_dbPath;
	
	std::unique_ptr<GameHistory> readHistoryRow(sqlite3_stmt* stmt);
	void close();
};

