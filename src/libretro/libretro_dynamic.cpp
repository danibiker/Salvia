/* ==========================================================================
 * Core libretro en DLL: carga, tabla de funciones y las retro_* del frontend.
 * Ver libretro_dynamic.h y coredll_abi.h.
 * ========================================================================== */

#ifdef LIBRETRO_DYNAMIC

#include <libretro/libretro_dynamic.h>
#include <libretro/coredll_abi.h>
#include <libretro/libretro.h>
#include <const/constant.h>
#include <io/dirutil.h>
#include <string.h>

#ifdef _XBOX
	#include <xtl.h>
#else
	#include <windows.h>
#endif

/* En las dos plataformas .dll. En la 360 el fichero es una imagen XEX (la
 * salida de ImageXex), pero LoadLibrary no mira la extension: el ejemplo
 * DynamicLinkLibrary del XDK carga "game:\\dllmodule.dll". Asi no parecen
 * ejecutables que se puedan lanzar. */
static const char* CORE_EXT = ".dll";

#ifdef _XBOX
/* Proxy de Direct3D de la 360 (libretro\coredll\d3d9proxy\d3d9proxy.txt): las
 * direcciones de las funciones de d3d9.lib (y algunas de d3dx9.lib y
 * xgraphics.lib) de Salvia, en el orden de la lista.
 * Una DLL que dibuja con D3D no enlaza su propio d3d9.lib (solo puede haber un
 * Direct3D por proceso) sino unas funciones que saltan a estas. */
#include <d3dx9.h>
#include <xgraphics.h>
#include <libretro/d3d9proxy_list.h>
#define D3DPX_TABLE_ENTRY(n) (void*)&n,
static void* const s_d3d9Proxy[D3DPX_COUNT] = { D3DPX_LIST(D3DPX_TABLE_ENTRY) };
#endif

static const char* CORES_DIR    = "cores";
static const char* LAUNCH_PREFIX = "--core=";
static const char  LAUNCH_SEP    = '|';

/* --- Tabla de la DLL ------------------------------------------------------ */

typedef void     (*fn_set_environment)(retro_environment_t);
typedef void     (*fn_set_video_refresh)(retro_video_refresh_t);
typedef void     (*fn_set_audio_sample)(retro_audio_sample_t);
typedef void     (*fn_set_audio_sample_batch)(retro_audio_sample_batch_t);
typedef void     (*fn_set_input_poll)(retro_input_poll_t);
typedef void     (*fn_set_input_state)(retro_input_state_t);
typedef void     (*fn_void)(void);
typedef unsigned (*fn_unsigned)(void);
typedef void     (*fn_get_system_info)(struct retro_system_info*);
typedef void     (*fn_get_system_av_info)(struct retro_system_av_info*);
typedef void     (*fn_set_controller_port)(unsigned, unsigned);
typedef size_t   (*fn_serialize_size)(void);
typedef bool     (*fn_serialize)(void*, size_t);
typedef bool     (*fn_unserialize)(const void*, size_t);
typedef void     (*fn_cheat_set)(unsigned, bool, const char*);
typedef bool     (*fn_load_game)(const struct retro_game_info*);
typedef bool     (*fn_load_game_special)(unsigned, const struct retro_game_info*, size_t);
typedef void*    (*fn_get_memory_data)(unsigned);
typedef size_t   (*fn_get_memory_size)(unsigned);

struct t_core_table {
	fn_set_environment        set_environment;
	fn_set_video_refresh      set_video_refresh;
	fn_set_audio_sample       set_audio_sample;
	fn_set_audio_sample_batch set_audio_sample_batch;
	fn_set_input_poll         set_input_poll;
	fn_set_input_state        set_input_state;
	fn_void                   init;
	fn_void                   deinit;
	fn_unsigned               api_version;
	fn_get_system_info        get_system_info;
	fn_get_system_av_info     get_system_av_info;
	fn_set_controller_port    set_controller_port_device;
	fn_void                   reset;
	fn_void                   run;
	fn_serialize_size         serialize_size;
	fn_serialize              serialize;
	fn_unserialize            unserialize;
	fn_void                   cheat_reset;
	fn_cheat_set              cheat_set;
	fn_load_game              load_game;
	fn_load_game_special      load_game_special;
	fn_void                   unload_game;
	fn_unsigned               get_region;
	fn_get_memory_data        get_memory_data;
	fn_get_memory_size        get_memory_size;
};

static HMODULE      g_coreModule = NULL;
static t_core_table g_core;
static std::string  g_coreName;
static std::string  g_selfExe;

/* Callbacks que ha registrado Salvia.  initObjects los registra UNA vez al
 * arrancar, cuando a lo mejor todavia no hay core: se guardan y se le pasan a
 * cada DLL al cargarla. */
