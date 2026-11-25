#pragma once

/* ==========================================================================
 * CONTRATO ENTRE SALVIA Y UN CORE EN DLL
 *
 * Lo comparten el frontend (src/libretro/libretro_dynamic.cpp) y las DLL de
 * los cores (libretro/coredll).  En la 360 una DLL solo exporta por ORDINAL
 * (ver el ejemplo DynamicLinkLibrary del SDK: "Only ordinals are supported
 * now"), asi que el numero de cada funcion ES el contrato: los de aqui tienen
 * que coincidir con libretro/coredll/libretro_core.def, no se pueden cambiar
 * y lo nuevo se anade siempre al final.
 *
 * SALVIA_CORE_ABI sube cuando cambia algo que hace incompatibles una DLL y un
 * frontend de versiones distintas; el frontend rechaza la DLL si no coincide.
 * ========================================================================== */

#define SALVIA_CORE_ABI 1

enum {
	CORE_ORD_SET_ENVIRONMENT          = 1,
	CORE_ORD_SET_VIDEO_REFRESH        = 2,
	CORE_ORD_SET_AUDIO_SAMPLE         = 3,
	CORE_ORD_SET_AUDIO_SAMPLE_BATCH   = 4,
	CORE_ORD_SET_INPUT_POLL           = 5,
	CORE_ORD_SET_INPUT_STATE          = 6,
	CORE_ORD_INIT                     = 7,
	CORE_ORD_DEINIT                   = 8,
	CORE_ORD_API_VERSION              = 9,
	CORE_ORD_GET_SYSTEM_INFO          = 10,
	CORE_ORD_GET_SYSTEM_AV_INFO       = 11,
	CORE_ORD_SET_CONTROLLER_PORT      = 12,
	CORE_ORD_RESET                    = 13,
	CORE_ORD_RUN                      = 14,
	CORE_ORD_SERIALIZE_SIZE           = 15,
	CORE_ORD_SERIALIZE                = 16,
	CORE_ORD_UNSERIALIZE              = 17,
	CORE_ORD_CHEAT_RESET              = 18,
	CORE_ORD_CHEAT_SET                = 19,
	CORE_ORD_LOAD_GAME                = 20,
	CORE_ORD_LOAD_GAME_SPECIAL        = 21,
	CORE_ORD_UNLOAD_GAME              = 22,
	CORE_ORD_GET_REGION               = 23,
	CORE_ORD_GET_MEMORY_DATA          = 24,
	CORE_ORD_GET_MEMORY_SIZE          = 25,

	/* Propias de Salvia, a partir del 100 */
	CORE_ORD_SALVIA_CORE_ABI          = 100,
	/* Opcionales: Salvia las usa si la DLL las exporta (ver gendll.pl, columna
	 * de marcas de cores.txt) */
	/* unsigned salvia_set_d3d9_table(void *const *table, unsigned count, unsigned hash):
	 * la tabla del proxy de Direct3D de la 360 (libretro\coredll\d3d9proxy) */
	CORE_ORD_SALVIA_D3D9_TABLE        = 101,
	/* void salvia_core_shutdown(void): despues de retro_deinit y antes de
	 * descargar la DLL, para lo que el core deja vivo entre juegos (hilos
	 * aparcados...) y no puede sobrevivir a la DLL */
	CORE_ORD_SALVIA_CORE_SHUTDOWN     = 102
};
