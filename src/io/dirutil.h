#pragma once

#include <stdio.h>

#ifdef _MSC_VER
	#include <direct.h>
	#ifndef chdir
		#define chdir _chdir
	#endif
	#ifndef getcwd
		#define getcwd _getcwd
	#endif

	#define mkdir(path) _mkdir(path)
		
	#ifdef _XBOX
		#include <xtl.h>		
		#define PATH_MAX MAX_PATH
		
		#ifndef S_ISDIR
			#define S_ISDIR(mode) (((mode) & S_IFMT) == S_IFDIR)
		#endif

		#ifndef S_ISREG
			#define S_ISREG(mode) (((mode) & S_IFMT) == S_IFREG)
		#endif
	#else
		#include "../compat/dirent.h"
	#endif
#else
	#include <dirent.h>
#endif

#include <sys/stat.h>
#include <sys/types.h>
#include <vector>
#include <memory>
//#include <filesystem>
#include <fstream>

#include <io/fileprops.h>

#define STR_DIR_EXT "Dir"

class dirutil{
    public :
        dirutil();
        ~dirutil();
        char * getDir(char *buffer);
        char * getDirActual();
		bool isChild(const std::string& parent, const std::string& child);
        
        bool setFileProperties(FileProps *propFile, string ruta);
        unsigned int listFiles(const char *strdir, vector<unique_ptr<FileProps>> &filelist, string filtro, bool order, bool properties);
		unsigned int listFiles(const char *strdir, vector<unique_ptr<FileProps>> &filelist, string filtroExt, string filtroName, bool order, bool properties);
		unsigned int listFiles(const char *strdir, vector<unique_ptr<FileProps>> &filelist, string filtroExt, string filtroName, bool includeDirs, bool order, bool properties);
		unsigned int listFilesRecursive(const char *strdir, vector<unique_ptr<FileProps>> &filelist, string filtro, bool order, bool properties);
		unsigned int listFilesRecursive(const char *strdir, vector<unique_ptr<FileProps>> &filelist, string filtroExt, string filtroName, bool order, bool properties);
		unsigned int listFilesRecursive(const char *strdir, vector<unique_ptr<FileProps>> &filelist, string filtroExt, string filtroName, bool includeDirs, bool order, bool properties);
        string getFolder(string file);
		string getLastFolderOrFilename(string file);
        
        bool changeDirAbsolute(const char *str);
        bool borrarArchivo(string ruta);
		void borrarDir(string path);
		int createDir(std::string dir);
		int createDirRecursive(const char* path);

		static std::string getPathPrefix(std::string filepath, std::string basePath = "");
		static bool fileExists(const char* file);
		static bool dirExists(const char* ruta);
		static bool isDir(const char* ruta);
		static std::string getRelativeDir(std::string filepath, std::string basePath);
		static string dirutil::getFileNameNoExt(const string& file);
		static string getExtension(string file, bool includeDot = true);
		static string getFileName(string file);
		static uint32_t computeRomCrcFromFile(const std::string& path);
		static uint32_t computeRomCrc(const uint8_t* data, std::size_t size);
		/* CRC32 del fichero completo (sin saltar cabeceras ni tope de tamano). ok indica
		 * si se pudo leer entero: un CRC de 0 tambien es valido. */
		static uint32_t computeCrcFromFile(const std::string& path, bool* ok = NULL);
		static bool isDirectChildOf(const std::string& filePath, const std::string& dirPath);
		static bool foundFilter(std::string filtroExt, std::string filtroName, std::string extension, std::string name);
    private:
        char rutaActual[PATH_MAX]; //Ruta actual que se esta navegando
        char* formatdate(char* str, time_t val);
        int findIcon(const char *filename);
		static void checkXboxDrive(std::string &path);
};