static retro_environment_t        g_cbEnvironment  = NULL;
static retro_video_refresh_t      g_cbVideo        = NULL;
static retro_audio_sample_t       g_cbAudio        = NULL;
static retro_audio_sample_batch_t g_cbAudioBatch   = NULL;
static retro_input_poll_t         g_cbInputPoll    = NULL;
static retro_input_state_t        g_cbInputState   = NULL;

/* Entre retro_init y retro_deinit (ver unload) */
static bool g_coreInited = false;

static void* coreProc(HMODULE h, int ordinal) {
	return (void*)GetProcAddress(h, (LPCSTR)(ULONG_PTR)ordinal);
}

namespace CoreDll {

std::string pathFor(const std::string& coreName) {
	const std::string sep = Constant::getFileSep();
	return Constant::getAppDir() + sep + CORES_DIR + sep + coreName + CORE_EXT;
}

bool exists(const std::string& coreName) {
	return !coreName.empty() && dirutil::fileExists(pathFor(coreName).c_str());
}

bool isLoaded() { return g_coreModule != NULL; }
const std::string& name() { return g_coreName; }

void setSelfExecutable(const std::string& exe) { g_selfExe = exe; }
const std::string& selfExecutable() { return g_selfExe; }

void unload() {
	if (g_coreModule == NULL) return;
	/* Si quedo inicializado (retro_init sin su retro_deinit, que pasa cuando
	 * falla la carga de un juego: closeGame solo cierra si hay juego), se cierra
	 * aqui. Descargar un core inicializado dejaria vivos sus hilos sobre codigo
	 * que ya no existe. */
	if (g_coreInited) {
		LOG_INFO("CoreDll: %s seguia inicializado, retro_deinit antes de descargar", g_coreName.c_str());
		g_core.deinit();
		g_coreInited = false;
	}
	/* Lo que el core deja vivo entre juegos (hilos aparcados...) para el
	 * ejecutable de un solo core, y que no puede sobrevivir a la DLL. Opcional. */
	typedef void (*fn_shutdown)(void);
	fn_shutdown shutdown = (fn_shutdown)coreProc(g_coreModule, CORE_ORD_SALVIA_CORE_SHUTDOWN);
	if (shutdown != NULL) {
		shutdown();
	}
	LOG_INFO("CoreDll: descargando %s", g_coreName.c_str());
	FreeLibrary(g_coreModule);
	g_coreModule = NULL;
	memset(&g_core, 0, sizeof(g_core));
	g_coreName.clear();
}

bool load(const std::string& coreName) {
	/* El que haya se descarga aunque sea el mismo: recargar la DLL deja el core
	 * como recien arrancado (ver GameMenu::launchProgram). Para reutilizarla
	 * si es el mismo core, volver a poner antes del unload():
	 *     if (coreName == g_coreName) return true;
	 */
	if (g_coreModule != NULL) {
		unload();
	}

	const std::string path = pathFor(coreName);
	HMODULE h = LoadLibraryA(path.c_str());
	if (h == NULL) {
		const DWORD err = GetLastError();
		LOG_ERROR("CoreDll: no se puede cargar %s (error %u)", path.c_str(), (unsigned)err);
		#ifdef _XBOX
		/* 487 = ERROR_INVALID_ADDRESS: la imagen no cabe en su direccion base
		 * (ver BaseAddress en libretro\coredll\gendll.pl) */
		if (err == ERROR_INVALID_ADDRESS)
			LOG_ERROR("CoreDll: la imagen de %s no cabe en su direccion base: o pisa a salvia.xex o pasa de 0x8C000000", coreName.c_str());
		#endif
		return false;
	}

	/* Antes que nada, que sea de esta version */
	typedef unsigned (*fn_abi)(void);
	fn_abi abi = (fn_abi)coreProc(h, CORE_ORD_SALVIA_CORE_ABI);
	if (abi == NULL || abi() != SALVIA_CORE_ABI) {
		LOG_ERROR("CoreDll: %s es de otra version (ABI %u, se espera %u)", path.c_str(),
			abi != NULL ? abi() : 0u, (unsigned)SALVIA_CORE_ABI);
		FreeLibrary(h);
		return false;
	}

	t_core_table t;
	memset(&t, 0, sizeof(t));
	t.set_environment            = (fn_set_environment)       coreProc(h, CORE_ORD_SET_ENVIRONMENT);
	t.set_video_refresh          = (fn_set_video_refresh)     coreProc(h, CORE_ORD_SET_VIDEO_REFRESH);
	t.set_audio_sample           = (fn_set_audio_sample)      coreProc(h, CORE_ORD_SET_AUDIO_SAMPLE);
	t.set_audio_sample_batch     = (fn_set_audio_sample_batch)coreProc(h, CORE_ORD_SET_AUDIO_SAMPLE_BATCH);
	t.set_input_poll             = (fn_set_input_poll)        coreProc(h, CORE_ORD_SET_INPUT_POLL);
	t.set_input_state            = (fn_set_input_state)       coreProc(h, CORE_ORD_SET_INPUT_STATE);
	t.init                       = (fn_void)                  coreProc(h, CORE_ORD_INIT);
	t.deinit                     = (fn_void)                  coreProc(h, CORE_ORD_DEINIT);
	t.api_version                = (fn_unsigned)              coreProc(h, CORE_ORD_API_VERSION);
	t.get_system_info            = (fn_get_system_info)       coreProc(h, CORE_ORD_GET_SYSTEM_INFO);
	t.get_system_av_info         = (fn_get_system_av_info)    coreProc(h, CORE_ORD_GET_SYSTEM_AV_INFO);
	t.set_controller_port_device = (fn_set_controller_port)   coreProc(h, CORE_ORD_SET_CONTROLLER_PORT);
	t.reset                      = (fn_void)                  coreProc(h, CORE_ORD_RESET);
	t.run                        = (fn_void)                  coreProc(h, CORE_ORD_RUN);
	t.serialize_size             = (fn_serialize_size)        coreProc(h, CORE_ORD_SERIALIZE_SIZE);
	t.serialize                  = (fn_serialize)             coreProc(h, CORE_ORD_SERIALIZE);
	t.unserialize                = (fn_unserialize)           coreProc(h, CORE_ORD_UNSERIALIZE);
	t.cheat_reset                = (fn_void)                  coreProc(h, CORE_ORD_CHEAT_RESET);
	t.cheat_set                  = (fn_cheat_set)             coreProc(h, CORE_ORD_CHEAT_SET);
	t.load_game                  = (fn_load_game)             coreProc(h, CORE_ORD_LOAD_GAME);
	t.load_game_special          = (fn_load_game_special)     coreProc(h, CORE_ORD_LOAD_GAME_SPECIAL);
	t.unload_game                = (fn_void)                  coreProc(h, CORE_ORD_UNLOAD_GAME);
	t.get_region                 = (fn_unsigned)              coreProc(h, CORE_ORD_GET_REGION);
	t.get_memory_data            = (fn_get_memory_data)       coreProc(h, CORE_ORD_GET_MEMORY_DATA);
	t.get_memory_size            = (fn_get_memory_size)       coreProc(h, CORE_ORD_GET_MEMORY_SIZE);

	/* Las 25 son obligatorias en la API de libretro: si falta una, la DLL no
	 * se hizo con libretro_core.def */
	void** p = (void**)&t;
	for (std::size_t i = 0; i < sizeof(t) / sizeof(void*); i++) {
		if (p[i] == NULL) {
			LOG_ERROR("CoreDll: a %s le falta la funcion de ordinal %u", path.c_str(), (unsigned)(i + 1));
			FreeLibrary(h);
			return false;
		}
	}

	#ifdef _XBOX
	/* Si dibuja con Direct3D, su proxy necesita la tabla antes de que el core
	 * haga nada (retro_set_environment ya puede pedir el device). */
	typedef unsigned (*fn_d3d9_table)(void* const*, unsigned, unsigned);
	fn_d3d9_table d3d9Table = (fn_d3d9_table)coreProc(h, CORE_ORD_SALVIA_D3D9_TABLE);
	if (d3d9Table != NULL) {
		if (d3d9Table(s_d3d9Proxy, D3DPX_COUNT, D3DPX_HASH) != D3DPX_COUNT) {
			LOG_ERROR("CoreDll: el proxy de Direct3D de %s es de otra lista (Salvia: %u funciones, hash %08X); regenerar con gend3d9proxy.pl y recompilar los dos",
				path.c_str(), (unsigned)D3DPX_COUNT, (unsigned)D3DPX_HASH);
			FreeLibrary(h);
			return false;
		}
	}
	#endif

	g_coreModule = h;
	g_core = t;
	g_coreName = coreName;

	/* Los callbacks que ya tenga Salvia, en el orden de libretro:
	 * set_environment antes que nada (retro_init lo da por hecho). */
	if (g_cbEnvironment) g_core.set_environment(g_cbEnvironment);
	if (g_cbVideo)       g_core.set_video_refresh(g_cbVideo);
	if (g_cbAudio)       g_core.set_audio_sample(g_cbAudio);
	if (g_cbAudioBatch)  g_core.set_audio_sample_batch(g_cbAudioBatch);
	if (g_cbInputPoll)   g_core.set_input_poll(g_cbInputPoll);
	if (g_cbInputState)  g_core.set_input_state(g_cbInputState);

	LOG_INFO("CoreDll: cargado %s (%s)", coreName.c_str(), path.c_str());
	return true;
}

std::string buildLaunchParam(const std::string& coreName, const std::string& rest) {
	return std::string(LAUNCH_PREFIX) + coreName + LAUNCH_SEP + rest;
}

std::string takeLaunchParam(std::string& param) {
	/* En Windows el parametro puede venir entre comillas (rutas con espacios) */
	std::string s = param;
	bool quoted = s.size() >= 2 && s[0] == '"' && s[s.size() - 1] == '"';
	if (quoted) s = s.substr(1, s.size() - 2);

	const std::size_t prefixLen = strlen(LAUNCH_PREFIX);
	if (s.compare(0, prefixLen, LAUNCH_PREFIX) != 0) return "";

	const std::size_t sep = s.find(LAUNCH_SEP, prefixLen);
	const std::string core = s.substr(prefixLen, sep == std::string::npos ? std::string::npos : sep - prefixLen);
	param = sep == std::string::npos ? std::string() : s.substr(sep + 1);
	return core;
}

} /* namespace CoreDll */

