#pragma once

/* ==========================================================================
 * CORE LIBRETRO CARGADO COMO DLL (configuracion Release_dynamic)
 *
 * Con LIBRETRO_DYNAMIC el ejecutable no enlaza ningun core: las retro_* que
 * llama todo Salvia estan definidas en libretro_dynamic.cpp y saltan a la DLL
 * cargada (cores\<Core>.dll; en la 360 es una imagen XEX con ese nombre).  Sin DLL
 * cargada se comportan como libretro_stub.c, el frontend sin core de
 * default.xex.
 *
 * Al elegir un juego de un core con DLL, GameMenu::launchProgram carga ese
 * core en el mismo proceso (switchDynamicCore, en salvia.cpp), tambien si es
 * el que ya estaba cargado: cierra el juego y el core actuales, carga la DLL
 * y rehace lo que Salvia prepara por core (opciones, mandos, menus).  El
 * parametro "--core=<Core>|<rom>" solo se usa para relanzarse con el mismo
 * core tras una excepcion: entonces la DLL se carga al arrancar, antes de
 * crear CfgLoader.
 *
 * Un core sin DLL en cores\ se lanza con su ejecutable de siempre.
 * ========================================================================== */

#ifdef LIBRETRO_DYNAMIC

#include <string>

namespace CoreDll {

	/* Carga cores\<coreName>.dll y le pasa los callbacks que Salvia haya
	 * registrado.  false si no existe, no es de esta version (SALVIA_CORE_ABI)
	 * o le falta alguna funcion.  Si ya habia un core cargado, aunque sea el
	 * mismo, lo descarga antes. */
	bool load(const std::string& coreName);

	/* FreeLibrary del core.  Solo despues de retro_deinit: un hilo del core
	 * que siga vivo ejecutaria codigo ya descargado. */
	void unload();

	bool isLoaded();
	/* Nombre del core cargado ("Gambatte"), o vacio */
	const std::string& name();

	/* Ruta de la DLL de un core, exista o no */
	std::string pathFor(const std::string& coreName);
	/* true si el core tiene DLL en cores\ */
	bool exists(const std::string& coreName);

	/* --- Parametro de lanzamiento -------------------------------------------
	 * Datos de lanzamiento en la 360 y argv[1] en Windows: "--core=<Core>|<resto>",
	 * donde <resto> es lo que se pasaba antes (la ruta de la rom, o
	 * START_FROM_EXCEPTION).  Sin el prefijo, el parametro se queda como estaba. */
	std::string buildLaunchParam(const std::string& coreName, const std::string& rest);
	/* Devuelve el core del parametro (o vacio) y deja en 'param' solo el resto */
	std::string takeLaunchParam(std::string& param);

	/* Nombre real del ejecutable (salvia.xex).  Constant::getAppExecutable pasa
	 * a ser el del core cargado ("Gambatte.xex"), que es con lo que compara
	 * GameMenu::emuCanLaunchGame, asi que para relanzarse hay que usar este. */
	void setSelfExecutable(const std::string& exe);
	const std::string& selfExecutable();
}

/* Cambia al core 'coreName' sin relanzar: cierra el juego y el core actuales,
 * carga la DLL nueva y rehace lo que Salvia prepara por core.  false si el core
 * no tiene DLL o no se ha podido cargar.  Definida en salvia.cpp, que es donde
 * vive ese estado. */
bool switchDynamicCore(const std::string& coreName);

#endif
