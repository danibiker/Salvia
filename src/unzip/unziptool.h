#pragma once

#include <iostream>
#include <vector>
#include <string>
#include <sstream>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstddef>

#include "sevenzip.h"
#include <minizip/unzip.h>
#include <zlib/zlib.h>
#include <io/dirutil.h>
#include "unziptool_common.h"

const int WRITE_BUFFER_SIZE = 65536;

#if defined(_XBOX) || defined(_XBOX360)
    #include <xtl.h>
    #include <io.h> // Para _commit y _fileno
#endif

// Función auxiliar para separar las extensiones y normalizarlas
inline std::vector<std::string> splitExtensions(const std::string& extensions) {
    std::vector<std::string> list;
    std::stringstream ss(extensions);
    std::string ext;
    while (ss >> ext) {
        // Aseguramos que empiecen por punto para la comparacion
        if (ext[0] != '.') ext = "." + ext;
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        list.push_back(ext);
    }
    return list;
}

inline int checkExtractionErrors(int result, std::size_t romsize){
	if (result < 0) {
		// Error detectado
		const char* errorMsg;
		switch (result) {
			case UNZ_CRCERROR:      errorMsg = "Error de CRC (archivo corrupto)"; break;
			case UNZ_BADZIPFILE:    errorMsg = "Archivo ZIP dañado"; break;
			case UNZ_PARAMERROR:    errorMsg = "Error en los parámetros"; break;
			default:                errorMsg = "Error desconocido en la extracción"; break;
		}
		LOG_DEBUG("Error al extraer (%d): %s\n", result, errorMsg);
		return 1;
	} else if ((unsigned int)result != romsize) {
		LOG_DEBUG("Error: Se leyeron %d bytes, pero se esperaban %lu\n", result, (unsigned long)romsize);
		return 2;
	} else {
		LOG_DEBUG("Extracción completada con éxito.\n");
		return 0;
	}
}

inline int getZipFileCount(const std::string& rompath) {
    unzFile uf = unzOpen(rompath.c_str());
    if (!uf) return 0;
    unz_global_info global_info;
    int res = unzGetGlobalInfo(uf, &global_info);
    unzClose(uf);
    if (res != UNZ_OK) return 0;
    // number_entry es el total de ficheros/directorios dentro del ZIP
    return (int)global_info.number_entry;
}



/**
 * Detecta si un archivo es una BIOS o firmware interno de MAME.
 * Optimizada para no consumir ciclos excesivos en el PowerPC de la Xbox 360.
 */
inline bool isBiosFile(const std::string& filename) {
    // 1. Convertir a minúsculas una sola vez
    std::string name = filename;
    std::transform(name.begin(), name.end(), name.begin(), ::tolower);

    // 2. Filtros rápidos (Palabras clave universales)
    if (name.find("bios") != std::string::npos) return true;
    if (name.find("boot") != std::string::npos) return true;

    // 3. Patrones específicos de drivers de MAME 2003+
    static const char* patterns[] = {
        // Neo-Geo (Sistemas arcade más comunes)
        "neo-", "uni-b", "neodebug", "sp-", "usa_2slt", "asia-s3", "vs-bios",
        // Capcom / Sony PSX (Sistemas ZN1, ZN2, CPS3)
        "scph", "psx", "zn1", "zn2", "cpzn", "acpsx", "nocash",
        // Sega (ST-V, Naomi, MegaPlay)
        "stvbios", "segabill", "epr-", "317-", "gbi-", "mpr-",
        // Konami (GV, GX, Viper, NW573)
        "konamigv", "konamigx", "kviper", "sys573", "gq711",
        // Namco (System 246, 256 y C352)
        "sys246", "sys256", "namco", "c352",
        // Otros (PGM, Kaneko, Gaelco)
        "pgm", "3do", "cdi", "decocass", "alg_bios", "skns"
    };

    // 4. Bucle de búsqueda (Sencillo para el compilador de VS2010)
    const int numPatterns = sizeof(patterns) / sizeof(patterns[0]);
    for (int i = 0; i < numPatterns; ++i) {
        if (name.find(patterns[i]) != std::string::npos) {
            return true;
        }
    }

    // 5. Filtro por extensión de firmware común en MAME
    // Algunos firmwares no tienen nombre descriptivo pero sí estas extensiones
    if (name.size() > 4) {
        std::string ext = name.substr(name.size() - 4);
        if (ext == ".sp1" || ext == ".key" || ext == ".dat") {
            return true;
        }
    }

    return false;
}

