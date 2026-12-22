#pragma once
#include "logger.h"
#include <io/fileio.h>

#ifdef _XBOX
    #include <xtl.h>
#else
    #include <windows.h>
#endif
#include <time.h>


unsigned int Logger::numLogs = 0;
char Logger::messageBuffer[MAX_MSG_BUFFER_LEN]; 
const char* Logger::ERRLEVELSTXT[L_MAX] = { "DEBUG", "INFO", "WARN", "ERROR", "LIBRETRO" };
int Logger::errorLevel = L_DEBUG;

static CRITICAL_SECTION logSync;
static bool csInitialized = false;

Logger::Logger(const char* filename) {
    if (!csInitialized) {
        InitializeCriticalSection(&logSync);
        csInitialized = true;
    }
	size_t len = strlen(filename);
	logFilepath = new char[len + 1]	;
	strcpy_s(logFilepath, len + 1, filename);
}

void Logger::write(int level, const char* fmt, ...) {
#ifdef DEBUG_LOG
	if (!fmt || level < errorLevel || level >= L_MAX) return;
	if (level < 0) level = L_DEBUG;

	EnterCriticalSection(&logSync);

	SYSTEMTIME st;
	GetLocalTime(&st);

	static char header[64];
	_snprintf_s(header, sizeof(header), _TRUNCATE, "%04d-%02d-%02d %02d:%02d:%02d [%s] ",
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, ERRLEVELSTXT[level]);
	OutputDebugStringA(header);

	static char msg[MAX_MSG_BUFFER_LEN];
	va_list args;
	va_start(args, fmt);
	int len = _vsnprintf_s(msg, sizeof(msg), _TRUNCATE, fmt, args);
	va_end(args);

	if (len < 0) len = (int)strlen(msg);

#ifdef _XBOX
	// XAPILIB's OutputDebugStringA crashes (0xC0000005) when given long strings:
	// its internal buffer overflows (~256 chars). Short strings (~30 chars) work.
	// Escape '%' to '%%' and send in small chunks so each call stays under 64 bytes.
	const int MAX_CHUNK = 60;            // max chars per block => every call stays < 64 bytes
	char chunk[MAX_CHUNK + 4];           // room for '%' doubling + NUL
	int j = 0;
	for (int i = 0; i < len; i++) {
		if (msg[i] == '\r' || msg[i] == '\n') {
			//Si ya veniamos de un salto de linea, no lo incluimos
			if (j == 0 || i == 0) continue;
			//Vamos a mostrar el salto de linea
			chunk[j] = '\0';
			OutputDebugStringA(chunk);
			j = 0;
			OutputDebugStringA("\n");
			continue;
		}

		if (msg[i] == '%') chunk[j++] = '%';
		chunk[j++] = msg[i];

		if (j >= MAX_CHUNK || i == len - 1) {
			chunk[j] = '\0';
			OutputDebugStringA(chunk);
			j = 0;
		}
	}
#else
	OutputDebugStringA(msg);
#endif

	if (len == 0 || msg[len - 1] != '\n') {
		OutputDebugStringA("\n");
	}

	LeaveCriticalSection(&logSync);
#endif
}
