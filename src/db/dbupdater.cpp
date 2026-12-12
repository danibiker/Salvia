#include "dbupdater.h"

volatile LONG DbUpdater::updating = 0;
HANDLE DbUpdater::hMainThread = NULL;
UpdateStatus DbUpdater::g_status;

DbUpdater::DbUpdater(){
	InterlockedExchange(&updating, 0);
}

DbUpdater::~DbUpdater(){
}

bool DbUpdater::isUpdating(){
	return InterlockedExchangeAdd(&updating, 0) == 1;
}

void DbUpdater::StartUpdatingAsync(std::vector<ConfigEmu>& emu) {
	if (InterlockedCompareExchange((LONG*)&updating, 1, 0) == 0){
		UpdaterParams* params = new UpdaterParams();
		params->emu = emu;
		hMainThread  = CreateThread(NULL, 0, mainScrapThread, params, CREATE_SUSPENDED, NULL);
		if (hMainThread) {
			Constant::setup_and_run_thread(hMainThread, IO_THREAD, true);
		}
	}
}

DWORD WINAPI DbUpdater::mainScrapThread(LPVOID lpParam){
	UpdaterParams* params = (UpdaterParams*)lpParam;
	InterlockedExchange(&updating, 1);
	g_status.procesados = 0;
	g_status.total = params->emu.size();
	dirutil dir;

	for (std::size_t i=0; i < params->emu.size(); i++){
		strncpy(g_status.emuActual, params->emu[i].name.c_str(), 63);

		ListMenu list(100,100);
		vector<unique_ptr<FileProps>> files;
		string extFilter = " " + params->emu[i].rom_extension;
		extFilter = Constant::replaceAll(extFilter, " ", ".");
		std::string romsdir = dir.getPathPrefix(params->emu[i].rom_directory, CfgLoader::configMain[cfg::roms_path].valueStr);
		
		if (params->emu[i].menu_directory_recursive){
			dir.listFilesRecursive(romsdir.c_str(), files, extFilter, "", true, false, false);
		} else {
			dir.listFiles(romsdir.c_str(), files, extFilter, "", params->emu[i].menu_show_directories, false, false);
		}

		list.filesToList(files, params->emu[i]);
		g_status.procesados++;
	}

	delete params;
	InterlockedExchange(&updating, 0);
	g_status.abortType = ABORT_DB_END;
	return 0;
}