inline int getZipFileCountFiltered(const std::string& rompath) {
    unzFile uf = unzOpen(rompath.c_str());
    if (!uf) return 0;

    int realCount = 0;
    int res = unzGoToFirstFile(uf);
    while (res == UNZ_OK) {
        char filename[256];
        unz_file_info info;
        unzGetCurrentFileInfo(uf, &info, filename, sizeof(filename), NULL, 0, NULL, 0);
        
        std::string name = filename;
        // Convertimos a minúsculas para comparar
        std::transform(name.begin(), name.end(), name.begin(), ::tolower);

        // FILTRO: Si NO contiene palabras clave de BIOS, lo contamos
        if (!isBiosFile(name)) {
            realCount++;
        }

        res = unzGoToNextFile(uf);
    }
    unzClose(uf);
    return realCount;
}

inline bool unzip7z(const std::string& rompath,const std::string& extensions, bool toMemory, const std::string& tempDir, unzippedFileInfo &ret){
	float prog;
	std::string err;
	bool extracted = SevenZip::extractOneFileByExt(rompath, tempDir, extensions, &prog, &err, toMemory, ret);
	return extracted;
}

inline bool unzip(const std::string& rompath,const std::string& extensions, bool toMemory, const std::string& tempDir, unzippedFileInfo &ret){
	bool found = false;
	LOG_DEBUG("Zip detected. Searching for compatible extension...\n");
    unzFile uf = unzOpen(rompath.c_str());
    if (!uf) return found;
	    
    int res = unzGoToFirstFile(uf);
    while (res == UNZ_OK) {
        char filenameInZip[256];
        unz_file_info fileInfo;
        unzGetCurrentFileInfo(uf, &fileInfo, filenameInZip, sizeof(filenameInZip), NULL, 0, NULL, 0);

        const std::string currentFile = filenameInZip;
		const std::string currentExt = dirutil::getExtension(currentFile, false);
        const bool match = dirutil::foundFilter(extensions, "", currentExt, "");

        if (match) {
            if (unzOpenCurrentFile(uf) == UNZ_OK) {
                ret.romsize = fileInfo.uncompressed_size;
                ret.fileNameInsideZip = currentFile;
                if (toMemory) {
                    if (ret.romsize > MAX_MEM_SIZE) {
                        ret.errorCode = -2;
                    } else {
                        ret.memoryBuffer = malloc(ret.romsize);
                        if (ret.memoryBuffer) {
                            int result = unzReadCurrentFile(uf, ret.memoryBuffer, (unsigned int)ret.romsize);
                            found = checkExtractionErrors(result, ret.romsize) == 0;
                        }
                    }
                } else {
                    // Extracción a disco (Temp)
                    ret.extractedPath = tempDir + Constant::getFileSep() + "extractedRom." + currentExt;
                    FILE* fout = fopen(ret.extractedPath.c_str(), "wb");
                    if (fout) {
                        // Buffer de 64KB: Optimo para el DMA del HDD de Xbox 360
                        char writeBuf[WRITE_BUFFER_SIZE]; 
                        int bytesRead;
                        while ((bytesRead = unzReadCurrentFile(uf, writeBuf, WRITE_BUFFER_SIZE)) > 0) {
							if (fwrite(writeBuf, 1, bytesRead, fout) != (std::size_t)bytesRead) {
								LOG_DEBUG("Error de escritura en disco (disco lleno?)\n");
								break;
							}
						}
						if (bytesRead < 0) {
							LOG_DEBUG("Error en la descompresión: %d\n", bytesRead);
							found = false;
						} else {
							found = true;
						}
                        // SYNC CRÍTICO: Asegurar que el Core vea el archivo completo
                        fflush(fout);
                        #ifdef _XBOX
                            _commit(_fileno(fout)); 
                        #endif
                        fclose(fout);
                    } else {
						LOG_DEBUG("Error extracting to file\n");
					}
                }
                unzCloseCurrentFile(uf); 
                if (found || ret.errorCode == -2) break;
            }
        }
        res = unzGoToNextFile(uf);
    }
    unzClose(uf);
	return found;
}