/* --- retro_* del frontend --------------------------------------------------
 * Sin core cargado hacen lo mismo que libretro_stub.c. */

void retro_set_environment(retro_environment_t cb) {
	g_cbEnvironment = cb;
	if (g_coreModule) g_core.set_environment(cb);
}
void retro_set_video_refresh(retro_video_refresh_t cb) {
	g_cbVideo = cb;
	if (g_coreModule) g_core.set_video_refresh(cb);
}
void retro_set_audio_sample(retro_audio_sample_t cb) {
	g_cbAudio = cb;
	if (g_coreModule) g_core.set_audio_sample(cb);
}
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) {
	g_cbAudioBatch = cb;
	if (g_coreModule) g_core.set_audio_sample_batch(cb);
}
void retro_set_input_poll(retro_input_poll_t cb) {
	g_cbInputPoll = cb;
	if (g_coreModule) g_core.set_input_poll(cb);
}
void retro_set_input_state(retro_input_state_t cb) {
	g_cbInputState = cb;
	if (g_coreModule) g_core.set_input_state(cb);
}

void retro_init(void)   { if (g_coreModule) { g_core.init();   g_coreInited = true;  } }
void retro_deinit(void) { if (g_coreModule) { g_core.deinit(); g_coreInited = false; } }
unsigned retro_api_version(void) { return g_coreModule ? g_core.api_version() : RETRO_API_VERSION; }

