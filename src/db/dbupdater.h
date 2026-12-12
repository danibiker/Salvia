
#ifdef _XBOX
#include <xtl.h>
#else
#include <Windows.h>
#endif

#include <vector>
#include <beans/structures.h>
#include <uiobjects/listmenu.h>
#include <io/dirutil.h>
#include <io/cfgloader.h>

// Estructura para pasar parametros al hilo principal de scrap
struct UpdaterParams {
    std::vector<ConfigEmu> emu;
};

enum ABORT_DB_TYPE {ABORT_DB_NONE, ABORT_DB_END, ABORT_DB_MAX};

struct UpdateStatus {
    CRITICAL_SECTION cs;
	ABORT_DB_TYPE abortType;
    int procesados;
    int total;
    char emuActual[64];
    char juegoActual[128];
	int remainingMedia;

    UpdateStatus() : procesados(0), total(0),remainingMedia(0) {
        InitializeCriticalSection(&cs);
        emuActual[0] = '\0';
        juegoActual[0] = '\0';
		abortType = ABORT_DB_NONE;
    }
};

class DbUpdater{
public:
	DbUpdater();
	~DbUpdater();

	static UpdateStatus g_status;

	static bool isUpdating();
	static void StartUpdatingAsync(std::vector<ConfigEmu>& emu);

private:
	static volatile LONG updating;
	static HANDLE hMainThread;
	
	static DWORD WINAPI updaterThread(LPVOID lpParam);
	static DWORD WINAPI mainUpdaterThread(LPVOID lpParam);
	static DWORD WINAPI mainScrapThread(LPVOID lpParam);
};