inline unzippedFileInfo unzipOrLoad(const std::string& rompath, const std::string& extensions, bool toMemory, const std::string& tempDir) {
    unzippedFileInfo ret;
	bool found;

    ret.originalPath = rompath;
    ret.errorCode = -1; // Por defecto error
    ret.memoryBuffer = NULL;
    ret.romsize = 0;

    // Deteccion de ZIP por Magic Number (Endian-Safe)
    FILE* fTest = fopen(rompath.c_str(), "rb");
    if (!fTest) {
        LOG_DEBUG("Unable to open file: %s\n", rompath.c_str());
        return ret;
    }
    uint32_t magic = 0;
    fread(&magic, 4, 1, fTest);
    fclose(fTest);

    // En Xbox (Big Endian), el magic de PKZip (0x50 0x4B 0x03 0x04) 
    // se lee de forma distinta. Normalizamos para la comparación.
    #ifdef _XBOX
        magic = _byteswap_ulong(magic); 
    #endif

    // Si no es un zip, lo cargamos directamente
    if (magic != 0x04034B50 && magic != 0xAFBC7A37) {
        FILE* f = fopen(rompath.c_str(), "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            ret.romsize = ftell(f);
            fseek(f, 0, SEEK_SET);

            if (toMemory) {
                if (ret.romsize > MAX_MEM_SIZE) {
                    fclose(f);
                    ret.errorCode = -2; 
                    LOG_DEBUG("File too big for RAM: %Iu\n", ret.romsize);
                    return ret;
                }
                ret.memoryBuffer = malloc(ret.romsize);
                if (ret.memoryBuffer) fread(ret.memoryBuffer, 1, ret.romsize, f);
            }
            ret.extractedPath = rompath;
            ret.errorCode = 0;
            fclose(f);
            LOG_DEBUG("Normal file loaded. Size: %Iu\n", ret.romsize);
        }
        return ret;
    } else if (magic == 0x04034B50) {
		// Es un ZIP (PK\x03\x04)
		found = unzip(rompath, extensions, toMemory, tempDir, ret);
	} else if (magic == 0xAFBC7A37){
		// Es un 7Z (7z\xBC\xAF)
		found = unzip7z(rompath, extensions, toMemory, tempDir, ret);
	}

    if (found) {
        ret.errorCode = 0;
        LOG_DEBUG("Extraction successful: %s\n", toMemory ? "RAM" : "DISK");
    }
    return ret;
}



/* Ruta en minusculas y con '\' como separador.  En el zip las rutas van con
 * '/' ("Databases/colecodb.xml") y las de destino con '\', y asi se comparan. */
inline std::string normalizeZipPath(const std::string& path) {
    std::string s = path;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '/') s[i] = '\\';
        else s[i] = (char)::tolower((unsigned char)s[i]);
    }
    return s;
}

/* true si 'path' acaba en 'suffix' y el sufijo empieza en un componente entero:
 * "x:\system\databases\colecodb.xml" acaba en "databases\colecodb.xml" y en
 * "colecodb.xml", pero no en "abases\colecodb.xml".  Las dos ya normalizadas. */
inline bool pathEndsWithComponents(const std::string& path, const std::string& suffix) {
    if (suffix.empty() || suffix.size() > path.size()) return false;
    const std::size_t start = path.size() - suffix.size();
    if (path.compare(start, suffix.size(), suffix) != 0) return false;
    return start == 0 || path[start - 1] == '\\';
}

/* Extrae del zip los ficheros de filesToExtract (rutas completas de destino).
 * Una entrada del zip se extrae en la ruta de destino que ACABA en su ruta
 * relativa dentro del zip: "Databases/colecodb.xml" va a
 * "...\system\Databases\colecodb.xml", y una entrada en la raiz del zip
 * ("scph1001.bin") a la ruta que acabe en ese nombre, como hasta ahora. */