void retro_get_system_info(struct retro_system_info *info) {
	if (g_coreModule) { g_core.get_system_info(info); return; }
	info->library_name     = "Salvia";
	info->library_version  = "v1.0.6";
	info->valid_extensions = "";
	info->block_extract    = false;
	info->need_fullpath    = true;
}
void retro_get_system_av_info(struct retro_system_av_info *info) {
	if (g_coreModule) g_core.get_system_av_info(info);
}
void retro_set_controller_port_device(unsigned port, unsigned device) {
	if (g_coreModule) g_core.set_controller_port_device(port, device);
}
void retro_reset(void) { if (g_coreModule) g_core.reset(); }
void retro_run(void)   { if (g_coreModule) g_core.run(); }

size_t retro_serialize_size(void) { return g_coreModule ? g_core.serialize_size() : 0; }
bool retro_serialize(void *data, size_t size) { return g_coreModule ? g_core.serialize(data, size) : false; }
bool retro_unserialize(const void *data, size_t size) { return g_coreModule ? g_core.unserialize(data, size) : false; }

void retro_cheat_reset(void) { if (g_coreModule) g_core.cheat_reset(); }
void retro_cheat_set(unsigned index, bool enabled, const char *code) {
	if (g_coreModule) g_core.cheat_set(index, enabled, code);
}

bool retro_load_game(const struct retro_game_info *game) {
	return g_coreModule ? g_core.load_game(game) : false;
}
bool retro_load_game_special(unsigned game_type, const struct retro_game_info *info, size_t num_info) {
	return g_coreModule ? g_core.load_game_special(game_type, info, num_info) : false;
}
void retro_unload_game(void) { if (g_coreModule) g_core.unload_game(); }
unsigned retro_get_region(void) { return g_coreModule ? g_core.get_region() : RETRO_REGION_NTSC; }

void *retro_get_memory_data(unsigned id) { return g_coreModule ? g_core.get_memory_data(id) : NULL; }
size_t retro_get_memory_size(unsigned id) { return g_coreModule ? g_core.get_memory_size(id) : 0; }

#endif /* LIBRETRO_DYNAMIC */