inline unzippedFileInfo extractFiles(const std::string& filepath, const std::vector<std::string>& filesToExtract) {
    dirutil dir;
	unzippedFileInfo ret;
    ret.originalPath = filepath;
    ret.errorCode = -1; // Por defecto error
    ret.memoryBuffer = NULL;
    ret.romsize = 0;

    // 1. Detección de ZIP por Magic Number (Endian-Safe)
    FILE* fTest = fopen(filepath.c_str(), "rb");
    if (!fTest) {
        LOG_DEBUG("Unable to open file: %s\n", filepath.c_str());
        return ret;
    }
    uint32_t magic = 0;
    fread(&magic, 4, 1, fTest);
    fclose(fTest);

    // En Xbox (Big Endian), el magic de PKZip (0x50 0x4B 0x03 0x04) 
    // se lee de forma distinta. Normalizamos para la comparación.
    #ifdef _XBOX
        magic = _byteswap_ulong(magic); 
    #endif

    // --- CASO 1: NO ES UN ZIP ---
    if (magic != 0x04034b50) {
        return ret;
    }

    // --- CASO 2: ES UN ZIP (Extracción con Minizip) ---
    LOG_DEBUG("Zip detected. Searching for files...\n");
    unzFile uf = unzOpen(filepath.c_str());
    if (!uf) return ret;

    // Las rutas de destino se normalizan una sola vez, no en cada entrada del zip
    std::vector<std::string> targets;
    targets.reserve(filesToExtract.size());
    for (std::size_t i = 0; i < filesToExtract.size(); ++i) {
        targets.push_back(normalizeZipPath(filesToExtract[i]));
    }

    bool found = false;
    int res = unzGoToFirstFile(uf);
    while (res == UNZ_OK) {
        char filenameInZip[256];
        unz_file_info fileInfo;
        unzGetCurrentFileInfo(uf, &fileInfo, filenameInZip, sizeof(filenameInZip), NULL, 0, NULL, 0);

        // Ruta relativa dentro del zip, normalizada como las de destino
        std::string currentFile = normalizeZipPath(filenameInZip);

        // Comprobacion de la ruta.  Las entradas de directorio ("Databases/") no
        // se extraen: la carpeta se crea al escribir el primer fichero que tenga.
        bool match = false;
        if (!currentFile.empty() && currentFile[currentFile.size() - 1] != '\\') {
            for (std::size_t i = 0; i < targets.size(); ++i) {
                if (pathEndsWithComponents(targets[i], currentFile)) {
                    match = true;
                    ret.extractedPath = filesToExtract[i];
                    break;
                }
            }
        }

        if (match) {
            if (unzOpenCurrentFile(uf) == UNZ_OK) {
                ret.romsize = fileInfo.uncompressed_size;
                ret.fileNameInsideZip = filenameInZip;

				std::string extractDir = dir.getFolder(ret.extractedPath);
				if (!extractDir.empty() && !dir.dirExists(extractDir.c_str())){
					dir.createDirRecursive(extractDir.c_str());
				}

                // Extracción a disco (Temp)
                FILE* fout = fopen(ret.extractedPath.c_str(), "wb");
                if (fout) {
                    // Buffer de 64KB: Óptimo para el DMA del HDD de Xbox 360
                    char writeBuf[WRITE_BUFFER_SIZE]; 
                    int bytesRead;
                    while ((bytesRead = unzReadCurrentFile(uf, writeBuf, WRITE_BUFFER_SIZE)) > 0) {
						if (fwrite(writeBuf, 1, bytesRead, fout) != (size_t)bytesRead) {
							LOG_DEBUG("Error de escritura en disco (disco lleno?)\n");
							break;
						}
					}
					if (bytesRead < 0) {
						LOG_DEBUG("Error en la descompresión: %d\n", bytesRead);
						found = false;
					} else {
						found = true;
					}

                    fflush(fout);
                    #ifdef _XBOX
                        _commit(_fileno(fout)); 
                    #endif
                    fclose(fout);
                } else {
					LOG_DEBUG("Error extracting to file\n");
				}

                unzCloseCurrentFile(uf); 
                if (ret.errorCode == -2) break;
            }
        }
        res = unzGoToNextFile(uf);
    }

    unzClose(uf);
    if (found) {
        ret.errorCode = 0;
        LOG_DEBUG("Extraction successful");
    }
    return ret;
}