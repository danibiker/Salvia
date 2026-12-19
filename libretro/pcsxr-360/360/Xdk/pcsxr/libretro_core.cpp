/*
 * libretro_core.cpp - Libretro core implementation for PCSXR-360
 *
 * Execution model (libretro-native):
 *
 *   retro_run()
 *     poll input -> frame_done = 0 -> psxCpu->Execute() -> video_cb
 *
 * The CPU PSX runs synchronously inside retro_run on the frontend thread.
 * EmuUpdate() (called from psxRcntUpdate at VBlank) sets the global
 * `frame_done` flag, and the interpreter / PPC dynarec execute loops
 * exit cleanly so we can deliver one frame per retro_run call.
 *
 * Audio path (cycle-driven SPU, no helper thread):
 *   psxRcntUpdate -> SPU_async(cycle, flags=1) -> SoundFeedStreamData ->
 *   audio_batch_cb directamente.  ~12 llamadas por frame NTSC, ~61 frames
 *   estereo por llamada.  El frontend (Salvia) tiene su propio AudioBuffer
 *   de ~93 ms con WriteBlocking + tolerancia a underrun, asi que no
 *   necesitamos un buffer SPSC intermedio en el core.
 *
 * Real parallelism comes from one dedicated Xbox 360 thread with core
 * affinity:
 *   - GPU helper thread (libpcsxcore/gpu.c, core 4): consumer of an SPSC
 *     ring de 128K u32; lo llena chain_enqueue (CPU emulada via
 *     gpuDmaChain) y lo drena gpu_thread_proc invocando GPU_writeDataMem.
 *     Sincronizacion main<->helper mediante ring_drain() en cada acceso
 *     direct desde main.
 *
 * Legacy Sys-functions and PluginTable shims used by the rest of the core
 * are kept at the bottom of this file (formerly in 360/Xdk/pcsxr/xb_sys.c).
 */

#include <xtl.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>   /* atoi (cycle_multiplier, analog_saturation), atof (guncon) */

#include "libretro.h"

extern "C" {
#include "psxcommon.h"
#include "r3000a.h"
#include "cdriso.h"
#include "gpu.h"
#include "plugins.h"
#include "misc.h"
#include "psxmem.h"
#include "pgxp.h"   /* [PGXP] g_pgxp_*, PGXP_Init/Shutdown */
#include "cheat.h"  /* motor de cheats GameShark de PCSX-R (ClearAllCheats/AddCheat/ApplyCheats) */
#include "sio.h"
#include "psxcounters.h"   /* psxGetFps */
#include "spu.h"  /* SPUirq, SPUschedule (cycle-driven SPU event handlers) */
#include "../../plugins/dfsound/spu_config.h"  /* SPUConfig spu_config */
#include "../../plugins/xbox_soft/peops_prof.h"

/* xbPlugins.h declares the static plugin function symbols (PEOPS_*,
 * PAD__*, etc.) without extern-C guards, so it MUST be included inside
 * this extern "C" block.  Otherwise the C++ compiler name-mangles the
 * declarations and the PluginTable initialiser further down references
 * symbols the linker cannot find (the implementations live in C TUs). */
#include "xbPlugins.h"

/* Per-game fix toggles exposed to the frontend as core variables. They
 * live in different compilation units (xbox_soft, dfsound, libpcsxcore)
 * and are applied together by check_game_fixes(). */
extern int      darkforcesfix;       /* xbox_soft/cfg.c */
extern uint32_t dwActFixes;          /* xbox_soft GPU fixes bitmask */
extern int      iUseFixes;           /* xbox_soft gate for dwActFixes */
extern int      iUseDither;          /* xbox_soft dither mode (0/1/2) */
/* unsigned short y NO BOOL: externals.h define BOOL como unsigned short (2
 * bytes) y aqui BOOL seria el de Windows (4) -> escritura fuera de rango. */
extern BOOL     frontmission3fix;    /* libpcsxcore/psxinterpreter.c */

/* Note: tombraider2fix, crashteamracingfix, spuirq, iSPUIRQWait are
 * legacy PEOPS-thread flags. The cycle-driven SPU port (pcsx_rearmed)
 * makes them obsolete:
 *   - Tomb Raider 2 voice silence: handled correctly upstream.
 *   - Crash Team Racing decoded-buffer IRQ: handled correctly upstream.
 *   - SPU IRQ wait: replaced by cycle-correct IRQ delivery via
 *     PSXINT_SPU_IRQ scheduling (no more wait/handshake).
 * The old globals still link (cfg.c stubs them) but nothing reads
 * them inside the new SPU plugin. */
//extern int      collapsed_quad_fix;  /* libpcsxcore/gpu.c — Soul Reaver collapsed-quad workaround */
//extern int      dload_enabled;       /* libpcsxcore/ppc/pR3000A.c — R3000A load-delay-slot peephole */
//extern void     psxRec_setLoadDelay(int enabled); /* toggles dload_enabled + invalidates rec cache */

/* Auto-frameskip — toggleable a runtime via core option.  Cuando esta a 1
 * retro_run mide el tiempo del frame y decide si skipear el render del
 * siguiente, con dos guardas:
 *
 *  1. Cap de 1 skip consecutivo (no encadenamos dos skips).  Evita
 *     stuttering visible.
 *  2. Solo se skipea si el exceso sobre el budget proviene del GPU
 *     thread (gpu_wait grande).  Si el cuello es el dynarec, skipear
 *     no da speedup (primTableSkip solo afecta a la rasterizacion) y
 *     solo introduce el flicker de stipple sin ganancia.  La heuristica
 *     compara gpu_wait_ticks contra el exceso del budget.
 *
 * Estado:
 *  - g_auto_frameskip      : 0/1 desde la core option, leido en check_game_fixes
 *  - s_frame_budget_ticks  : QPC ticks correspondientes a (1 frame + 5% margin),
 *                            re-calculado lazy-init la primera vez con Config.PsxType
 *  - s_skipping_this_frame : si bSkipNextFrame se seteo en la iter anterior,
 *                            esta iter esta saltando el render. Usado para:
 *                              (a) decidir video_cb(NULL) vs video_cb(pPsxScreen)
 *                              (b) cap "no dos skips consecutivos" */
static int           g_auto_frameskip = 0;
static int64_t       s_frame_budget_ticks = 0;
static int           s_skipping_this_frame = 0;

/* Toggle global de dithering, leido por los 3 renderers (Unai/Peops/Duck).
 * 1 = respeta el bit de dither que el juego setea en GP1 (comportamiento PSX
 *     original; algunas pantallas se ven con la matriz Bayer 4x4 caracteristica).
 * 0 = fuerza dither off en todas las primitivas (gana fillrate, evita el cuelgue
 *     de Silent Hill por timing GPU desincronizado en el path lento de gpu_unai).
 * Hot-reloadable via check_game_fixes + RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE
 * porque los 3 renderers lo consultan por primitiva, no en init. */
extern "C" int g_pcsxr_dithering = 0;

/* Widescreen hack (16:9): la GTE (gte_divider.c) comprime la X proyectada 3/4
 * alrededor del centro para ensanchar el FOV, y aqui reportamos aspect 16:9.
 * Init-only ("restart core to apply") para que geometria y aspect vayan juntos:
 * togglearlo en caliente dejaria la imagen comprimida a 4:3 hasta reiniciar. */
extern "C" int g_pcsxr_widescreen = 0;

extern "C" void GPU_setSkipNextFrame(int skip);          /* xbox_soft/gpu.c */
extern void pcsxr_log(enum retro_log_level level, const char *format, ...);

/* gpu_wait_ticks viene declarado por gpu.h dentro del extern "C" block. */

/* Runtime selector for the new SwanStation-derived SW renderer that
 * lives alongside PEOPS in the xbox_soft plugin. Defined in
 * plugins/gpu_duck/gpu_duck_driver.cpp, read by the GP0 dispatch
 * selector in plugins/xbox_soft/gpu.c. */
extern int      duck_gpu_enabled;

/* True Color (24-bit shadow framebuffer) for gpu_duck.  Defined in
 * plugins/gpu_duck/gpu_duck_driver.cpp.  See gpu_duck_c_api.h for the
 * detailed contract.  Called from check_game_fixes() to apply the
 * pcsxr360_true_color libretro option in caliente.  La definicion en
 * gpu_duck_driver.cpp esta dentro de `extern "C" { }`, asi que aqui
 * tenemos que matchearlo para que el linker resuelva el simbolo. */
extern "C" void duck_true_color_set_active(int active);

/* [2026-10-30] Renderizador hardware D3D9 "SwanStation HW"
 * (plugins/gpu_duck/gpu_duck_hw_d3d9.cpp; diseno en HW_D3D9_FASE0.txt).
 * Dibuja con el device de Salvia y le entrega una textura, igual que xbox64:
 * environments 30002 (device) y 30003 (textura) + RETRO_HW_FRAME_BUFFER_VALID. */
extern "C" int  duck_hw_enabled;
/* [fase 3] Opciones del renderizador HW, en caliente (gpu_duck_hw_d3d9.cpp):
 * true color (de pcsxr360_true_color) y filtro de texturas
 * (pcsxr360_hw_texture_filter: 0 nearest, 1 bilineal, 2 JINC2, 3 xBR). */
extern "C" int  g_duck_hw_true_color;
extern "C" int  g_duck_hw_texture_filter;
extern "C" int  g_duck_hw_texture_cache;   /* [2026-11-04] pcsxr360_hw_texture_cache */
/* [2026-11-03] Escala de resolucion interna (pcsxr360_hw_resolution_scale), al
 * cargar el juego: se lee antes de crear el backend. */
extern "C" int  g_duck_hw_resolution_scale;
extern "C" int  duck_hw_available(void);
extern "C" void duck_hw_set_logger(void (*fn)(int level, const char* msg));
extern "C" void duck_hw_set_device(void* device);
extern "C" void duck_hw_frame_begin(void);
extern "C" void duck_hw_frame_end(void);
extern "C" int  duck_hw_take_frame(void** texture, unsigned* width, unsigned* height, int* changed);
extern "C" void duck_hw_release_output(void);
extern "C" void duck_hw_arm_dump(void);

#define RETRO_ENVIRONMENT_SALVIA_GET_D3D_DEVICE   30002  /* IDirect3DDevice9 ** */
#define RETRO_ENVIRONMENT_SALVIA_SET_D3D_TEXTURE  30003  /* salvia_d3d_texture * */

/* TIENE QUE SER IDENTICA A LA DE src/salvia.cpp (y a la de xbox64). */
struct salvia_d3d_texture
{
    void     *texture;
    unsigned  width;
    unsigned  height;
};

static void duck_hw_log_adapter(int level, const char* msg)
{
    static const enum retro_log_level lv[4] = { RETRO_LOG_DEBUG, RETRO_LOG_INFO, RETRO_LOG_WARN, RETRO_LOG_ERROR };
    pcsxr_log(lv[(level < 0) ? 0 : ((level > 3) ? 3 : level)], "%s", msg);
}

/* Async CD-ROM prefetch (port integro pcsx_rearmed: cdrom-async.c).
 * La opcion pcsxr360_cdrom_prefetch mapea a cdra_set_buf_count(): N buffers
 * de prefetch (worker en HW4) o 0 = sin prefetch (lectura sync directa). */
#include "cdrom-async.h"
/* [XBOX360] Ventana de read-ahead (sectores). El worker mantiene ~esta cantidad
 * cacheada por delante del cabezal, absorbiendo los picos de I/O/descompresion
 * (hasta ~340ms) sin que el emu tenga que esperar. 128 sect * 2452B ~= 300KB;
 * a 2x (6.5ms/sector) da ~830ms de colchon, cubre de sobra un pico de 340ms. */
#define CD_PREFETCH_BUFS 128

/* [XBOX360] LidInterrupt() (cdrom.c, declarado en cdrom.h dentro de extern "C"):
 * "patea" la maquina de estados de la tapa (cdrLidSeekInterrupt) para que un
 * cambio de disco se DETECTE aunque el juego no sondee el status del CD. Sin
 * esto, la deteccion depende de que el juego haga polling (FFVII si -> va; MGS
 * al pedir el CD1 en el arranque no lo hace igual -> no detectaba el insert).
 * Declaracion minima aqui para no arrastrar todo cdrom.h. */
extern "C" void LidInterrupt(void);

/* Runtime selector for the gpu_unai SW renderer ported from
 * PCSX-ReARMed.  Defined in plugins/gpu_unai/gpu_unai_driver.cpp.
 * Mutually exclusive with duck_gpu_enabled — the GP0 dispatch
 * selector picks at most one alternate primTable per session. */
extern int      unai_gpu_enabled;
int  unai_init(unsigned short* psx_vram);
void unai_shutdown(void);
void unai_apply_config(void);

/* Mirror the gpu_unai_config_t layout from plugins/gpu_unai/gpu.h.
 * Repeated here so we can populate it from libretro vars without
 * including the gpu_unai header (which would clash with the
 * libpcsxcore gpu.h that this TU already pulls in). */
struct gpu_unai_config_t {
    uint8_t pixel_skip:1;
    uint8_t ilace_force:3;
    uint8_t lighting:1;
    uint8_t fast_lighting:1;
    uint8_t blending:1;
    uint8_t dithering:1;
    uint8_t force_dithering:1;
    uint8_t old_renderer:1;
};
extern struct gpu_unai_config_t gpu_unai_config_ext;

}

/* ===== Libretro callbacks ===== */
static retro_environment_t        environ_cb;
static retro_video_refresh_t      video_cb;
static retro_audio_sample_t       audio_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t         input_poll_cb;
static retro_input_state_t        input_state_cb;

/* 1 si el frontend contesta true a RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
 * acepta RETRO_DEVICE_ID_JOYPAD_MASK y devuelve los 16 botones digitales en
 * un solo int16.  Se pregunta una vez en retro_set_environment (igual que
 * genesis-plus-gx); si no, se cae al modo viejo, boton a boton. */
static bool s_input_bitmasks = false;

/* ===== Controller types (matching pcsx-rearmed convention) ===== */
#define RETRO_DEVICE_PSE_STANDARD  RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 0)
#define RETRO_DEVICE_PSE_ANALOG    RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG,  0)
#define RETRO_DEVICE_PSE_DUALSHOCK RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG,  1)
#define RETRO_DEVICE_PSE_MULTITAP  RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 2)
#define RETRO_DEVICE_PSE_GUNCON    RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_LIGHTGUN, 0)

/* Per-port PSX controller type (PSE_PAD_TYPE_* values from psemu_plugin_defs.h).
 * Array size matches DS_NUM_PORTS in dualshock_pad.c (6: 2 physical + 4 MTAP slaves).
 * Updated by retro_set_controller_port_device; read by PSXInput via libretro_get_pad_type(). */
static int in_type[6];

/* ===== Emulator lifecycle state =====
 * emu_running becomes true after retro_load_game completes successfully and
 * stays true until retro_unload_game.  retro_run gates work on this flag. */
static bool emu_running = false;

/* Modo "BIOS only": el frontend llamo retro_load_game(NULL) para
 * arrancar la consola sin disco.  En este modo:
 *   - emu_setup salta CheckCdrom/LoadCdrom (no hay TOC que leer).
 *   - Force Config.SlowBoot = 1 para que la BIOS pase por su flujo
 *     completo (logo PSX -> shell con MemCard manager + CD player).
 *     Sin SlowBoot, misc.c hace `psxRegs.pc = ra` (shortcut a juego)
 *     y se cuelga porque no hay juego cargado en RAM.
 *   - El disco-virtual queda "ejected": disk_count = 0.
 * El frontend Salvia activa este modo via launchGame("@bios-only"). */
static bool g_boot_bios_only = false;

/* ===== Video state ===== */
extern "C" unsigned char *pPsxScreen;
extern "C" unsigned int   g_pPitch;
extern "C" int            g_useRGB565;
static int display_width  = 320;
static int display_height = 240;
static unsigned current_pixel_format = RETRO_PIXEL_FORMAT_XRGB8888;

/* ===== Audio path =====
 *
 * No mantenemos buffer intermedio en el core.  El SPU (cycle-driven)
 * llama SPU_async(.., flags=1) ~12 veces por frame NTSC (~13 PAL),
 * cada llamada produce ~60 frames estereo.  SoundFeedStreamData los
 * pasa directamente a audio_batch_cb.
 *
 * El frontend (Salvia) mantiene su propio AudioBuffer SPSC con
 * WriteBlocking (~93 ms a 44.1 kHz estereo) que absorbe la jitter y
 * provee backpressure al CPU emulado.  El antiguo ring local
 * audio_buf[] + drenado adaptativo en retro_run quedaron obsoletos
 * cuando se elimino el thread SPU dedicado. */

/* ===== Input state ===== */
static uint16_t libretro_pad_state[6];

/* Deltas del raton de PSX por puerto, ya acotados al byte con signo que manda el
 * protocolo.  Se rellenan en retro_input_poll solo para los puertos configurados
 * como raton y los consume PSxInputReadPort via libretro_get_mouse_state. */
static int8_t libretro_mouse_dx[4];
static int8_t libretro_mouse_dy[4];

/* Posicion absoluta del lightgun por puerto, ya normalizada a 0..1023 en los
 * dos ejes, o PSXGUN_OFFSCREEN si el canon no apunta a la tele.  Se rellenan en
 * retro_input_poll solo para los puertos de tipo GunCon y las consume
 * PSxInputReadPort via libretro_get_gun_state.
 *
 * Arrancan en PSXGUN_OFFSCREEN a proposito: hasta que el frontend entregue una
 * posicion, lo correcto es decirle al juego que no se apunta a nada.  Con 0,0
 * el juego creeria que se apunta a la esquina superior izquierda. */
static int libretro_gun_absx[4] = { PSXGUN_OFFSCREEN, PSXGUN_OFFSCREEN,
                                    PSXGUN_OFFSCREEN, PSXGUN_OFFSCREEN };
static int libretro_gun_absy[4] = { PSXGUN_OFFSCREEN, PSXGUN_OFFSCREEN,
                                    PSXGUN_OFFSCREEN, PSXGUN_OFFSCREEN };

#if PCSXR_DIAG_INSTRUMENTATION
/* Ultimo SCREEN_X/Y crudo que entrego el frontend para el puerto 0, antes de
 * normalizar.  Lo saca el volcado [DISP] junto al resultado, que es la unica
 * forma de distinguir tres fallos que se ven igual ("el raton no mueve nada"):
 *   raw fijo en 0        -> el frontend no da posicion
 *   raw se mueve, pos no -> la normalizacion esta mal
 *   los dos se mueven    -> la posicion llega y el fallo esta mas adelante */
static int g_diag_gun_raw_x = 0;
static int g_diag_gun_raw_y = 0;
#endif

/* Calibracion del GunCon (opciones pcsxr360_gunconadjust*).  Los ratios se
 * guardan multiplicados por 100 (75..125) para que la normalizacion del poll
 * sea entera: el float solo aparece al leer la opcion, no por frame. */
static int g_guncon_adj_x    = 0;
static int g_guncon_adj_y    = 0;
static int g_guncon_ratio_x100 = 100;
static int g_guncon_ratio_y100 = 100;
static uint8_t  libretro_analog[6][4];   /* [port][lx, ly, rx, ry] */

/* Umbral de saturacion del stick en unidades de eje (|v| >= umbral -> rail).
 * Precalculado desde pcsxr360_analog_saturation para no dividir por frame.
 * 32767 = opcion a 0 = comportamiento historico exacto (solo el propio rail). */
static int      g_analog_sat_thr = 32767;

/* ===== Game path storage ===== */
static char game_path_store[1024];

#define PATH_MAX_LENGTH 4096

static void disk_register_interface(void);

/* Forward declaration: defined further down alongside the
 * retro_get_memory_* implementations.  Called from retro_load_game
 * after emu_setup() so the descriptors capture live psxM_2/psxH_2/
 * psxR_2 pointers. */
static void set_retro_memmap(void);

/* ======================================================================
 * LIBRETRO CALLBACK SETTERS
 * ====================================================================== */

void retro_set_environment(retro_environment_t cb) {
    environ_cb = cb;

    /* ¿El frontend da los botones digitales en un mapa?  Salvia contesta que
     * si en salvia.cpp y retro_input_state atiende RETRO_DEVICE_ID_JOYPAD_MASK.
     * Con esto poll_libretro_input pide los 16 botones en una llamada por
     * puerto y frame en vez de 16. */
    s_input_bitmasks = (cb && cb(RETRO_ENVIRONMENT_GET_INPUT_BITMASKS, NULL))
                     ? true : false;

    /* [XBOX360] Opciones en formato libretro V2 CON CATEGORIAS: el menu de core
     * options de Salvia las agrupa en submenus por category_key. La LECTURA de
     * valores NO cambia (sigue por RETRO_ENVIRONMENT_GET_VARIABLE con las mismas
     * keys en read_bool_var / check_pixel_format / check_game_fixes /
     * check_gpu_renderer_initial_only / check_threading_initial_only). Salvia
     * siempre reporta version 2, asi que la rama V2 siempre corre. Los value
     * strings deben ser IDENTICOS a los de antes (los compara la lectura); el
     * label NULL hace que se muestre el value tal cual. desc = etiqueta plana
     * (fallback), desc_categorized = etiqueta corta que se ve en el submenu. */
    static struct retro_core_option_v2_category option_cats[] = {
        { "video",       "Video",              NULL },
        { "performance", "Performance",        NULL },
        { "system",      "System",             NULL },
        { "gamefixes",   "Game Fixes (PEOPS)", NULL },
        { "input",       "Input",              NULL },
        { NULL, NULL, NULL }
    };

    static struct retro_core_option_v2_definition option_defs[] = {
        /* ---------- Video ---------- */
        {
            "pcsxr360_gpu_renderer",
            "GPU Renderer (restart core to apply)", "GPU Renderer (restart to apply)",
            NULL, NULL, "video",
            { { "Unai", NULL }, { "Peops", NULL }, { "SwanStation", NULL },
              { "SwanStation HW", "SwanStation HW (Direct3D 9)" }, { NULL, NULL } },
            "SwanStation HW"
        },
        {
            "pcsxr360_pixel_format",
            "Pixel Format", "Pixel Format",
            NULL, NULL, "video",
            { { "RGB565", NULL }, { "XRGB8888", NULL }, { NULL, NULL } },
            "XRGB8888"
        },
        /* Dithering: respeta el bit de dither que el juego setea en GP1.
         * Cuando ON, las primitivas de Gouraud/lighting/blending pasan por el
         * camino con offsets de la matriz Bayer 4x4 y reclamp por canal:
         * imagen mas fiel a la PSX original pero ~15-20% mas fillrate.
         * Cuando OFF, todas las primitivas saltan el dither. Aplica a los 3
         * renderers (Unai, Peops, SwanStation). Cambia en caliente. */
        {
            "pcsxr360_dithering",
            "Dithering (PSX-style color quantization)", "Dithering",
            NULL, NULL, "video",
            { { "enabled", NULL }, { "disabled", NULL }, { NULL, NULL } },
            "disabled"
        },
        /* True Color (24-bit internal rendering): elimina banding sin dither.
         * Mantiene un framebuffer paralelo 8-bit/canal junto al BGR555 normal.
         * Solo aplica al renderer SwanStation + pixel_format XRGB8888 (los
         * otros renderers ignoran el flag).  Defaults:
         *   - auto: ON si renderer=SwanStation Y pixel_format=XRGB8888
         *   - enabled: forzado ON (si no es SwanStation no surte efecto)
         *   - disabled: forzado OFF
         * Coste: +2MB RAM, ~10-15% mas fillrate por el doble store en
         * ShadePixel. */
        {
            "pcsxr360_true_color",
            "True Color 24-bit (SwanStation + XRGB8888, SwanStation HW)", "True Color 24-bit",
            "SwanStation (software): solo con Pixel Format = XRGB8888. "
            "SwanStation HW: dibuja con 8 bits por canal en la GPU (sin bandas; "
            "el dithering se ignora). auto = activado en SwanStation HW.",
            NULL, "video",
            { { "auto", NULL }, { "enabled", NULL }, { "disabled", NULL }, { NULL, NULL } },
            "auto"
        },
        /* [fase 3] Filtro de texturas del renderizador SwanStation HW (en la
         * GPU, por shader).  Los de upstream en su variante de "alfa binario":
         * D3D9 no tiene dual-source blending para los bordes suaves.  Cambia
         * en caliente (recompila los shaders de lotes al empezar el frame). */
        {
            "pcsxr360_hw_texture_filter",
            "Texture Filtering (SwanStation HW only)", "Texture Filtering (SwanStation HW)",
            "Filtro de las texturas en la GPU, solo con el renderizador SwanStation HW. "
            "Nearest = sin filtro (como la PSX). Bilinear = suavizado. "
            "JINC2 = suavizado mas nitido. xBR = reescalado de bordes (el mas caro).",
            NULL, "video",
            { { "Nearest", "Nearest (off)" }, { "Bilinear", NULL }, 
#ifndef _XBOX
			  { "JINC2", NULL }, { "xBR", NULL },
#endif
              { NULL, NULL } },
            "Nearest"
        },
        /* [2026-11-04] Cache de paginas decodificadas de SwanStation HW (en
         * caliente).  Windows y Xbox. */
        {
            "pcsxr360_hw_texture_cache",
            "Texture Cache (SwanStation HW only)", "Texture Cache (SwanStation HW)",
            "Decodifica cada pagina de textura de 4/8 bits con su paleta una sola vez en la GPU "
            "y la reutiliza: menos lecturas por pixel (nearest y bilineal). Experimental.",
            NULL, "video",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "enabled"
        },
        /* [2026-11-03] Resolucion interna de SwanStation HW: la VRAM se
         * dibuja a N veces su tamano (poligonos y texturas renderizadas mas
         * finas; las texturas del juego siguen siendo las suyas).  Restart:
         * los recursos de la GPU se crean al cargar el juego.  Xbox: hasta x2
         * (la EDRAM); PC: hasta x8 si la tarjeta lo admite. */
        {
            "pcsxr360_hw_resolution_scale",
            "Internal Resolution (SwanStation HW only, restart core to apply)",
            "Internal Resolution (SwanStation HW, restart to apply)",
            "Escala de la resolucion de render de la GPU, solo con el renderizador SwanStation HW. "
            "1x = nativa (como la PSX). 2x = el doble en cada eje (la imagen sale el doble de grande "
            "y mas definida). En Xbox el maximo es 2x.",
            NULL, "video",
#if defined(_XBOX)
            { { "1x", "1x (native)" }, { "2x", NULL }, { NULL, NULL } },
#else
            { { "1x", "1x (native)" }, { "2x", NULL }, { "3x", NULL }, { "4x", NULL }, { "5x", NULL },
              { "6x", NULL }, { "8x", NULL }, { NULL, NULL } },
#endif
            "1x"
        },
        /* [PGXP] Geometria con decimales y texturas con perspectiva (solo
         * SwanStation HW).  Restart: el dynarec decide al recompilar si las
         * cargas/escrituras pasan por el gancho de PGXP. */
        {
            "pcsxr360_pgxp",
            "PGXP (SwanStation HW only, restart core to apply)", "PGXP (SwanStation HW, restart to apply)",
            "Geometria con decimales: sin temblor de vertices ni huecos entre poligonos. "
            "Solo con el renderizador SwanStation HW. Lite = lo que sale de la GTE, mas una "
            "cache de vertices por posicion (sin perspectiva en las copias), casi sin coste. "
            "Full = sigue tambien las copias por la CPU, como upstream: perspectiva completa.",
            NULL, "video",
            { { "disabled", NULL }, { "lite", "Lite (GTE only, fast)" }, { "enabled", "Full (memory tracking)" },
              { NULL, NULL } },
            "disabled"
        },
        {
            "pcsxr360_pgxp_culling",
            "PGXP Culling", "PGXP Culling",
            "Descarte de caras (NCLIP) con decimales: menos poligonos que desaparecen de canto.",
            NULL, "video",
            { { "enabled", NULL }, { "disabled", NULL }, { NULL, NULL } },
            "enabled"
        },
        {
            "pcsxr360_pgxp_texture_correction",
            "PGXP Texture Correction", "PGXP Texture Correction",
            "Texturas con perspectiva correcta (sin el 'baile' de las texturas de la PSX).",
            NULL, "video",
            { { "enabled", NULL }, { "disabled", NULL }, { NULL, NULL } },
            "enabled"
        },
        {
            "pcsxr360_widescreen",
            "Widescreen hack 16:9 GTE FOV (restart core to apply)", "Widescreen 16:9 GTE FOV (restart to apply)",
            NULL, NULL, "video",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "disabled"
        },

        /* ---------- Performance ---------- */
        {
            "pcsxr360_cpu_core",
            "CPU core (restart to apply)", "CPU Core (restart to apply)",
            "Dynarec = recompilador PPC (rapido). Interpreter = interprete MIPS "
            "(muy lento, solo diagnostico: aisla si un fallo viene del dynarec).",
            NULL, "performance",
            { { "dynarec", "Dynarec (PPC)" }, { "interpreter", "Interpreter (slow)" }, { NULL, NULL } },
            "dynarec"
        },
		{
            "pcsxr360_icache_dynarec",
            "I-cache in Dynarec (restart to apply)",
            "I-Cache in Dynarec (restart to apply)",
            "Hace que el COMPILADOR del dynarec lea las instrucciones por la "
            "I-cache. Es lo que permite que Formula One 99 vaya a velocidad "
            "completa en vez de con el interprete. RIESGO: un juego que escriba "
            "codigo y salte SIN hacer flush de la cache recompilaria el codigo "
            "VIEJO; el log saca [ICDIV] n=... con las veces que cache y RAM "
            "difieren de verdad, y n=0 significa que el cambio es inerte para "
            "ese juego. Requiere CPU core = Dynarec.",
            NULL, "performance",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "disabled"
        },
        {
            "pcsxr360_icache",
            "I-Cache in Interpreter (restart to apply)", "I-Cache in Interpreter (restart to apply)",
            "Emula la I-cache del R3000A (4 KB, 256 lineas de 16 bytes). "
            "Imprescindible en Formula One 99 / 2001 / Arcade: copian un stub de "
            "16 bytes a una linea de cache libre, lo llaman para cachearlo, "
            "descomprimen 1,63 MB encima de su copia en RAM y lo vuelven a "
            "llamar. Solo tiene efecto con el CPU core = Interpreter.",
            NULL, "performance",
            { { "enabled", NULL }, { "disabled", NULL }, { NULL, NULL } },
            "disabled"
        },
        {
            "pcsxr360_threading",
            "GPU Thread (restart core to apply)", "GPU Thread (restart to apply)",
            NULL, NULL, "performance",
            { { "enabled", NULL }, { "disabled", NULL }, { NULL, NULL } },
            "enabled"
        },
        {
            "pcsxr360_gpu_busy",
            "GPU busy flag model", "GPU Busy Flag Model",
            "De donde sale el bit \"GPU ocupada\" de GPUSTAT, que es lo que "
            "sondea el DrawSync() de los juegos en un bucle cerrado. "
            "Ring = ocupada mientras el hilo GPU tenga trabajo: exacto, pero "
            "hace que la CPU emulada gaste su presupuesto de ciclos del frame "
            "esperando al HOST, y entonces el juego se mueve a medio gas "
            "aunque el contador siga marcando 60 fps. "
            "Bounded = acotada a 512 ciclos emulados (lo que hace upstream "
            "pcsx_rearmed con gpuIdleAfter). "
            "Never = nunca ocupada (como el gpulib pelado). Mira la linea "
            "[GPU-BUSY] del log: es el % del frame perdido esperando. Medido "
            "en Guilty Gear: ring = 16-63 %, bounded = 0 %, never = 0 %.",
            NULL, "performance",
            {
                { "bounded", "Bounded (Recommended)" },
                { "ring",    "Accurate (Host Sync - Slow)" },
                { "never",   "Never busy (Max Speed)" },
                { NULL, NULL }
            },
            "bounded"
        },
        {
            "pcsxr360_cycle_multiplier",
            "PSX CPU cycles per instruction (restart to apply)",
            "CPU Cycles/Instruction (restart to apply)",
            "Reloj de la CPU PSX como porcentaje.  Es la MISMA palanca que el "
            "pcsx_rearmed_psxclock (alli el valor es el % directo; aqui se "
            "guarda su inverso, 10000/%, por compatibilidad con .opt viejos, "
            "pero la etiqueta muestra el %).  BAJARLO ralentiza la logica del "
            "juego: util para los que van demasiado rapidos (Broken Sword se "
            "arregla a ~30%).  SUBIRLO al 100% da mas instrucciones por frame "
            "(overclock; arriesga timing/audio).  57% es el auto de upstream "
            "y el default aqui.  El VBlank llega cada 565045 ciclos SIEMPRE, "
            "asi que el % fija cuantas instrucciones caben por frame: 57% -> "
            "323K, 30% -> ~170K, 100% -> 565K.",
            NULL, "performance",
            {
                { "400", "25% clock (muy lento)" },
                { "333", "30% clock (lento -- juegos demasiado rapidos)" },
                { "300", "33% clock" },
                { "250", "40% clock" },
                { "200", "50% clock (underclock)" },
                { "175", "57% clock (normal / auto)" },
                { "150", "67% clock" },
                { "125", "80% clock" },
                { "100", "100% clock (overclock, mas rapido)" },
                { NULL, NULL }
            },
            "175"
        },
        {
            "pcsxr360_auto_frameskip",
            "Auto frameskip (skip render on overload)", "Auto Frameskip (on overload)",
            NULL, NULL, "performance",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "disabled"
        },

        /* ---------- System ---------- */
        /* CD-ROM async prefetch: worker thread (HW4) que lee sectores por
         * delante en RAM. ON usa Strategy B (handles propios, sin read_lock)
         * para CHD/BIN de un fichero. DEFAULT ON: en la practica el buffer
         * stdio de 64KB (cdriso.c) ya oculta la latencia del USB leyendo ~28
         * sectores por operacion, asi que las lecturas SINCRONAS llegan de
         * sobra (NFS3 verificado) y el hilo de prefetch no aporta diferencia
         * perceptible. Se deja como opcion para almacenamiento con latencia
         * alta que el buffer no cubra. */
        {
            "pcsxr360_cdrom_prefetch",
            "CD-ROM async prefetch (worker HW4)", "CD-ROM async prefetch (HW4 worker)",
            NULL, NULL, "system",
            { { "enabled", NULL }, { "disabled", NULL }, { NULL, NULL } },
            "enabled"
        },
        {
            "pcsxr360_slow_boot",
            "Slow Boot (show BIOS intro)", "Slow Boot (BIOS intro)",
            NULL, NULL, "system",
            { { "enabled", NULL }, { "disabled", NULL }, { NULL, NULL } },
            "enabled"
        },
		{
            "pcsxr360_bios",
            "PSX bios", "PSX bios",
            NULL, NULL, "system",
			{ { "scph5501.bin", "SCPH-5501 USA (v3.0) (Default)" }, 
			  { OPENBIOS,  "OPENBIOS (embedded)" }, 
			  { "scph1001.bin", "SCPH-1001 USA (v2.2)" }, 
			  { "scph7001.bin", "SCPH-7001 USA (v4.1)" }, 
			  { "scph101.bin" , "SCPH-101 USA (v4.5)" },
			  { "scph1000.bin", "SCPH-1000 JPN (v1.0)" }, 
			  { "scph3000.bin", "SCPH-3000 JPN (v1.1)" }, 
			  { "scph5500.bin", "SCPH-5500 JPN (v3.0) (Recommended)" }, 
			  { "scph7000.bin", "SCPH-7000 JPN (v4.0)" }, 
			  { "scph1002.bin", "SCPH-1002 EUR (v2.0)" }, 
			  { "scph5502.bin", "SCPH-5502 EUR (v3.0) (Recommended)" }, 
			  { "scph102.bin",  "SCPH-102 EUR (v4.5)" }, 
			  { NULL, NULL }},			  
            "scph5501.bin"
        },
        {
            "pcsxr360_region",
            "Region / video timing (restart to apply)", "Region (restart to apply)",
            "Auto = por el serial del disco (PAL a 50 Hz, NTSC a 60 Hz). Force "
            "NTSC hace que un juego PAL corra a temporizado 60 Hz: la mayoria de "
            "juegos PAL eran ports NTSC ralentizados, asi que esto es su "
            "velocidad original, pero acelera el juego (y el tono del audio) un "
            "20%. Force PAL hace lo inverso. El audio queda sincronizado; los "
            "bordes de imagen de un PAL nativo pueden permanecer. Fijable por "
            "juego en el .opt.",
            NULL, "system",
            { { "auto", NULL }, { "ntsc", "Force NTSC (60Hz)" }, { "pal", "Force PAL (50Hz)" }, { NULL, NULL } },
            "auto"
        },

        {
            "pcsxr360_game_db",
            "Per-game fixes database", "Per-Game Fixes Database",
            "Tabla interna de serial de disco -> ajustes, para que un juego que "
            "necesita una opcion concreta arranque bien sin tener que saberlo. "
            "El caso claro es Formula One 99: sin la I-cache del R3000A no "
            "arranca, asi que sin esta tabla una instalacion limpia es un "
            "crash. TU ELECCION MANDA: la tabla solo actua sobre opciones que "
            "sigan en su valor por defecto, o sea que lo que pongas en el .opt "
            "por juego nunca se pisa. Apagarla la desactiva entera; util para "
            "comprobar si un arreglo de la tabla es el que te esta molestando. "
            "El log saca [GAME-DB] con el serial detectado y con lo que aplica "
            "o respeta.",
            NULL, "system",
            { { "enabled", NULL }, { "disabled", NULL }, { NULL, NULL } },
            "enabled"
        },

        /* ---------- Game Fixes (PEOPS) ---------- */
        {
            "pcsxr360_fix_parasite_eve2",
            "PEOPS Game Fix: Parasite Eve 2 (counter)", "Parasite Eve 2 (counter)",
            NULL, NULL, "gamefixes",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "disabled"
        },
        {
            "pcsxr360_fix_dark_forces",
            "PEOPS Game Fix: Dark Forces / Duke Nukem (GPU)", "Dark Forces / Duke Nukem (GPU)",
            NULL, NULL, "gamefixes",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "disabled"
        },
        {
            "pcsxr360_fix_front_mission3",
            "PEOPS Game Fix: Front Mission 3 (CPU)", "Front Mission 3 (CPU)",
            NULL, NULL, "gamefixes",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "disabled"
        },
        {
            "pcsxr360_fix_ignore_brightness",
            "PEOPS GPU Fix: Ignore black brightness", "Ignore black brightness (GPU)",
            NULL, NULL, "gamefixes",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "disabled"
        },
        {
            "pcsxr360_fix_lazy_update",
            "PEOPS GPU Fix: Lazy screen update", "Lazy screen update (GPU)",
            NULL, NULL, "gamefixes",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "disabled"
        },
        {
            "pcsxr360_fix_quads_to_tris",
            "PEOPS GPU Fix: Draw quads with triangles", "Draw quads with triangles (GPU)",
            NULL, NULL, "gamefixes",
            { { "disabled", NULL }, { "enabled", NULL }, { NULL, NULL } },
            "disabled"
        },

        /* ---------- Input ---------- */
        {
            "pcsxr360_analog_saturation",
            "Analog stick saturation (%)",
            "Analog stick saturation (%)",
            "Zona plana en el tope del stick: cualquier deflexion por encima de "
            "(100 - pct)% se manda como el valor maximo del PSX (0x00/0xFF) en "
            "vez de escalarla. Hace falta porque el mapeo lineal solo da 0xFF a "
            "partir del 99,2% del recorrido, asi que un stick que no clava el "
            "rail -- o que oscila justo en el -- entra y sale del tope y un "
            "juego que mire 'stick a fondo' alterna entre andar y correr. "
            "MEDIDO: Ape Escape necesita 20% en el pad de Xbox 360, tambien en "
            "diagonal, lo que situa el alcance diagonal del stick entre el 80 y "
            "el 95% por eje (la compuerta del pad NO es circular; si lo fuera "
            "serian 71% y ningun umbral sensato llegaria). Precio de subirlo: se "
            "pierde resolucion en el ultimo tramo, y eso se nota al volante en "
            "los juegos de coches -- de ahi que el default sea conservador y "
            "Ape Escape lleve su 20% en su .opt. Con 0, comportamiento exacto "
            "de antes.",
            NULL, "input",
            {
                { "0",  "0% (off)" }, { "2",  "2%" },  { "5",  "5%" },
                { "8",  "8%" },       { "10", "10%" }, { "15", "15%" },
                { "20", "20%" },      { NULL, NULL }
            },
            "5"
        },


        /* ---------- Input: calibracion del GunCon ----------
         *
         * Las cuatro NO son adorno: la conversion de posicion normalizada a
         * posicion de BARRIDO (plugins.c, case PSE_PAD_TYPE_GUNCON) depende del
         * temporizado real de video, y sin estas no hay forma de corregir un
         * desvio.  Rangos y pasos IDENTICOS a upstream a proposito, para que un
         * valor de calibracion encontrado para pcsx_rearmed valga aqui tal cual.
         *
         * Como distinguirlas al calibrar: dispara al centro y a las cuatro
         * esquinas.  Desvio CONSTANTE en todas -> adjustx/adjusty.  Desvio que
         * CRECE hacia los bordes -> ratiox/ratioy. */
        {
            "pcsxr360_gunconadjustx",
            "Guncon: X axis offset", "Guncon: X offset",
            "Desplaza el apuntado horizontal del GunCon. Cada unidad es "
            "aproximadamente un 1% del ancho de pantalla. Para un desvio "
            "constante hacia un lado.",
            NULL, "input",
            {
                { "-40", NULL }, { "-39", NULL }, { "-38", NULL }, { "-37", NULL }, { "-36", NULL }, { "-35", NULL },
                { "-34", NULL }, { "-33", NULL }, { "-32", NULL }, { "-31", NULL }, { "-30", NULL }, { "-29", NULL },
                { "-28", NULL }, { "-27", NULL }, { "-26", NULL }, { "-25", NULL }, { "-24", NULL }, { "-23", NULL },
                { "-22", NULL }, { "-21", NULL }, { "-20", NULL }, { "-19", NULL }, { "-18", NULL }, { "-17", NULL },
                { "-16", NULL }, { "-15", NULL }, { "-14", NULL }, { "-13", NULL }, { "-12", NULL }, { "-11", NULL },
                { "-10", NULL }, { "-9", NULL }, { "-8", NULL }, { "-7", NULL }, { "-6", NULL }, { "-5", NULL },
                { "-4", NULL }, { "-3", NULL }, { "-2", NULL }, { "-1", NULL }, { "0", NULL }, { "1", NULL },
                { "2", NULL }, { "3", NULL }, { "4", NULL }, { "5", NULL }, { "6", NULL }, { "7", NULL },
                { "8", NULL }, { "9", NULL }, { "10", NULL }, { "11", NULL }, { "12", NULL }, { "13", NULL },
                { "14", NULL }, { "15", NULL }, { "16", NULL }, { "17", NULL }, { "18", NULL }, { "19", NULL },
                { "20", NULL }, { "21", NULL }, { "22", NULL }, { "23", NULL }, { "24", NULL }, { "25", NULL },
                { "26", NULL }, { "27", NULL }, { "28", NULL }, { "29", NULL }, { "30", NULL }, { "31", NULL },
                { "32", NULL }, { "33", NULL }, { "34", NULL }, { "35", NULL }, { "36", NULL }, { "37", NULL },
                { "38", NULL }, { "39", NULL }, { "40", NULL }, { NULL, NULL }
            },
            "0"
        },
        {
            "pcsxr360_gunconadjusty",
            "Guncon: Y axis offset", "Guncon: Y offset",
            "Desplaza el apuntado vertical del GunCon. Cada unidad es "
            "aproximadamente un 1% del alto de pantalla. Para un desvio "
            "constante hacia arriba o abajo.",
            NULL, "input",
            {
                { "-40", NULL }, { "-39", NULL }, { "-38", NULL }, { "-37", NULL }, { "-36", NULL }, { "-35", NULL },
                { "-34", NULL }, { "-33", NULL }, { "-32", NULL }, { "-31", NULL }, { "-30", NULL }, { "-29", NULL },
                { "-28", NULL }, { "-27", NULL }, { "-26", NULL }, { "-25", NULL }, { "-24", NULL }, { "-23", NULL },
                { "-22", NULL }, { "-21", NULL }, { "-20", NULL }, { "-19", NULL }, { "-18", NULL }, { "-17", NULL },
                { "-16", NULL }, { "-15", NULL }, { "-14", NULL }, { "-13", NULL }, { "-12", NULL }, { "-11", NULL },
                { "-10", NULL }, { "-9", NULL }, { "-8", NULL }, { "-7", NULL }, { "-6", NULL }, { "-5", NULL },
                { "-4", NULL }, { "-3", NULL }, { "-2", NULL }, { "-1", NULL }, { "0", NULL }, { "1", NULL },
                { "2", NULL }, { "3", NULL }, { "4", NULL }, { "5", NULL }, { "6", NULL }, { "7", NULL },
                { "8", NULL }, { "9", NULL }, { "10", NULL }, { "11", NULL }, { "12", NULL }, { "13", NULL },
                { "14", NULL }, { "15", NULL }, { "16", NULL }, { "17", NULL }, { "18", NULL }, { "19", NULL },
                { "20", NULL }, { "21", NULL }, { "22", NULL }, { "23", NULL }, { "24", NULL }, { "25", NULL },
                { "26", NULL }, { "27", NULL }, { "28", NULL }, { "29", NULL }, { "30", NULL }, { "31", NULL },
                { "32", NULL }, { "33", NULL }, { "34", NULL }, { "35", NULL }, { "36", NULL }, { "37", NULL },
                { "38", NULL }, { "39", NULL }, { "40", NULL }, { NULL, NULL }
            },
            "0"
        },
        {
            "pcsxr360_gunconadjustratiox",
            "Guncon: X axis response", "Guncon: X response",
            "Escala el recorrido horizontal del GunCon. Subirlo hace que el "
            "punto de disparo se aleje mas del centro. Para cuando el desvio "
            "crece hacia los bordes izquierdo y derecho.",
            NULL, "input",
            {
                { "0.75", NULL }, { "0.76", NULL }, { "0.77", NULL }, { "0.78", NULL }, { "0.79", NULL }, { "0.80", NULL },
                { "0.81", NULL }, { "0.82", NULL }, { "0.83", NULL }, { "0.84", NULL }, { "0.85", NULL }, { "0.86", NULL },
                { "0.87", NULL }, { "0.88", NULL }, { "0.89", NULL }, { "0.90", NULL }, { "0.91", NULL }, { "0.92", NULL },
                { "0.93", NULL }, { "0.94", NULL }, { "0.95", NULL }, { "0.96", NULL }, { "0.97", NULL }, { "0.98", NULL },
                { "0.99", NULL }, { "1.00", NULL }, { "1.01", NULL }, { "1.02", NULL }, { "1.03", NULL }, { "1.04", NULL },
                { "1.05", NULL }, { "1.06", NULL }, { "1.07", NULL }, { "1.08", NULL }, { "1.09", NULL }, { "1.10", NULL },
                { "1.11", NULL }, { "1.12", NULL }, { "1.13", NULL }, { "1.14", NULL }, { "1.15", NULL }, { "1.16", NULL },
                { "1.17", NULL }, { "1.18", NULL }, { "1.19", NULL }, { "1.20", NULL }, { "1.21", NULL }, { "1.22", NULL },
                { "1.23", NULL }, { "1.24", NULL }, { "1.25", NULL }, { NULL, NULL }
            },
            "1.00"
        },
        {
            "pcsxr360_gunconadjustratioy",
            "Guncon: Y axis response", "Guncon: Y response",
            "Escala el recorrido vertical del GunCon. Subirlo hace que el punto "
            "de disparo se aleje mas del centro. Para cuando el desvio crece "
            "hacia los bordes superior e inferior.",
            NULL, "input",
            {
                { "0.75", NULL }, { "0.76", NULL }, { "0.77", NULL }, { "0.78", NULL }, { "0.79", NULL }, { "0.80", NULL },
                { "0.81", NULL }, { "0.82", NULL }, { "0.83", NULL }, { "0.84", NULL }, { "0.85", NULL }, { "0.86", NULL },
                { "0.87", NULL }, { "0.88", NULL }, { "0.89", NULL }, { "0.90", NULL }, { "0.91", NULL }, { "0.92", NULL },
                { "0.93", NULL }, { "0.94", NULL }, { "0.95", NULL }, { "0.96", NULL }, { "0.97", NULL }, { "0.98", NULL },
                { "0.99", NULL }, { "1.00", NULL }, { "1.01", NULL }, { "1.02", NULL }, { "1.03", NULL }, { "1.04", NULL },
                { "1.05", NULL }, { "1.06", NULL }, { "1.07", NULL }, { "1.08", NULL }, { "1.09", NULL }, { "1.10", NULL },
                { "1.11", NULL }, { "1.12", NULL }, { "1.13", NULL }, { "1.14", NULL }, { "1.15", NULL }, { "1.16", NULL },
                { "1.17", NULL }, { "1.18", NULL }, { "1.19", NULL }, { "1.20", NULL }, { "1.21", NULL }, { "1.22", NULL },
                { "1.23", NULL }, { "1.24", NULL }, { "1.25", NULL }, { NULL, NULL }
            },
            "1.00"
        },
        { NULL, NULL, NULL, NULL, NULL, NULL, {{ NULL, NULL }}, NULL }
    };

    static const struct retro_core_options_v2 options_v2 = { option_cats, option_defs };

    unsigned options_ver = 0;
    if (cb)
        cb(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &options_ver);
    if (options_ver >= 2)
        cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, (void*)&options_v2);

    /* Declare supported PSX controller types per port so the frontend can
     * expose a type-selector UI (matching pcsx-rearmed's approach). */
    {
        static const struct retro_controller_description pads_physical[] = {
            { "standard",  RETRO_DEVICE_JOYPAD          },
            { "dualshock", RETRO_DEVICE_PSE_DUALSHOCK   },
            { "analog",    RETRO_DEVICE_PSE_ANALOG       },
            { "mouse",     RETRO_DEVICE_MOUSE           },
            { "guncon",    RETRO_DEVICE_PSE_GUNCON      },
            { "multitap",  RETRO_DEVICE_PSE_MULTITAP    },
            { NULL, 0 }
        };
        static const struct retro_controller_description pads_slave[] = {
            { "none",      RETRO_DEVICE_NONE            },
            { "standard",  RETRO_DEVICE_JOYPAD          },
            { "dualshock", RETRO_DEVICE_PSE_DUALSHOCK   },
            { "analog",    RETRO_DEVICE_PSE_ANALOG       },
            { NULL, 0 }
        };
        /* Salvia expone solo 4 slots (LR ports 0-3).  Los primeros 2 son
         * puertos fisicos (con opcion multitap); los ultimos 2 son slaves
         * (solo cuando el multitap esta activo, mapeados a LR 0-3). */
        /* OJO con los contadores: van a mano y tienen que cuadrar con el numero
         * de entradas del array, terminador aparte.  pads_physical son 6 desde
         * que se anadieron "mouse" y "guncon"; pads_slave siguen siendo 4. */
        static const struct retro_controller_info ports[] = {
            { pads_physical, 6 },
            { pads_physical, 6 },
            { pads_slave, 4 },
            { pads_slave, 4 },
            { NULL, 0 }
        };
        cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*)ports);
    }

	struct retro_input_descriptor desc[] =
    {
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "Cross" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "Circle" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "Triangle" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Square" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "L1" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L2" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3,    "L3" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "R1" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R2" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3,    "R3" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT,   "Select" },
       { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START,    "Start" },
       { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Left Analog X" },
       { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Left Analog Y" },
       { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Right Analog X" },
       { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Right Analog Y" },
    
    
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "Cross" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "Circle" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "Triangle" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Square" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "L1" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L2" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3,    "L3" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "R1" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R2" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3,    "R3" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT,   "Select" },
       { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START,    "Start" },
       { 1, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Left Analog X" },
       { 1, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Left Analog Y" },
       { 1, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Right Analog X" },
       { 1, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Right Analog Y" },
    
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "Cross" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "Circle" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "Triangle" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Square" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "L1" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L2" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3,    "L3" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "R1" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R2" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3,    "R3" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT,   "Select" },
       { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START,    "Start" },
       { 2, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Left Analog X" },
       { 2, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Left Analog Y" },
       { 2, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Right Analog X" },
       { 2, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Right Analog Y" },
    
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "Cross" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "Circle" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "Triangle" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Square" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "L1" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L2" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3,    "L3" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "R1" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R2" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3,    "R3" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT,   "Select" },
       { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START,    "Start" },
       { 3, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Left Analog X" },
       { 3, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Left Analog Y" },
       { 3, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Right Analog X" },
       { 3, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Right Analog Y" },
    
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "Cross" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "Circle" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "Triangle" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Square" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "L1" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L2" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3,    "L3" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "R1" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R2" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3,    "R3" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT,   "Select" },
       { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START,    "Start" },
       { 4, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Left Analog X" },
       { 4, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Left Analog Y" },
       { 4, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Right Analog X" },
       { 4, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Right Analog Y" },
    
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "Cross" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "Circle" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "Triangle" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Square" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "L1" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L2" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3,    "L3" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "R1" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R2" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3,    "R3" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT,   "Select" },
       { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START,    "Start" },
       { 5, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Left Analog X" },
       { 5, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Left Analog Y" },
       { 5, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Right Analog X" },
       { 5, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Right Analog Y" },
    
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "Cross" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "Circle" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "Triangle" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Square" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "L1" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L2" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3,    "L3" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "R1" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R2" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3,    "R3" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT,   "Select" },
       { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START,    "Start" },
       { 6, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Left Analog X" },
       { 6, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Left Analog Y" },
       { 6, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Right Analog X" },
       { 6, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Right Analog Y" },
    
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "Cross" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "Circle" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "Triangle" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Square" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "L1" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L2" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3,    "L3" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "R1" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R2" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3,    "R3" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT,   "Select" },
       { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START,    "Start" },
       { 7, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Left Analog X" },
       { 7, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Left Analog Y" },
       { 7, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Right Analog X" },
       { 7, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Right Analog Y" },
    
       { 0 },
    };
	cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, (void*)desc);

    /* Publish the disk-control interface so the frontend can call
     * set_initial_image() before retro_load_game (used for M3U resume). */
    disk_register_interface();

    /* Anunciar al frontend que aceptamos retro_load_game(NULL) para
     * arrancar la consola sin disco (shell de la BIOS PSX: gestor de
     * Memory Cards + reproductor CD audio).  Salvia ofrece esta
     * opcion via launchGame("@bios-only"). */
    {
        bool no_game = true;
        cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &no_game);
    }
}

void retro_set_video_refresh(retro_video_refresh_t cb)      { video_cb = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb)        { audio_cb = cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
void retro_set_input_poll(retro_input_poll_t cb)            { input_poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb)          { input_state_cb = cb; }

/* ======================================================================
 * PIXEL FORMAT
 * ====================================================================== */

static void check_pixel_format(void) {
    struct retro_variable var = { "pcsxr360_pixel_format", NULL };

    if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value) {
        if (strcmp(var.value, "RGB565") == 0) {
            current_pixel_format = RETRO_PIXEL_FORMAT_RGB565;
            g_useRGB565 = 1;
        } else {
            current_pixel_format = RETRO_PIXEL_FORMAT_XRGB8888;
            g_useRGB565 = 0;
        }
    }

    if (environ_cb)
        environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &current_pixel_format);
}

/* ======================================================================
 * GAME FIXES
 *
 * Per-game compatibility toggles surfaced as libretro core variables.
 * Each option maps onto one or more globals in xbox_soft / dfsound /
 * libpcsxcore. Safe to call repeatedly (init + hot-reload via
 * RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE).
 * ====================================================================== */

static bool read_bool_var(const char *key, bool defval) {
    struct retro_variable var = { key, NULL };
    if (!environ_cb || !environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) || !var.value)
        return defval;
    return strcmp(var.value, "enabled") == 0;
}

/* Porcentaje de saturacion del stick que la base de datos por juego ha
 * impuesto, o -1 si ninguno.  Hace falta guardarlo porque
 * check_analog_saturation() se vuelve a llamar en cada aviso de
 * variables-update del frontend, y si no, el primer cambio de CUALQUIER
 * opcion en el menu borraria el override. */
static signed char g_db_analog_pct = -1;

/* Ratio X del GunCon que la tabla por juego ha impuesto, o -1 si ninguno.
 * Mismo motivo que el de arriba: check_guncon_calibration() se relee en cada
 * variables-update y sin esto el override duraria hasta el primer cambio de
 * opcion en el menu. */
static signed char g_db_guncon_ratiox100 = -1;

/* 1 si la opcion `key` sigue valiendo su default declarado `dflt` (o si no se
 * puede leer).  Es la unica forma que tenemos de distinguir "el usuario no ha
 * tocado esto" de "el usuario ha elegido esto a proposito": libretro no ofrece
 * SET_VARIABLE ni una consulta de "modificado".  Consecuencia asumida: si
 * eliges A MANO justo el valor por defecto, la base de datos te lo pisa
 * igual; para eso esta el interruptor pcsxr360_game_db. */
static int option_is_default(const char *key, const char *dflt) {
    struct retro_variable var = { NULL, NULL };
    var.key = key;
    if (!environ_cb || !environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) || !var.value)
        return 1;
    return strcmp(var.value, dflt) == 0;
}

/* Modelo del bit "GPU ocupada" de GPUSTAT (ver gpu.c).  Hot-reload: se
 * relee en retro_run cuando el frontend avisa de cambio de variables, asi
 * que se puede alternar EN EL MENU con el juego corriendo y ver el efecto
 * en la velocidad al instante — que es justo lo que hace falta para saber
 * si la lentitud de un juego viene de esperar al hilo GPU del host. */
/* Saturacion del stick analogico.  Barata de releer, asi que se consulta en
 * cada variables_update igual que el modelo de GPU ocupada.  Por eso mismo
 * tiene que mirar aqui el override de la base de datos por juego: si no, el
 * primer cambio de cualquier otra opcion en el menu se lo llevaria por
 * delante. */
static void check_analog_saturation(void) {
    struct retro_variable var = { "pcsxr360_analog_saturation", NULL };
    int pct = 5;
    if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        pct = atoi(var.value);
    /* La tabla por juego solo manda mientras la opcion siga en su default. */
    if (g_db_analog_pct >= 0 && pct == 5)
        pct = (int)g_db_analog_pct;
    if (pct < 0)  pct = 0;
    if (pct > 40) pct = 40;      /* mas alla de esto el stick es un digital */
    g_analog_sat_thr = 32767 - (32767 * pct) / 100;
    if (g_analog_sat_thr < 1) g_analog_sat_thr = 1;
}


/* Calibracion del GunCon.  Los ratios llegan como "0.75".."1.25" y se guardan
 * x100: el atof se paga una vez al leer la opcion, no una vez por frame.
 *
 * El ratio X SI admite override por juego (guncon_db[]).  Se penso que no:
 * que la calibracion dependia solo del display y del gusto del usuario.  Lo
 * desmiente la medida -- Time Crisis (SLUS00405) necesita 0,96 mientras que
 * los demas juegos de GunCon van finos a 1,00, con el MISMO display.  El
 * origen es el ancho fijo w=378 de upstream en el case PSE_PAD_TYPE_GUNCON,
 * que para este juego se queda ~4% largo; su GP1 0x06 declara el rango
 * estandar (x0=0x260, span=2560, ver hx= en el volcado [DISP]), asi que no
 * hay nada que derivar de la geometria: es del juego. */
static void check_guncon_calibration(void) {
    struct retro_variable var = { NULL, NULL };

    if (!environ_cb) return;

    var.key = "pcsxr360_gunconadjustx"; var.value = NULL;
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        g_guncon_adj_x = atoi(var.value);

    var.key = "pcsxr360_gunconadjusty"; var.value = NULL;
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        g_guncon_adj_y = atoi(var.value);

    var.key = "pcsxr360_gunconadjustratiox"; var.value = NULL;
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        g_guncon_ratio_x100 = (int)(atof(var.value) * 100.0 + 0.5);

    var.key = "pcsxr360_gunconadjustratioy"; var.value = NULL;
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        g_guncon_ratio_y100 = (int)(atof(var.value) * 100.0 + 0.5);

    /* La tabla por juego solo manda mientras la opcion siga en su default; se
     * aplica ANTES de los clamps para que pase por ellos igual que el valor
     * del usuario. */
    if (g_db_guncon_ratiox100 > 0 && g_guncon_ratio_x100 == 100)
        g_guncon_ratio_x100 = (int)g_db_guncon_ratiox100;

    /* Acotado a los rangos declarados: una opcion editada a mano en el .opt no
     * puede meter un ratio de 0 (todo al centro) ni negativo (eje invertido). */
    if (g_guncon_adj_x < -40) g_guncon_adj_x = -40;
    if (g_guncon_adj_x >  40) g_guncon_adj_x =  40;
    if (g_guncon_adj_y < -40) g_guncon_adj_y = -40;
    if (g_guncon_adj_y >  40) g_guncon_adj_y =  40;
    if (g_guncon_ratio_x100 < 75)  g_guncon_ratio_x100 = 75;
    if (g_guncon_ratio_x100 > 125) g_guncon_ratio_x100 = 125;
    if (g_guncon_ratio_y100 < 75)  g_guncon_ratio_y100 = 75;
    if (g_guncon_ratio_y100 > 125) g_guncon_ratio_y100 = 125;
}

static void check_gpu_busy_model(void) {
    struct retro_variable var = { "pcsxr360_gpu_busy", NULL };
    int model = 1;   /* bounded: el default (ver gpu.c) */
    if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value) {
        if      (strcmp(var.value, "ring")  == 0) model = 0;
        else if (strcmp(var.value, "never") == 0) model = 2;
    }
    if (model != g_gpu_busy_model) {
        pcsxr_log(RETRO_LOG_INFO,
            "[PCSXR-LR] GPU busy model: %s\n",
            model == 0 ? "ring (host thread)" :
            model == 1 ? "bounded (512 emulated cycles)" : "never (always idle)");
        g_gpu_busy_model = model;
    }
}


static void check_game_fixes(void) {
    /* Parasite Eve 2 — root-counter timing fix (psxcounters.c). */
    Config.RCntFix = read_bool_var("pcsxr360_fix_parasite_eve2", false) ? 1 : 0;

    /* Front Mission 3 — MFC2 branch-delay quirk (psxinterpreter.c). */
    frontmission3fix = read_bool_var("pcsxr360_fix_front_mission3", false) ? 1 : 0;

    /* Soul Reaver — rewrite collapsed 0x2E QuadSemiTex primitives in flight
     * (libpcsxcore/gpu.c). The CPU/GTE emulation produces souls with all
     * four vertices identical (zero-area quad); this expands them to a
     * fixed-size sprite around the centre. */
    //collapsed_quad_fix = read_bool_var("pcsxr360_fix_collapsed_quads", false) ? 1 : 0;

    /* R3000A load-delay slot emulation in the PowerPC dynarec. Default
     * ENABLED — Soul Calibur (and a handful of other tight games) rely
     * on the 1-cycle load delay. Peephole keeps the cost negligible
     * (only loads with a true read-in-N+1 hazard pay the deferral).
     * Toggling at runtime invalidates the recompiler cache via
     * psxRec_setLoadDelay; CPU/PSX state is preserved. */
    //psxRec_setLoadDelay(read_bool_var("pcsxr360_load_delay", true) ? 1 : 0);

    /* Tomb Raider 2 / Crash Team Racing / SPU IRQ Wait options were
     * tied to the legacy PEOPS-thread SPU and are gone now: the new
     * cycle-driven SPU plugin (port from pcsx_rearmed) handles voice
     * silence, decoded-buffer IRQs and IRQ delivery correctly out of
     * the box.  See r3000a.h enum (PSXINT_SPU_IRQ / PSXINT_SPU_UPDATE)
     * and libpcsxcore/spu.c for the new IRQ delivery path. */

    /* BIOS Slow Boot — skips ra-shortcut in misc.c so intros play. */
    Config.SlowBoot = read_bool_var("pcsxr360_slow_boot", false) ? 1 : 0;

    /* PEOPS GPU fix bitmask (xbox_soft). Each bit gates a different
     * workaround in prim.c / gpu.c / soft.c. We OR-compose them and
     * gate the whole thing on iUseFixes (see xbox_soft/cfg.c:77). */
    uint32_t gpu_fixes = 0;
    darkforcesfix = read_bool_var("pcsxr360_fix_dark_forces", false) ? 1 : 0;
    if (darkforcesfix)                                                 gpu_fixes |= 0x100; /* Dark Forces / Duke Nukem: repeated flat-tex triangles */
    if (read_bool_var("pcsxr360_fix_ignore_brightness", false))        gpu_fixes |= 0x004; /* Ignore black brightness colour */
    if (read_bool_var("pcsxr360_fix_lazy_update", false))              gpu_fixes |= 0x040; /* Lazy screen update */
    if (read_bool_var("pcsxr360_fix_quads_to_tris", false))            gpu_fixes |= 0x200; /* Draw quads with triangles (geometry) */
    dwActFixes = gpu_fixes;
    iUseFixes  = gpu_fixes ? 1 : 0;

    /* Auto-frameskip: si el frame anterior se pasó del budget (con un
     * pequeño margen), saltar el render del siguiente.  Se toggle-a a
     * runtime — la lógica vive en retro_run.  Por defecto OFF para no
     * perturbar juegos que ya van fluidos. */
    g_auto_frameskip = read_bool_var("pcsxr360_auto_frameskip", false) ? 1 : 0;

    /* Dithering global (Unai / Peops / SwanStation): propagamos a cada
     * renderer su flag nativo. Los 3 lo consultan POR PRIMITIVA, asi que el
     * cambio es efectivo en el siguiente draw sin reiniciar.
     * Default = enabled (look PSX original). Si el usuario lo apaga, se
     * mejora fillrate y se evitan los cuelgues de Silent Hill en gpu_unai.
     *
     * Mapeo por plugin:
     *   - gpu_unai:  gpu_unai_config_ext.dithering en {0,1} - respeta el bit
     *                de GP1, OR-ado con force_dithering (lo dejamos a 0).
     *   - xbox_soft: iUseDither en {0,1,2} donde 0=off, 1=respeta GP1,
     *                2=force. Usamos {0,1} para mirror el comportamiento.
     *   - gpu_duck:  se hace via la variable global g_pcsxr_dithering que
     *                el sw_backend consulta antes de bifurcar al path con
     *                dither. */
    g_pcsxr_dithering = read_bool_var("pcsxr360_dithering", true) ? 1 : 0;
    gpu_unai_config_ext.dithering = g_pcsxr_dithering;
    iUseDither = g_pcsxr_dithering;

    /* CD-ROM async prefetch (worker thread en HW4, cdrom-async.c).
     * ON  -> cdra_set_buf_count(N): arranca el hilo lector. El worker es el
     *        UNICO que lee/descomprime la imagen (chd_img); el emu solo lee de
     *        buf_cache. En gameplay, un cache-miss RE-AGENDA la IRQ del CD
     *        (drive-busy, cdra_peek) en vez de descomprimir un hunk en el hilo
     *        de emulacion -> elimina los stalls de 15-340ms por seek (CHD).
     *        REQUERIDO para quitar esos stutters: dejar esta opcion en ON.
     * OFF -> cdra_set_buf_count(0): sin worker, lecturas SINCRONAS en el hilo
     *        de emulacion (descomprime el hunk ahi -> vuelven los stutters).
     * Toggle en caliente (check_variables arranca/para el worker). */
    cdra_set_buf_count(read_bool_var("pcsxr360_cdrom_prefetch", true) ? CD_PREFETCH_BUFS : 0);
    /* gpu_unai mantiene DOS structs de config: la externa (ext) que es la
     * que toca el frontend, y la interna `gpu_unai.config` que es la que
     * consulta `DitheringEnabled()` en el inner loop. Hay que llamar a
     * `unai_apply_config()` para propagar ext -> internal o el cambio no
     * surte efecto en caliente. Solo tiene sentido si Unai esta activo;
     * con otro renderer la llamada copia datos a una zona muerta. */
    if (unai_gpu_enabled)
        unai_apply_config();

    /* True Color (gpu_duck only): aloca/libera el shadow buffer paralelo
     * 24-bit segun la libretro option.  Tres modos:
     *   - "auto": ON si renderer=SwanStation Y pixel_format=XRGB8888.  Lo
     *     gating por pixel_format es porque RGB565 (output 16-bit) no puede
     *     mostrar 8-bit/canal, asi que el shadow no aporta nada.
     *   - "enabled": ON siempre (si duck no esta activo, el flag se setea
     *     pero el buffer no se aloca porque duck_true_color_set_active
     *     solo aloca cuando duck esta vivo).
     *   - "disabled": OFF.
     *
     * El flag g_pcsxr_true_color_active y el buffer g_psxVuw24 se gestionan
     * via duck_true_color_set_active() (en gpu_duck_driver.cpp).  Cuando el
     * usuario cambia la option en caliente: si pasa de OFF a ON y duck esta
     * activo, se aloca el shadow y se inicializa expandiendo psxVuw.  Si
     * pasa de ON a OFF, se libera el shadow. */
    {
        struct retro_variable var_tc = { "pcsxr360_true_color", NULL };
        const char* tc_mode = NULL;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_tc) && var_tc.value)
            tc_mode = var_tc.value;

        /* Renderizador elegido, leido DIRECTAMENTE de la core option (no de
         * duck_gpu_enabled): en el arranque check_game_fixes() corre ANTES de
         * check_gpu_renderer_initial_only() y el global todavia vale 0.
         * Leyendo la option funciona en todos los timing paths. */
        struct retro_variable var_renderer = { "pcsxr360_gpu_renderer", NULL };
        const char* renderer = NULL;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_renderer) && var_renderer.value)
            renderer = var_renderer.value;
        const int is_swanstation    = (renderer && strcmp(renderer, "SwanStation") == 0);
        const int is_swanstation_hw = (renderer && strcmp(renderer, "SwanStation HW") == 0);

        int want_tc = 0;
        if (tc_mode && strcmp(tc_mode, "enabled") == 0) {
            want_tc = 1;
        } else if (tc_mode && strcmp(tc_mode, "disabled") == 0) {
            want_tc = 0;
        } else {
            /* "auto" (or default): habilitar si SwanStation + XRGB8888. */
            struct retro_variable var_pf = { "pcsxr360_pixel_format", NULL };
            const char* pf = NULL;
            if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_pf) && var_pf.value)
                pf = var_pf.value;
            const int is_xrgb = (pf && strcmp(pf, "XRGB8888") == 0);
            want_tc = (is_swanstation && is_xrgb) ? 1 : 0;
        }

        /* [fase 3] SwanStation HW: true color en la GPU.  "auto" = activado:
         * su salida es siempre una textura de 32 bits, el formato de pixel no
         * pinta nada.  El buffer paralelo de 24 bits es del renderizador
         * software y con el HW no se usa: no se aloca. */
        g_duck_hw_true_color = (tc_mode && strcmp(tc_mode, "disabled") == 0) ? 0 : 1;
        if (is_swanstation_hw)
            want_tc = 0;
        duck_true_color_set_active(want_tc);
        pcsxr_log(RETRO_LOG_INFO,
            "[TrueColor] mode=%s -> active=%d hw=%d\n",
            tc_mode ? tc_mode : "(unset/auto)", want_tc, g_duck_hw_true_color);
    }

    /* [fase 3] Filtro de texturas de SwanStation HW (en caliente). */
    {
        struct retro_variable var_tf = { "pcsxr360_hw_texture_filter", NULL };
        int f = 0;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_tf) && var_tf.value) {
            if (strcmp(var_tf.value, "Bilinear") == 0)   f = 1;
            else if (strcmp(var_tf.value, "JINC2") == 0) f = 2;
            else if (strcmp(var_tf.value, "xBR") == 0)   f = 3;
        }
        g_duck_hw_texture_filter = f;
    }

    /* [2026-11-04] Cache de paginas de SwanStation HW (en caliente). */
    {
        struct retro_variable var_txc = { "pcsxr360_hw_texture_cache", NULL };
        g_duck_hw_texture_cache = (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_txc) &&
                                   var_txc.value && strcmp(var_txc.value, "enabled") == 0) ? 1 : 0;
    }

    /* [PGXP] Culling y correccion de texturas: en caliente.  El motor
     * (pcsxr360_pgxp) es init-only: check_pgxp_initial_only(). */
    {
        struct retro_variable var_pc = { "pcsxr360_pgxp_culling", NULL };
        struct retro_variable var_pt = { "pcsxr360_pgxp_texture_correction", NULL };
        g_pgxp_culling = 1;
        g_pgxp_texture_correction = 1;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_pc) && var_pc.value)
            g_pgxp_culling = (strcmp(var_pc.value, "disabled") == 0) ? 0 : 1;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_pt) && var_pt.value)
            g_pgxp_texture_correction = (strcmp(var_pt.value, "disabled") == 0) ? 0 : 1;
    }

    /* (GPU renderer selector intentionally NOT re-applied here — see
     * check_gpu_renderer_initial_only() and the comment on it. This
     * function is hot-reloaded on RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE,
     * but flipping duck_gpu_enabled mid-session without calling
     * duck_init/duck_shutdown leaves s_driver NULL while the dispatch
     * table points at duck handlers, leading to a crash on the very
     * next GP0 packet — exactly the symptom users hit by changing the
     * renderer "in caliente" through the libretro options menu. The
     * variable is sampled once at startup by the initial-only helper
     * below; subsequent changes take effect only after a core restart,
     * matching the option label "(restart core to apply)". */
}

/* Snapshot the GPU renderer choice ONCE at core init, before
 * SysInit / PEOPS_GPUinit creates the duck driver in xbox_soft/gpu.c.
 * Splitting this out of check_game_fixes() prevents the hot-swap crash
 * (s_driver NULL while duck_primTable is in use). */
static void check_gpu_renderer_initial_only(void) {
    /* Three-way switch: xbox_soft (PEOPS, default), gpu_duck (Swan
     * Station port), gpu_unai (PCSX-ReARMed port).  At most one of
     * the alternates is enabled per session; xbox_soft/gpu.c picks
     * its primFunc dispatch table accordingly. */
    duck_gpu_enabled = 0;
    unai_gpu_enabled = 0;
    duck_hw_enabled  = 0;

    struct retro_variable var = { "pcsxr360_gpu_renderer", NULL };
    if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value) {
        if      (strcmp(var.value, "SwanStation") == 0) duck_gpu_enabled = 1;
        else if (strcmp(var.value, "Unai") == 0) unai_gpu_enabled = 1;
        else if (strcmp(var.value, "SwanStation HW") == 0) {
            /* [2026-10-30] El mismo driver de SwanStation con el backend
             * Direct3D 9.  Si la plataforma no lo tiene o el frontend no da
             * device, se queda en SwanStation software: el juego arranca. */
            duck_gpu_enabled = 1;
            duck_hw_set_logger(duck_hw_log_adapter);
            if (duck_hw_available()) {
                void *dev = NULL;
                if (environ_cb(RETRO_ENVIRONMENT_SALVIA_GET_D3D_DEVICE, &dev) && dev) {
                    duck_hw_set_device(dev);
                    duck_hw_enabled = 1;
                    /* [2026-11-03] Escala de resolucion interna: antes de
                     * duck_init (el backend la lee al crear sus recursos). */
                    {
                        struct retro_variable var_rs = { "pcsxr360_hw_resolution_scale", NULL };
                        int s = 1;
                        if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_rs) && var_rs.value)
                            s = atoi(var_rs.value);   /* "2x" -> 2 */
                        if (s < 1) s = 1;
                        g_duck_hw_resolution_scale = s;
                        pcsxr_log(RETRO_LOG_INFO, "[DUCK-HW] escala pedida x%d\n", s);
                    }
                } else {
                    pcsxr_log(RETRO_LOG_WARN, "[DUCK-HW] el frontend no da device D3D9 (env %d): SwanStation software\n",
                              RETRO_ENVIRONMENT_SALVIA_GET_D3D_DEVICE);
                }
            } else {
                pcsxr_log(RETRO_LOG_WARN, "[DUCK-HW] no disponible en esta plataforma: SwanStation software\n");
            }
        }
    }

    if (unai_gpu_enabled) {
        /* Populate gpu_unai's frontend-facing config struct from the
         * libretro variables.  Mirrors PCSX-ReARMed's
         * gpu_unai_config_ext that gets read by renderer_init.
         * Nota: dithering NO se setea aqui - check_game_fixes() lo aplica
         * desde la libretro option pcsxr360_dithering en cada init/update. */
        gpu_unai_config_ext.lighting        = 1;
        gpu_unai_config_ext.fast_lighting   = 0;
        gpu_unai_config_ext.blending        = 1;
        gpu_unai_config_ext.force_dithering = 0;
        gpu_unai_config_ext.ilace_force     = 0;
        gpu_unai_config_ext.pixel_skip      = 0;
        gpu_unai_config_ext.old_renderer    = 0;
    }
}

/* [PGXP] Motor de PGXP, una vez por arranque: solo con SwanStation HW (el
 * renderizador software no usa las posiciones con decimales) y antes de
 * EmuInit (el dynarec mira g_pgxp_enabled al recompilar). */
static void check_pgxp_initial_only(void) {
    struct retro_variable var = { "pcsxr360_pgxp", NULL };
    int want = 0;
    if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        want = (strcmp(var.value, "enabled") == 0) ? 2 : ((strcmp(var.value, "lite") == 0) ? 1 : 0);
    g_pgxp_enabled = (want && duck_hw_enabled) ? 1 : 0;
    g_pgxp_memory = (want == 2 && g_pgxp_enabled) ? 1 : 0;
    if (PGXP_Init() != 0)
        pcsxr_log(RETRO_LOG_WARN, "[PGXP] sin memoria para la sombra de la RAM: PGXP apagado\n");
    if (!g_pgxp_enabled)
        g_pgxp_memory = 0;
    if (want && !duck_hw_enabled)
        pcsxr_log(RETRO_LOG_INFO, "[PGXP] pedido pero el renderizador no es SwanStation HW: apagado\n");
    pcsxr_log(RETRO_LOG_INFO, "[PGXP] activo=%d modo=%s (culling=%d texturas=%d cache=%d)\n", g_pgxp_enabled,
              g_pgxp_memory ? "full" : "lite", g_pgxp_culling, g_pgxp_texture_correction, g_pgxp_vertex_cache);
}

/* Snapshot the helper-threads choice ONCE at core init, before the
 * threads are spun up.  Sets the global g_pcsxr_threading_enabled
 * (declared in psxcommon.h) which is read by:
 *   - libpcsxcore/gpu.c  (gpuDmaThreadInit / gpuDmaThreadShutdown /
 *                          chain_enqueue)
 *   - plugins/dfsound/spu.c (SetupTimer)
 * Must run BEFORE gpuDmaThreadInit and SPU_open in emu_setup, otherwise
 * the threads boot with the previous boot's setting.  Toggling at
 * runtime would require tearing down and recreating the threads
 * mid-session — not worth the complexity for what is essentially a
 * diagnostic switch.  Hence "(restart core to apply)" in the label. */
static void check_threading_initial_only(void) {
    struct retro_variable var = { "pcsxr360_threading", NULL };
    if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        g_pcsxr_threading_enabled = (strcmp(var.value, "disabled") == 0) ? 0 : 1;
    else
        g_pcsxr_threading_enabled = 1;  /* default: threading on */

    /* Widescreen: init-only por el mismo motivo que threading — el aspect ratio
     * se reporta una vez en get_system_av_info y la compresion de la GTE debe
     * ir a juego con el, asi que togglearlo requiere reiniciar el core. */
    {
        struct retro_variable wv = { "pcsxr360_widescreen", NULL };
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &wv) && wv.value)
            g_pcsxr_widescreen = (strcmp(wv.value, "enabled") == 0) ? 1 : 0;
        else
            g_pcsxr_widescreen = 0;  /* default: off (4:3) */
    }
}

/* ======================================================================
 * USER NOTIFICATIONS
 *
 * Bridge for core code (libpcsxcore) to surface user-visible messages via
 * the libretro frontend. Used e.g. from LoadSBI() to warn about missing
 * libcrypt .sbi files. Safe to call before environ_cb is installed
 * (becomes a no-op in that case).
 * ====================================================================== */

extern "C" void pcsxr_lr_notify_user(const char *msg, unsigned frames) {
    if (!environ_cb || !msg) return;
    struct retro_message rmsg;
    rmsg.msg    = msg;
    rmsg.frames = frames ? frames : 600; /* ~10 s @ 60 fps */
    environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &rmsg);
}

/* ======================================================================
 * SYSTEM INFO
 * ====================================================================== */

unsigned retro_api_version(void) {
    return RETRO_API_VERSION;
}

void retro_get_system_info(struct retro_system_info *info) {
    memset(info, 0, sizeof(*info));
    info->library_name     = "PCSXR-360";
    info->library_version  = "2.2";
    info->valid_extensions = "bin|cue|img|mdf|pbp|cbn|iso|chd|m3u";
    info->need_fullpath    = true;
    info->block_extract    = false;
}

void retro_get_system_av_info(struct retro_system_av_info *info) {
    info->geometry.base_width   = 320;
    info->geometry.base_height  = 240;
    info->geometry.max_width    = 1024;
    info->geometry.max_height   = 512;
    info->geometry.aspect_ratio = g_pcsxr_widescreen ? (16.0f / 9.0f) : (4.0f / 3.0f);

    /* Frecuencia real de la PSX (~59,826 / ~49,761 Hz), la misma con la que
     * corren los contadores: ver psxGetFps en psxcounters.c. */
    info->timing.fps         = psxGetFps();
    info->timing.sample_rate = 44100.0;
}

/* Track which physical port (0 or 1) has a multitap, or -1 if none.
 * Set from retro_set_controller_port_device; read from plugins.c MTAP path. */
extern "C" int g_multitap_port = -1;

void retro_set_controller_port_device(unsigned port, unsigned device) {
    if (port >= 4) return;
    switch (device) {
        case RETRO_DEVICE_JOYPAD:
        case RETRO_DEVICE_PSE_STANDARD:
            in_type[port] = PSE_PAD_TYPE_STANDARD;   break;
        case RETRO_DEVICE_PSE_DUALSHOCK:
            in_type[port] = PSE_PAD_TYPE_ANALOGPAD;  break;
        case RETRO_DEVICE_PSE_ANALOG:
            in_type[port] = PSE_PAD_TYPE_ANALOGJOY;  break;
        /* Raton de PSX (SCPH-1030).  El case de _PADpoll ya existia en
         * libpcsxcore/plugins.c; lo unico que faltaba era que alguien
         * seleccionase el tipo y que se rellenasen moveX/moveY. */
        case RETRO_DEVICE_MOUSE:
            in_type[port] = PSE_PAD_TYPE_MOUSE;      break;
        /* GunCon SLPH-00034 de Namco.  Como subclase de LIGHTGUN, no de MOUSE:
         * el juego espera posicion ABSOLUTA de barrido, no deltas. */
        case RETRO_DEVICE_PSE_GUNCON:
            in_type[port] = PSE_PAD_TYPE_GUNCON;     break;
        case RETRO_DEVICE_PSE_MULTITAP:
            in_type[port] = PSE_PAD_TYPE_STANDARD; /* physical port type */
            if (port < 2) {
                g_multitap_port = (int)port;
                /* Mapea los 4 slaves a LR ports 0-3 (slots Salvia 1-4).
                 * El puerto fisico 2 no esta disponible en este modo
                 * (misma limitacion que snesx). */
                for (int i = 0; i < 4; i++)
                    in_type[i] = PSE_PAD_TYPE_ANALOGPAD;
            }
            return;
        default:
            in_type[port] = PSE_PAD_TYPE_STANDARD;   break;
    }
    /* If a physical port is changed to non-multitap, clear g_multitap_port */
    if (port < 2 && g_multitap_port == (int)port)
        g_multitap_port = -1;
}

/* Bridge for PSXInput.cpp (C++ code, XInput path) to query the per-port
 * controller type selected by the frontend via retro_set_controller_port_device. */
extern "C" int libretro_get_pad_type(int port) {
    return (port >= 0 && port < 4) ? in_type[port] : PSE_PAD_TYPE_STANDARD;
}

/* Deltas del raton para el puerto dado, en el byte con signo que espera el
 * protocolo.  Devuelve 0,0 para puertos que no sean raton. */
extern "C" void libretro_get_mouse_state(int port, signed char *dx, signed char *dy) {
    if (port < 0 || port >= 4) {
        *dx = 0; *dy = 0;
        return;
    }
    *dx = (signed char)libretro_mouse_dx[port];
    *dy = (signed char)libretro_mouse_dy[port];
}

/* Posicion del lightgun para el case PSE_PAD_TYPE_GUNCON de _PADpoll.  Fuera de
 * rango devuelve el centinela de "no apunta a la tele", no 0,0: un puerto
 * invalido no es apuntar a la esquina. */
extern "C" void libretro_get_gun_state(int port, int *absx, int *absy) {
    if (port < 0 || port >= 4) {
        *absx = PSXGUN_OFFSCREEN; *absy = PSXGUN_OFFSCREEN;
        return;
    }
    *absx = libretro_gun_absx[port];
    *absy = libretro_gun_absy[port];
}

/* ======================================================================
 * AUDIO CAPTURE - Direct passthrough to libretro audio_batch_cb
 *
 * SetupSound() / RemoveSound() son provistos por el plugin SPU
 * cycle-driven (port de pcsx_rearmed) via su out_driver en
 * plugins/dfsound/out.c.  El plugin invoca SoundFeedStreamData con
 * batches de muestras estereo PCM 16-bit a 44.1 kHz cada vez que
 * SPU_async se llama con flags=1 (psxcounters.c, ~12 veces/frame
 * NTSC, ~13 PAL).
 *
 * SoundFeedStreamData reenvia esos batches directamente al frontend.
 * El frontend (Salvia) tiene un AudioBuffer SPSC propio con
 * WriteBlocking que provee backpressure al CPU emulado y tolera
 * underrun rellenando con silencio.  No hace falta otro ring aqui. */

extern "C" void SoundFeedStreamData(unsigned char *pSound, long lBytes) {
    if (!audio_batch_cb || !pSound || lBytes <= 0)
        return;
    /* lBytes / 4 = numero de frames estereo (2 canales * 2 bytes/sample). */
    audio_batch_cb((const int16_t *)pSound, (size_t)(lBytes >> 2));
}

/* ======================================================================
 * INPUT ROUTING
 * ====================================================================== */

static const struct { int retro_id; int psx_bit; } button_map[] = {
    { RETRO_DEVICE_ID_JOYPAD_A,      14 }, /* Cross (abajo) */
    { RETRO_DEVICE_ID_JOYPAD_B,      13 }, /* Circle (derecha) */
    { RETRO_DEVICE_ID_JOYPAD_X,      15 }, /* Square (izquierda) */
    { RETRO_DEVICE_ID_JOYPAD_Y,      12 }, /* Triangle (arriba) */
    { RETRO_DEVICE_ID_JOYPAD_SELECT,  0 }, /* Select */
    { RETRO_DEVICE_ID_JOYPAD_START,   3 }, /* Start */
    { RETRO_DEVICE_ID_JOYPAD_UP,      4 }, /* D-Up */
    { RETRO_DEVICE_ID_JOYPAD_RIGHT,   5 }, /* D-Right */
    { RETRO_DEVICE_ID_JOYPAD_DOWN,    6 }, /* D-Down */
    { RETRO_DEVICE_ID_JOYPAD_LEFT,    7 }, /* D-Left */
    { RETRO_DEVICE_ID_JOYPAD_L,      10 }, /* L1 */
    { RETRO_DEVICE_ID_JOYPAD_R,      11 }, /* R1 */
    { RETRO_DEVICE_ID_JOYPAD_L2,      8 }, /* L2 */
    { RETRO_DEVICE_ID_JOYPAD_R2,      9 }, /* R2 */
    { RETRO_DEVICE_ID_JOYPAD_L3,      1 }, /* L3 */
    { RETRO_DEVICE_ID_JOYPAD_R3,      2 }, /* R3 */
};
#define BUTTON_MAP_SIZE (sizeof(button_map) / sizeof(button_map[0]))

/* Un eje de libretro [-32768..32767] al rango del PSX [0..255], centro 0x80.
 *
 * OJO con el mapeo lineal: NO usar (v/256)+128. La division entera trunca
 * hacia cero, asi que la mitad negativa (adelante / izquierda) queda sesgada
 * ~1 unidad hacia el centro y tope en 0x01 en vez del 0x00 real, mientras la
 * positiva si llega a 0xFF -> asimetria adelante/atras que Ape Escape (100%
 * analogico) delata. El desplazamiento +32768 y >>8 es lineal y simetrico:
 * -32768->0x00, 0->0x80, +32767->0xFF.
 *
 * Encima de eso, la ZONA DE SATURACION (g_analog_sat_thr): el mapeo lineal
 * solo entrega 0xFF a partir de +32512, o sea el 99,2% del recorrido. Un stick
 * que no llega al rail, o que oscila justo en el, entra y sale del tope y un
 * juego que mire "stick a fondo" alterna entre andar y correr. Con la opcion a
 * 5% cualquier |v| >= 95% se manda como rail.
 *
 * Sobre las DIAGONALES, porque razone mal la primera vez: supuse compuerta
 * circular (0,707 por eje a 45 grados = 71%, por debajo de cualquier umbral
 * sensato) y conclui que esto no las arreglaria y que haria falta un remapeo
 * circulo->cuadrado.  FALSO en este hardware: medido con Ape Escape, al 20% las
 * diagonales SI topan, o sea que el pad de Xbox 360 alcanza entre el 80 y el
 * 95% por eje en diagonal -- su compuerta es un cuadrado redondeado, no un
 * circulo.  No hace falta remapeo ninguno. */
static uint8_t analog_to_psx(int16_t v)
{
    /* |v| en int: -(int)(-32768) = +32768 sin desbordar, asi que el umbral es
     * simetrico de verdad y no hay caso especial para INT16_MIN. */
    const int a = (v < 0) ? -(int)v : (int)v;

    if (a >= g_analog_sat_thr)
        return (v < 0) ? 0x00u : 0xFFu;

    return (uint8_t)(((int)v + 32768) >> 8);
}

/* Un mapa con los 16 botones digitales del joypad: un solo int16 del frontend
 * si soporta RETRO_DEVICE_ID_JOYPAD_MASK, o boton a boton si no. */
static uint32_t read_joypad_mask(unsigned port) {
    uint32_t mask = 0;

    if (s_input_bitmasks) {
        /* El bit 15 (R3) llega en el signo del int16: se afeita a 16 bits. */
        return (uint32_t)(uint16_t)input_state_cb(
            (unsigned)port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_MASK);
    }

    for (unsigned i = 0; i < BUTTON_MAP_SIZE; i++) {
        if (input_state_cb((unsigned)port, RETRO_DEVICE_JOYPAD, 0,
                           button_map[i].retro_id))
            mask |= 1u << button_map[i].retro_id;
    }
    return mask;
}

static void poll_libretro_input(void) {
    if (!input_poll_cb || !input_state_cb)
        return;

    input_poll_cb();

    for (int port = 0; port < 4; port++) {
        uint16_t buttons = 0xFFFF;
        const uint32_t joypad = read_joypad_mask((unsigned)port);

        for (unsigned i = 0; i < BUTTON_MAP_SIZE; i++) {
            if (joypad & (1u << button_map[i].retro_id))
                buttons &= ~(1 << button_map[i].psx_bit);
        }

        /* Raton de PSX.  Se lee SOLO si el puerto esta configurado como raton:
         * asi no se paga una consulta de mas por puerto y por frame en el caso
         * normal, y ademas los botones no se mezclan con los del joypad.
         *
         * El PSX espera DELTAS con signo, no coordenadas, asi que lo que da
         * RETRO_DEVICE_MOUSE sirve tal cual: aqui no hay conversion.
         *
         * Los botones van en los bits 11 (izquierdo) y 10 (derecho), o sea en el
         * byte ALTO de buttonStatus -- que es el que _PADpoll copia a
         * mousepar[4].  Puestos en los bits 2 y 3 caen en el byte bajo
         * (mousepar[3]) y el juego no los ve: el cursor se mueve pero no hay
         * clics, que es exactamente el sintoma que dio Broken Sword.
         *
         * Logica invertida (0 = pulsado), igual que el pad; upstream hace lo
         * mismo por la via de `buttonStatus = ~in_keystate` (plugin.c:31). */
        if (in_type[port] == PSE_PAD_TYPE_MOUSE) {
            const int16_t mx = input_state_cb(port, RETRO_DEVICE_MOUSE, 0,
                                              RETRO_DEVICE_ID_MOUSE_X);
            const int16_t my = input_state_cb(port, RETRO_DEVICE_MOUSE, 0,
                                              RETRO_DEVICE_ID_MOUSE_Y);

            /* Acotado a -128..127: el protocolo manda un byte con signo por eje
             * y un movimiento rapido de raton entrega mucho mas que eso. */
            libretro_mouse_dx[port] = (int8_t)(mx < -128 ? -128 : (mx > 127 ? 127 : mx));
            libretro_mouse_dy[port] = (int8_t)(my < -128 ? -128 : (my > 127 ? 127 : my));

            buttons = 0xFFFF;
            if (input_state_cb(port, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_LEFT))
                buttons &= ~(1 << 11);
            if (input_state_cb(port, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_RIGHT))
                buttons &= ~(1 << 10);
        } else {
            libretro_mouse_dx[port] = 0;
            libretro_mouse_dy[port] = 0;
        }


        /* GunCon SLPH-00034.  Se lee SOLO si el puerto es GunCon, igual que el
         * raton: asi no se pagan 7 consultas por puerto y por frame en el caso
         * normal ni se mezclan botones.
         *
         * Normalizacion identica a upstream (frontend/libretro.c:3157): los
         * +-32767 de libretro pasan a los 0..1023 que espera la conversion a
         * posicion de barrido.  Con ratio 1.00 y offset 0 la cuenta se reduce a
         * gun/64 + 512, que es exactamente el centro en 512 y los extremos en
         * 0 y 1024.
         *
         * El ratio va x100 para no meter float en el poll; el error de
         * truncacion es de una unidad sobre ~40000 antes del /64, o sea que
         * desaparece en el resultado final de 10 bits.
         *
         * Los 3 botones del GunCon son Trigger, A y B, y el arma los presenta
         * al juego como Circulo, Start y Cruz -- no es una eleccion nuestra,
         * es lo que hace el hardware. */
        if (in_type[port] == PSE_PAD_TYPE_GUNCON) {
            const int gunx = input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0,
                                            RETRO_DEVICE_ID_LIGHTGUN_SCREEN_X);
            const int guny = input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0,
                                            RETRO_DEVICE_ID_LIGHTGUN_SCREEN_Y);
            const int trigger = input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0,
                                            RETRO_DEVICE_ID_LIGHTGUN_TRIGGER);
            const int reload  = input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0,
                                            RETRO_DEVICE_ID_LIGHTGUN_RELOAD);

#if PCSXR_DIAG_INSTRUMENTATION
            if (port == 0) { g_diag_gun_raw_x = gunx; g_diag_gun_raw_y = guny; }
#endif

            /* Recargar es apuntar fuera de la pantalla y disparar: por eso el
             * reload cuenta a la vez como "fuera" y como gatillo. */
            if (reload ||
                input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0,
                               RETRO_DEVICE_ID_LIGHTGUN_IS_OFFSCREEN)) {
                libretro_gun_absx[port] = PSXGUN_OFFSCREEN;
                libretro_gun_absy[port] = PSXGUN_OFFSCREEN;
            } else {
                libretro_gun_absx[port] =
                    ((gunx * g_guncon_ratio_x100) / 100 + g_guncon_adj_x * 655) / 64 + 512;
                libretro_gun_absy[port] =
                    ((guny * g_guncon_ratio_y100) / 100 + g_guncon_adj_y * 655) / 64 + 512;
            }

            buttons = 0xFFFF;
            if (trigger || reload)
                buttons &= ~(1 << 13);   /* Circulo */
            if (input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0,
                               RETRO_DEVICE_ID_LIGHTGUN_AUX_A))
                buttons &= ~(1 << 3);    /* Start */
            if (input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0,
                               RETRO_DEVICE_ID_LIGHTGUN_AUX_B))
                buttons &= ~(1 << 14);   /* Cruz */
        } else {
            libretro_gun_absx[port] = PSXGUN_OFFSCREEN;
            libretro_gun_absy[port] = PSXGUN_OFFSCREEN;
        }

        libretro_pad_state[port] = buttons;

        int16_t lx = input_state_cb(port, RETRO_DEVICE_ANALOG,
                                     RETRO_DEVICE_INDEX_ANALOG_LEFT,
                                     RETRO_DEVICE_ID_ANALOG_X);
        int16_t ly = input_state_cb(port, RETRO_DEVICE_ANALOG,
                                     RETRO_DEVICE_INDEX_ANALOG_LEFT,
                                     RETRO_DEVICE_ID_ANALOG_Y);
        int16_t rx = input_state_cb(port, RETRO_DEVICE_ANALOG,
                                     RETRO_DEVICE_INDEX_ANALOG_RIGHT,
                                     RETRO_DEVICE_ID_ANALOG_X);
        int16_t ry = input_state_cb(port, RETRO_DEVICE_ANALOG,
                                     RETRO_DEVICE_INDEX_ANALOG_RIGHT,
                                     RETRO_DEVICE_ID_ANALOG_Y);

        libretro_analog[port][0] = analog_to_psx(lx);
        libretro_analog[port][1] = analog_to_psx(ly);
        libretro_analog[port][2] = analog_to_psx(rx);
        libretro_analog[port][3] = analog_to_psx(ry);
    }
}

extern "C" void libretro_get_pad_state(int port, uint16_t *buttons,
                                        uint8_t *lx, uint8_t *ly,
                                        uint8_t *rx, uint8_t *ry) {
    if (port < 0 || port >= 4) {
        *buttons = 0xFFFF;
        *lx = *ly = *rx = *ry = 0x80;
        return;
    }
    *buttons = libretro_pad_state[port];
    *lx = libretro_analog[port][0];
    *ly = libretro_analog[port][1];
    *rx = libretro_analog[port][2];
    *ry = libretro_analog[port][3];
}

/* ======================================================================
 * DISPLAY SIZE (called from GPU plugin when resolution changes)
 * ====================================================================== */

extern "C" void libretro_update_display_size(int w, int h) {
    display_width  = w;
    display_height = h;
}

static retro_log_printf_t pcsxr_log_cb = NULL;

void pcsxr_log_set_cb(retro_log_printf_t log_cb)
{
   pcsxr_log_cb = log_cb;
}

static bool string_is_empty(const char *data)
{
   return !data || (*data == '\0');
}

void pcsxr_log(enum retro_log_level level, const char *format, ...)
{
   char msg[512];
   va_list ap;

   msg[0] = '\0';

   if (string_is_empty(format))
      return;

   va_start(ap, format);
   /* _vsnprintf en MSVC2010 (no hay vsnprintf C99); -1 al length para
    * dejar sitio al \0 final. */
   _vsnprintf(msg, sizeof(msg) - 1, format, ap);
   msg[sizeof(msg) - 1] = '\0';
   va_end(ap);

   if (pcsxr_log_cb) {
      pcsxr_log_cb(level, "[pcsxr] %s", msg);
   } else {
      /* Fallback cuando el frontend no expone log interface (o aun no
       * se obtuvo).  En Xbox 360 stdout/stderr no van a ningun sitio
       * visible — usamos OutputDebugStringA, que el debugger XDK captura
       * y se muestra en la consola de Visual Studio. */
      char prefixed[576];
      _snprintf(prefixed, sizeof(prefixed) - 1, "[PCSXR][%d] %s",
                (int)level, msg);
      prefixed[sizeof(prefixed) - 1] = '\0';
      OutputDebugStringA(prefixed);
   }
}

/* Lanzada por la red de seguridad del recompilador (cpuFatalInvalid en
 * pR3000A.c) cuando detecta que iba a saltar a una direccion invalida. Lanza
 * una excepcion estructurada que el __except de runGameLoop() (salvia.cpp)
 * captura para descargar el juego y volver al menu, en vez de que el host
 * salte a basura y cuelgue la consola. */
extern "C" void pcsxr_raise_fatal(void)
{
   RaiseException(0xE0000101u, EXCEPTION_NONCONTINUABLE, 0, NULL);
}

/* ======================================================================
 * EMULATOR SETUP
 *
 * Brings the PSX core up to a state where psxCpu->Execute() can be called
 * one-frame-at-a-time from retro_run.  Mirrors what EmuFiberProc used to
 * do in the standalone fiber model — no fibers, no thread spawning here.
 * ====================================================================== */

/* ======================================================================
 * BASE DE DATOS DE ARREGLOS POR JUEGO
 * ======================================================================
 *
 * Equivalente de src/libretro/libretro_game_settings.cpp de swanstation:
 * una tabla serial -> ajustes, para que un juego que necesita una opcion
 * concreta arranque bien SIN que el usuario tenga que saberlo.  El caso que
 * lo justifica es Formula One 99: sin la I-cache del R3000A no arranca --
 * revienta en el jump desalineado de 0x801F5ADC --, asi que una instalacion
 * limpia sin .opt es un crash.
 *
 * CLAVE = CdromId (libpcsxcore/misc.c).  Sale del nombre del EXE del disco
 * quedandose solo con los alfanumericos, o sea SIN GUION: "SLUS00870", no
 * "SLUS-00870" como en swanstation.  Y no siempre viene en mayusculas (el
 * propio autodetect PAL de misc.c compara 'e' y 'E'), de ahi que la
 * comparacion sea insensible a mayusculas.
 *
 * PRECEDENCIA: tu eleccion gana.  El override solo se aplica si la opcion
 * sigue en su valor por defecto; si la has cambiado -- normalmente en el .opt
 * por juego del frontend -- la tabla se aparta y lo dice en el log.
 *
 * PROCEDENCIA DE LOS DATOS.  El campo `verified` distingue las dos fuentes,
 * porque no valen lo mismo:
 *
 *   1 = comprobado en pcsxr-360.  Ahora mismo Formula One 99 (NTSC-U), cuyo
 *       serial salio de nuestro propio log, y el 20% de saturacion de stick
 *       de Ape Escape, que es una medida del usuario en el pad de Xbox 360.
 *
 *   0 = importado de la lista de swanstation, sin verificar aqui.  Es un buen
 *       indicio, no un hecho: su lista esta hecha para SU recompilador.  Cada
 *       una de estas entradas es una hipotesis que se confirma mirando
 *       [ICDIV] n=... en el log -- n=0 significa que la I-cache es inerte en
 *       ese juego y la entrada no hacia falta.
 *
 * Los seriales del grupo F1 y de Ape Escape vienen de la lista de swanstation
 * aunque el arreglo sea nuestro; si alguno esta mal, la entrada no hace nada
 * en silencio, asi que game_db_apply() loguea SIEMPRE el CdromId real,
 * tambien cuando no encuentra nada.  Con ese log se corrige la tabla.
 *
 * OJO con una diferencia de fondo: swanstation arregla la familia F1 con
 * ForceInterpreter, no con su I-cache.  Nosotros la arreglamos con la I-cache
 * en el dynarec, que da velocidad completa en vez de velocidad de interprete.
 * Por eso esos seriales estan aqui mapeados a la I-cache y no al interprete.
 *
 * NO importados a proposito, aunque swanstation los tenga junto a la familia
 * F1 en su lista de ForceInterpreter: "Formula One [Demo] (PAL)" SLED-00491
 * (es el F1 de Psygnosis del 96, otro motor) y "Jackie Chan's Stuntmaster"
 * SLUS-00684 / SCES-01444.  Necesitar el interprete no implica necesitar la
 * I-cache, y de esos dos no sabemos la causa.  Candidatos a probar.
 */

struct game_db_entry {
    const char   *serial;    /* 9 alfanumericos, SIN guion (formato CdromId) */
    signed char   icache;    /* -1 = no tocar; 1 = necesita la I-cache del R3000A */
    signed char   analog;    /* -1 = no tocar; 0..40 = % de saturacion del stick */
    unsigned char verified;  /* 1 = comprobado aqui; 0 = importado sin verificar */
    const char   *game;
};

static const struct game_db_entry game_db[] = {
    /* --- Necesitan la I-cache del R3000A para arrancar (nuestro arreglo) --- */
    { "SCED01979", 1, -1, 0, "Formula One '99 (PAL)" },
    { "SCES02222", 1, -1, 0, "Formula One '99 (PAL)" },
    { "SCES01979", 1, -1, 0, "Formula One '99 (PAL)" },
    { "SCPS10101", 1, -1, 0, "Formula One '99 (NTSC-J)" },
    { "SLUS00870", 1, -1, 1, "Formula One 99 (NTSC-U) -- serial de nuestro log" },
    { "SCES02777", 1, -1, 0, "Formula One 2000 (PAL)" },
    { "SCES02779", 1, -1, 0, "Formula One 2000 (I-S)" },
    { "SCES02778", 1, -1, 0, "Formula One 2000 (PAL)" },
    { "SLUS01134", 1, -1, 0, "Formula One 2000 (NTSC-U)" },
    { "SCES03404", 1, -1, 0, "Formula One 2001 (PAL)" },
    { "SCES03423", 1, -1, 0, "Formula One 2001 (PAL)" },
    { "SCES03424", 1, -1, 0, "Formula One 2001 (PAL)" },
    { "SCES03524", 1, -1, 0, "Formula One 2001 (PAL)" },
    { "SCES03886", 1, -1, 0, "Formula One Arcade (PAL)" },

    /* --- Lista ForceRecompilerICache de swanstation, importada tal cual --- */
	/*
    { "SLPM87395", 1, -1, 0, "Chrono Cross [Ultimate Hits] (NTSC-J)" },
    { "SLPM87396", 1, -1, 0, "Chrono Cross (Disc 2/2) [Ultimate Hits] (NTSC-J)" },
    { "SLPS02364", 1, -1, 0, "Chrono Cross (NTSC-J)" },
    { "SLPS02365", 1, -1, 0, "Chrono Cross (Disc 2/2) (NTSC-J)" },
    { "SLPS02777", 1, -1, 0, "Chrono Cross (Square Millennium Collection) (NTSC-J)" },
    { "SLPS02778", 1, -1, 0, "Chrono Cross (Disc 2/2) (Square Millennium Collection) (NTSC-J)" },
    { "SLPS91464", 1, -1, 0, "Chrono Cross [PSOne Books] (NTSC-J)" },
    { "SLPS91465", 1, -1, 0, "Chrono Cross (Disc 2/2) [PSOne Books] (NTSC-J)" },
    { "SLUS01041", 1, -1, 0, "Chrono Cross (NTSC-U)" },
    { "SLUS01080", 1, -1, 0, "Chrono Cross (Disc 2/2) (NTSC-U)" },
    { "SLED01401", 1, -1, 0, "International Superstar Soccer '98 Pro Demo (PAL-DE)" },
    { "SLED01513", 1, -1, 0, "International Superstar Soccer '98 Pro Demo (PAL)" },
    { "SLES01218", 1, -1, 0, "International Superstar Soccer '98 Pro (PAL)" },
    { "SLES01264", 1, -1, 0, "International Superstar Soccer '98 Pro (PAL)" },
    { "SCPS45294", 1, -1, 0, "International Superstar Soccer '98 Pro (NTSC-J)" },
    { "SLUS00674", 1, -1, 0, "International Superstar Soccer '98 Pro (NTSC-U)" },
    { "SLPM86086", 1, -1, 0, "World Soccer Jikkyou Winning Eleven 3 - World Cup France '98 (NTSC-J)" },
    { "SLPS00435", 1, -1, 0, "PS1 Megatudo 2096 (NTSC-J)" },
    { "SLUS00388", 1, -1, 0, "NBA Jam Extreme (NTSC-U)" },
    { "SLES00529", 1, -1, 0, "NBA Jam Extreme (PAL)" },
    { "SLPS00699", 1, -1, 0, "NBA Jam Extreme (NTSC-J)" },
    { "SCES02834", 1, -1, 0, "Crash Bash (PAL)" },
    { "SCUS94200", 1, -1, 0, "Battle Arena Toshinden (NTSC-U)" },
    { "SCES00002", 1, -1, 0, "Battle Arena Toshinden (PAL)" },
    { "SCUS94003", 1, -1, 0, "Battle Arena Toshinden (NTSC-U)" },
    { "SLPS00025", 1, -1, 0, "Battle Arena Toshinden (NTSC-J)" },
    { "SLES01987", 1, -1, 0, "The Next Tetris (PAL)" },
    { "SLPS01774", 1, -1, 0, "The Next Tetris (NTSC-J)" },
    { "SLPS02701", 1, -1, 0, "The Next Tetris [BPS The Choice] (NTSC-J)" },
    { "SLUS00862", 1, -1, 0, "The Next Tetris (NTSC-U)" },
    { "SLES03552", 1, -1, 0, "Breath of Fire IV (PAL)" },
    { "SLUS01324", 1, -1, 0, "Breath of Fire IV (NTSC-U)" },
    { "SLPS02728", 1, -1, 0, "Breath of Fire IV (NTSC-J)" },
    { "SLPM87159", 1, -1, 0, "Breath of Fire IV [PlayStation The Best] (NTSC-J)" },
    { "SCPS10059", 1, -1, 0, "Legaia Densetsu (NTSC-J)" },
    { "SCUS94254", 1, -1, 0, "Legend of Legaia (NTSC-U)" },
    { "SCES01752", 1, -1, 0, "Legend of Legaia (PAL)" },
    { "SCES01944", 1, -1, 0, "Legend of Legaia (PAL)" },
    { "SCES01947", 1, -1, 0, "Legend of Legaia (PAL)" },
    { "SCES01946", 1, -1, 0, "Legend of Legaia (PAL)" },
    { "SCES01945", 1, -1, 0, "Legend of Legaia (PAL)" },
    { "SLES01265", 1, -1, 0, "World Cup '98 (PAL)" },
    { "SLUS00644", 1, -1, 0, "World Cup '98 (NTSC-U)" },
    { "SLPS00267", 1, -1, 0, "Deadheat Road (NTSC-J)" },
    { "SLUS00292", 1, -1, 0, "Suikoden (NTSC-U)" },
    { "SCUS94577", 1, -1, 0, "NHL Faceoff 2001 (NTSC-U)" },
    { "SCUS94578", 1, -1, 0, "NHL Faceoff 2001 Demo (NTSC-U)" },
    { "SLPS00712", 1, -1, 0, "Tenga Seiha (NTSC-J)" },
    { "SLES03449", 1, -1, 0, "Roland Garros 2001 (PAL)" },
    { "SLUS00707", 1, -1, 0, "Silent Hill (NTSC-U)" },
    { "SLPM86192", 1, -1, 0, "Silent Hill (NTSC-J)" },
    { "SLES01514", 1, -1, 0, "Silent Hill (PAL)" },
    { "SLUS00875", 1, -1, 0, "Spiderman (NTSC-U)" },
    { "SLPM86739", 1, -1, 0, "Spiderman (NTSC-J)" },
    { "SLES02886", 1, -1, 0, "Spiderman (PAL)" },
    { "SLES02887", 1, -1, 0, "Spiderman (PAL)" },
    { "SLES02888", 1, -1, 0, "Spiderman (PAL)" },
    { "SLES02889", 1, -1, 0, "Spiderman (PAL)" },
    { "SLES02890", 1, -1, 0, "Spiderman (PAL)" },
    { "SLUS00183", 1, -1, 0, "Zero Divide (NTSC-U)" },
    { "SLES03224", 1, -1, 0, "Dino Crisis 2 (Italy)" },
    { "SLES03225", 1, -1, 0, "Dino Crisis 2 (Spain)" },
    { "SLPS02507", 1, -1, 0, "Next Tetris DLX, The (Japan)" },
	*/

    /* --- Saturacion del stick analogico (ver pcsxr360_analog_saturation) ---
     * El 8% esta medido por el usuario en el pad de Xbox 360, de ahi el
     * verified=1; los seriales, en cambio, salen de la lista de swanstation y
     * no de un log nuestro.  Si Ape Escape no coge el 8%, mirar que CdromId
     * saca [GAME-DB] al cargarlo. */
    { "SCPS10091", -1, 8, 1, "Saru! Get You! (NTSC-J)" },
    { "SCPS91196", -1, 8, 1, "Saru! Get You! (NTSC-J)" },
    { "SCPS91331", -1, 8, 1, "Saru! Get You! (NTSC-J)" },
    { "SCPS45411", -1, 8, 1, "Saru! Get You! (NTSC-J)" },
    { "SCUS94423", -1, 8, 1, "Ape Escape (NTSC-U)" },
    { "SCES01564", -1, 8, 1, "Ape Escape (PAL)" },
    { "SCES02028", -1, 8, 1, "Ape Escape (PAL-FR)" },
    { "SCES02029", -1, 8, 1, "Ape Escape (PAL-DE)" },
    { "SCES02030", -1, 8, 1, "Ape Escape (PAL-IT)" },
    { "SCES02031", -1, 8, 1, "Ape Escape (PAL-ES)" },

    { NULL, -1, -1, 0, NULL }
};

/* --- Calibracion del GunCon por juego -------------------------------------
 * Tabla aparte de game_db[] a proposito: esto no es una bandera de "este juego
 * necesita X" sino un numero MEDIDO, y separarla evita anadirle un quinto
 * campo a las 87 filas de la otra.
 *
 * Solo Time Crisis NTSC-U, y solo porque esta medido AQUI.  El case
 * PSE_PAD_TYPE_GUNCON usa un ancho distinto para PAL (385 en vez de 378) y con
 * otro temporizado de display, asi que un 0,96 medido en NTSC-U no tiene
 * ningun motivo para valer en la version europea: cada disco se mide.
 *
 * Como anadir un juego: dejar ratiox en 1.00, disparar al borde IZQUIERDO y al
 * DERECHO, y mover de 0,01 en 0,01 hasta que el disparo caiga en la reticula.
 * Si los dos lados se anulan con el MISMO valor es escala y va aqui; si cada
 * lado pide un valor distinto es desvio de offset y va en gunconadjustx. */
struct guncon_db_entry {
    const char *serial;      /* 9 alfanumericos, SIN guion (formato CdromId) */
    signed char ratiox100;   /* 75..125, el mismo x100 que la opcion */
    const char *game;
};

static const struct guncon_db_entry guncon_db[] = {
    { "SLUS00405", 96, "Time Crisis (NTSC-U)" },
    { NULL, 0, NULL }
};

/* Comparacion de seriales insensible a mayusculas y acotada a 9 caracteres,
 * que es lo que cabe en CdromId (char[10] con el terminador). */
static int game_db_serial_equal(const char *a, const char *b) {
    int i, ca, cb;
    for (i = 0; i < 9; i++) {
        ca = (unsigned char)a[i];
        cb = (unsigned char)b[i];
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return 0;
        if (ca == 0)  return 1;
    }
    return 1;
}

/* Aplica la calibracion de pistola de guncon_db[], si el disco tiene entrada.
 * Se llama desde game_db_apply(), asi que al entrar ya esta comprobado que hay
 * serial y que pcsxr360_game_db sigue activada. */
static void guncon_db_apply(void) {
    int i;
    for (i = 0; guncon_db[i].serial != NULL; i++) {
        if (!game_db_serial_equal(guncon_db[i].serial, CdromId))
            continue;
        if (option_is_default("pcsxr360_gunconadjustratiox", "1.00")) {
            g_db_guncon_ratiox100 = guncon_db[i].ratiox100;
            check_guncon_calibration();
            pcsxr_log(RETRO_LOG_INFO,
                "[GAME-DB] %.9s: GunCon ratio X = %d.%02d por la tabla (%s)\n",
                CdromId, (int)guncon_db[i].ratiox100 / 100,
                (int)guncon_db[i].ratiox100 % 100, guncon_db[i].game);
        } else {
            pcsxr_log(RETRO_LOG_INFO,
                "[GAME-DB] %.9s: GunCon ratio X: respeto tu ajuste\n", CdromId);
        }
        return;
    }
}

static void game_db_apply(void) {
    const struct game_db_entry *e = NULL;
    int i;

    /* Sin override mientras no se demuestre lo contrario, incluso si salimos
     * por cualquiera de los returns de abajo.  El recalculo es obligatorio:
     * si no, el umbral del juego ANTERIOR se quedaria puesto hasta el
     * siguiente aviso de variables-update. */
    g_db_analog_pct = -1;
    check_analog_saturation();
    g_db_guncon_ratiox100 = -1;
    check_guncon_calibration();

    if (CdromId[0] == '\0') {
        pcsxr_log(RETRO_LOG_INFO, "[GAME-DB] sin serial de disco, nada que aplicar\n");
        return;
    }

    if (!read_bool_var("pcsxr360_game_db", true)) {
        pcsxr_log(RETRO_LOG_INFO,
            "[GAME-DB] desactivada por opcion; %.9s se queda con tus ajustes\n",
            CdromId);
        return;
    }

    /* La calibracion de pistola va en su propia tabla, asi que se busca aqui
     * y no en el bucle de abajo: un juego puede tener entrada de GunCon sin
     * tener ninguna de arreglos, que es justo el caso de Time Crisis. */
    guncon_db_apply();

    for (i = 0; game_db[i].serial != NULL; i++) {
        if (game_db_serial_equal(game_db[i].serial, CdromId)) {
            e = &game_db[i];
            break;
        }
    }

    if (e == NULL) {
        pcsxr_log(RETRO_LOG_INFO, "[GAME-DB] %.9s: sin entrada en la tabla de arreglos\n", CdromId);
        return;
    }

    pcsxr_log(RETRO_LOG_INFO, "[GAME-DB] %.9s = %s%s\n", CdromId, e->game,
        e->verified ? "" : "  [importado de swanstation, SIN verificar aqui]");

    /* I-cache.  psxIcacheConfigure() elige sola cual de las dos banderas
     * mira segun Config.Cpu, asi que hay que tocar la del core activo. */
    if (e->icache > 0) {
        if (Config.Cpu == CPU_INTERPRETER) {
            if (option_is_default("pcsxr360_icache", "disabled")) {
                Config.IcacheEmulation = 1;
                pcsxr_log(RETRO_LOG_INFO,
                    "[GAME-DB]   I-cache (interprete): ACTIVADA por la tabla\n");
            } else {
                pcsxr_log(RETRO_LOG_INFO,
                    "[GAME-DB]   I-cache (interprete): respeto tu ajuste (%s)\n",
                    Config.IcacheEmulation ? "activada" : "desactivada");
            }
        } else {
            if (option_is_default("pcsxr360_icache_dynarec", "disabled")) {
                Config.IcacheDynarec = 1;
                pcsxr_log(RETRO_LOG_INFO,
                    "[GAME-DB]   I-cache (dynarec): ACTIVADA por la tabla%s\n",
                    e->verified ? "" : "; mirar [ICDIV] n= para saber si sirve de algo");
            } else {
                pcsxr_log(RETRO_LOG_INFO,
                    "[GAME-DB]   I-cache (dynarec): respeto tu ajuste (%s)\n",
                    Config.IcacheDynarec ? "activada" : "desactivada");
            }
        }
    }

    /* Saturacion del stick.  Se guarda en g_db_analog_pct porque
     * check_analog_saturation() se vuelve a llamar en cada variables-update. */
    if (e->analog >= 0) {
        if (option_is_default("pcsxr360_analog_saturation", "5")) {
            g_db_analog_pct = e->analog;
            check_analog_saturation();
            pcsxr_log(RETRO_LOG_INFO,
                "[GAME-DB]   saturacion del stick: %d%% por la tabla\n", (int)e->analog);
        } else {
            pcsxr_log(RETRO_LOG_INFO,
                "[GAME-DB]   saturacion del stick: respeto tu ajuste\n");
        }
    }
}

#include <iostream>
#include <string>
#include <io.h>      // Biblioteca de C de Microsoft para búsqueda de archivos

static std::string buscar_archivos_scph(const std::string& ruta_dir) {
    // Construimos el patrón de búsqueda: "ruta\SCPH*"
    std::string patron = ruta_dir + "\\SCPH*";
	std::string biosFound = "";

    struct _finddata_t datos_archivo;
    // _findfirst inicia la búsqueda. Retorna un manejador (intptr_t)
    intptr_t hFind = _findfirst(patron.c_str(), &datos_archivo);

    if (hFind == -1) {
        pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] No se encontraron archivos SCPH o la ruta no existe\n");
        return biosFound;
    }

	//pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] Bios encontrados en %s\n", ruta_dir.c_str());
    do {
        // Filtramos para omitir subcarpetas (_A_SUBDIR) y mostrar solo archivos
        if (!(datos_archivo.attrib & _A_SUBDIR)) {
			//pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] Bios: %s\n", datos_archivo.name);
			biosFound = datos_archivo.name;
			break;
        }
    } while (_findnext(hFind, &datos_archivo) == 0);

    // Es obligatorio cerrar el manejador para liberar memoria
    _findclose(hFind);
	return biosFound;
}

static int emu_setup(void) {
    int ret;

    pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] emu_setup: start\n");

    XMemSet(&Config, 0, sizeof(PcsxConfig));

    Config.PsxOut  = 1;
    Config.HLE     = 0;
    Config.Xa      = 0;
    Config.Cdda    = 0;
    Config.PsxAuto = 1;
    Config.CpuBias = 2;

    /* Region / temporizado de video.  Forzar NTSC hace que un juego PAL corra
     * a 60 Hz (frame de 564.398 ciclos en vez de 677.332): +20% de velocidad,
     * que para los ports NTSC ralentizados que eran la mayoria de PAL es su
     * ritmo original.  CheckCdrom() (mas abajo, misma funcion) solo escribe
     * Config.PsxType cuando PsxAuto sigue activo, asi que ponerlo a 0 protege
     * el valor forzado.  Init-only: el temporizado se hornea en psxRcntInit
     * (via EmuReset) y timing.fps solo se lee al cargar -> "restart to apply". */
    {
        struct retro_variable var_rg = { "pcsxr360_region", NULL };
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_rg)
            && var_rg.value) {
            if (strcmp(var_rg.value, "ntsc") == 0) {
                Config.PsxAuto = 0; Config.PsxType = PSX_TYPE_NTSC;
                pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] region: forzada NTSC (60Hz)\n");
            } else if (strcmp(var_rg.value, "pal") == 0) {
                Config.PsxAuto = 0; Config.PsxType = PSX_TYPE_PAL;
                pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] region: forzada PAL (50Hz)\n");
            } else {
                pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] region: auto (por serial del disco)\n");
            }
        }
    }

    /* Ciclos por instruccion del R3000A, en centesimas.  200 = el CpuBias=2
     * historico; 175 es el default de upstream pcsx_rearmed
     * (CYCLE_MULT_DEFAULT).  Init-only: los bloques ya recompilados llevan
     * su coste horneado en el inmediato del ADDI, asi que cambiarlo en
     * caliente daria una mezcla de dos relojes -> "restart to apply".
     * Config.CpuBias se mantiene sincronizado (redondeado) porque lo usa el
     * interprete, que solo se activa para biseccion. */
    Config.CpuCycleMult = 200;
    {
        struct retro_variable var_cm;
        var_cm.key = "pcsxr360_cycle_multiplier";
        var_cm.value = NULL;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_cm)
            && var_cm.value) {
            int cm = atoi(var_cm.value);
            if (cm >= 50 && cm <= 400)
                Config.CpuCycleMult = (u32)cm;
        }
        Config.CpuBias = (u8)((Config.CpuCycleMult + 50) / 100);
        if (Config.CpuBias < 1) Config.CpuBias = 1;
        pcsxr_log(RETRO_LOG_INFO,
            "[PCSXR-LR] CPU cycles/instr = %u.%02u (%u instr/frame NTSC)\n",
            (unsigned)(Config.CpuCycleMult / 100),
            (unsigned)(Config.CpuCycleMult % 100),
            (unsigned)(565045u * 100u / Config.CpuCycleMult));
    }

    /* CPU core: dynarec (por defecto) o interprete.  El interprete es MUY
     * lento pero sirve de BISECCION: si un juego falla con dynarec y va con
     * interprete, el bug esta en el recompilador (ppc/pR3000A.c) y no en la
     * logica del core.  Init-only: psxInit() lee Config.Cpu una sola vez. */
    Config.Cpu     = CPU_DYNAREC;
    {
        struct retro_variable var_cpu;
        var_cpu.key = "pcsxr360_cpu_core";
        var_cpu.value = NULL;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_cpu)
            && var_cpu.value && strcmp(var_cpu.value, "interpreter") == 0) {
            Config.Cpu = CPU_INTERPRETER;
            pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] CPU core: INTERPRETER (diagnostico)\n");
        }
    }

    /* I-cache del R3000A.  Por defecto ON (como upstream pcsx_rearmed): sin
     * ella Formula One 99 revienta en jump@801F5ADC, porque su cargador
     * descomprime 1,63 MB encima del stub de 16 bytes que acaba de dejar
     * cacheado en 0x80023000 y despues lo llama.  intReset() la desactiva
     * sola si el CPU core es el dynarec, que no pasa por el fetch. */
    Config.IcacheEmulation = 1;
    {
        struct retro_variable var_ic;
        var_ic.key = "pcsxr360_icache";
        var_ic.value = NULL;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_ic)
            && var_ic.value && strcmp(var_ic.value, "disabled") == 0) {
            Config.IcacheEmulation = 0;
            pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] I-cache: DESACTIVADA por opcion\n");
        }
    }

    /* I-cache en el DYNAREC: apagada por defecto a proposito.  Es la semantica
     * del hardware (la cache solo se invalida con el flush explicito), pero un
     * juego con SMC sin flush recompilaria codigo viejo, asi que se activa a
     * mano y se mide con [ICDIV]. */
    Config.IcacheDynarec = 0;
    {
        struct retro_variable var_icd;
        var_icd.key = "pcsxr360_icache_dynarec";
        var_icd.value = NULL;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_icd)
            && var_icd.value && strcmp(var_icd.value, "enabled") == 0) {
            Config.IcacheDynarec = 1;
            pcsxr_log(RETRO_LOG_INFO,
                "[PCSXR-LR] I-cache en DYNAREC: ACTIVADA (experimental)\n");
        }
    }

    const char *system_dir = NULL;
    if (!environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_dir) || !system_dir) {
        pcsxr_log(RETRO_LOG_WARN, "No system directory defined, unable to look for '%s'.\n", "SCPH1001.BIN");
    } else {
		pcsxr_log(RETRO_LOG_DEBUG, "[PCSXR-LR] system_dir: %s\n", system_dir);
	}

	strcpy(Config.BiosDir, system_dir ? system_dir : "");

	//Obteniendo la bios configurada
	{
		const int msgFrames = 300;
        struct retro_variable var_icd;
		var_icd.key = "pcsxr360_bios";
		var_icd.value = NULL;
		if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var_icd)
            && var_icd.value) {
            strcpy(Config.Bios, var_icd.value);
        } else {
			char warn[256];
			_snprintf(warn, sizeof(warn), "Bios not found selecting SCPH1001.BIN");
			pcsxr_lr_notify_user(warn, msgFrames);
			strcpy(Config.Bios, "SCPH1001.BIN");
		}

		if (strcmp(Config.Bios, OPENBIOS) != 0 ){
			char bios[1024];
			sprintf(bios, "%s\\%s", Config.BiosDir, Config.Bios);
			FILE *f = fopen(bios, "rb");
			if (f == NULL) {
				pcsxr_log(RETRO_LOG_DEBUG, "[PCSXR-LR] selected bios: not found. Listing bios directory\n");
				std::string biosFile = buscar_archivos_scph(Config.BiosDir);
				char warn[256];
				if (biosFile.empty()){
					_snprintf(warn, sizeof(warn), "No bios found in system directory. Copy the file %s to %s", Config.Bios, Config.BiosDir);
					pcsxr_lr_notify_user(warn, msgFrames);
				} else {
					strcpy(Config.Bios, biosFile.c_str());
					_snprintf(warn, sizeof(warn), "Auto-selected bios: %s", Config.Bios);
					pcsxr_lr_notify_user(warn, msgFrames);
				}
			} else {
				fclose(f);
			}
		}
		pcsxr_log(RETRO_LOG_DEBUG, "[PCSXR-LR] bios: %s\n", Config.Bios);
	}


    

    /* Patches dir: <system>\patches\psx  (must end with separator because
     * the core concatenates <PatchesDir><file> without adding one). */
    if (system_dir) {
        /* XDK CRT has _snprintf, not C99 snprintf. */
        _snprintf(Config.PatchesDir, sizeof(Config.PatchesDir),
                  "%s\\patches\\psx\\", system_dir);
        Config.PatchesDir[sizeof(Config.PatchesDir) - 1] = '\0';
    } else {
        Config.PatchesDir[0] = '\0';
    }

    const char *save_dir = NULL;
    if (!environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &save_dir) || !save_dir) {
        pcsxr_log(RETRO_LOG_WARN, "No save directory defined, unable to look for '%s'.\n", "Memcard1.mcd");
    }

    if (save_dir) {
        strcpy(Config.Mcd1, save_dir);
        strcat(Config.Mcd1, "\\");
        strcat(Config.Mcd1, "Memcard1.mcd");
        strcpy(Config.Mcd2, save_dir);
        strcat(Config.Mcd2, "\\");
        strcat(Config.Mcd2, "Memcard2.mcd");
    } else {
        Config.Mcd1[0] = '\0';
        Config.Mcd2[0] = '\0';
    }

	/* [XBOX360] cdrIsoInit ya no existe (port integro): cdra_init() (=ISOinit)
	 * se llama en LoadPlugins. */
	pcsxr_log(RETRO_LOG_DEBUG, "[PCSXR-LR] SetIsoFile\n");
    /* En modo BIOS-only seteamos un path dummy para que UsingIso()
     * devuelva true durante LoadPlugins.  Sin esto, LoadPlugins toma
     * la rama LoadCDRplugin(Config.Cdr) que intenta cargar una DLL
     * externa desde "" -> "Could not load CD-ROM plugin" -> falla.
     * Con el dummy, toma la rama LoadCDRplugin(NULL) que reusa el
     * cdrIsoInit interno.  El dummy se limpia despues de LoadPlugins
     * (mas abajo) para que el resto del codigo vea "no disco". */
    if (g_boot_bios_only) {
        SetIsoFile("@bios-only");
    } else {
        SetIsoFile(game_path_store);
    }

    /* Sample the helper-threads choice ONCE for this boot, before
     * gpuDmaThreadInit() (and before SPU_open further down) decide
     * whether to spin up the GPU/SPU helper threads.  Outside
     * check_game_fixes for the same reason as check_gpu_renderer_only:
     * tearing threads down mid-session via the hot-reload path would
     * race with the producers/consumers.  Restart-to-apply by design. */
	pcsxr_log(RETRO_LOG_DEBUG, "[PCSXR-LR] check_threading_initial_only\n");
    check_threading_initial_only();

	/* [2026-10-30] El renderizador se elige ANTES de gpuDmaThreadInit: con
	 * "SwanStation HW" gpuDmaThreadInit tiene que saberlo.  En PC no se usa el
	 * hilo de GPU con HW; en Xbox si, pasando la propiedad del device D3D9
	 * entre hilos (2026-10-31, ver libpcsxcore/gpu.c).  Antes se elegia mas
	 * abajo y el hilo ya estaba corriendo: pantalla negra con sonido. */
	pcsxr_log(RETRO_LOG_DEBUG, "[PCSXR-LR] check_gpu_renderer_initial_only\n");
    check_gpu_renderer_initial_only();
    check_pgxp_initial_only();

	pcsxr_log(RETRO_LOG_DEBUG, "[PCSXR-LR] gpuDmaThreadInit\n");
    gpuDmaThreadInit();

    /* Re-apply game fixes right before EmuInit: Config.SlowBoot must be
     * set before the BIOS shortcut runs, and the GPU/SPU globals must
     * match the user's choice for this boot. */
	pcsxr_log(RETRO_LOG_DEBUG, "[PCSXR-LR] check_game_fixes\n");
    check_game_fixes();

    /* Modo BIOS-only: forzar SlowBoot para evitar el shortcut de
     * misc.c::LoadCdrom (que setea psxRegs.pc=ra y caeria al vacio
     * sin un EXE en RAM).  Se aplica DESPUES de check_game_fixes
     * para tener prioridad sobre la opcion del usuario. */
    if (g_boot_bios_only) {
        Config.SlowBoot = 1;
        pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] BIOS-only mode: forcing Config.SlowBoot=1\n");
    }

    /* Sample the GPU renderer choice ONCE for this boot, before
     * PEOPS_GPUinit (called by EmuInit/LoadPlugins) decides whether to
     * call duck_init().  This is intentionally outside check_game_fixes
     * because that runs on every libretro variable-update notification,
     * and flipping duck_gpu_enabled mid-session would dispatch to the
     * duck primTable while s_driver is still NULL. */
    /* [2026-10-30] check_gpu_renderer_initial_only() ya se llamo antes de
     * gpuDmaThreadInit (arriba). */

    pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling EmuInit...\n");
    if (EmuInit() == -1) {
        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] EmuInit FAILED\n");
        return -1;
    }

	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling LoadPlugins...\n");
    if (LoadPlugins() == -1) {
        pcsxr_log(RETRO_LOG_ERROR, "LoadPlugins failed\n");
        return -1;
    }

    /* Limpiar el path dummy que pusimos antes de LoadPlugins en BIOS-only.
     * Con IsoFile = "" el resto del flujo (CDR_open saltado, queries de
     * estado del cdrom emulado) ve "no disco insertado" y la BIOS PSX
     * arranca al shell. */
    if (g_boot_bios_only) {
        SetIsoFile(NULL);
    }

    LoadMcds(Config.Mcd1, Config.Mcd2);
    pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] EmuInit OK\n");

    /* gpuThreadEnable() era no-op desde el rediseño de threading
     * (libpcsxcore/gpu.c, mayo 2026) — el lifecycle del helper thread
     * lo gestiona Init/Shutdown.  Ya no la llamamos. */
    GPU_clearDynarec(clearDynarec);

    /* En modo BIOS-only no abrimos imagen: ISOopen haria fopen("",..)
     * y fallaria.  CDR sigue inicializado por LoadPlugins (CDR_init),
     * solo que sin handle: las queries de TOC del firmware emulado
     * devuelven "no disc" y la BIOS pasa al shell.  Para que el
     * frontend pueda meter un disco luego via Disk Control, marcamos
     * disk_ejected = true (ya hecho en retro_load_game).
     *
     * Ademas seteamos cdOpenCaseTime = -1 (lid permanentemente abierta)
     * para que el plugin CDR reporte Status=0x10 desde el primer
     * getStatus.  Sin esto el plugin reporta "closed sin disco" y la
     * BIOS muestra "INSERT PLAYSTATION CD-ROM" pero ignora el cambio
     * a TOC nuevo cuando luego haces swap (no detecta la transicion
     * open->close porque nunca vio "open"). */
    if (g_boot_bios_only) {
        pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] BIOS-only mode: skipping CDR_open, setting lid open\n");
        SetCdOpenCaseTime((s64)-1);
    } else {
        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling CDR_open...\n");
        ret = cdra_open();
        if (ret < 0) { pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] cdra_open FAILED\n"); return -1; }
    }
    gpuDiscardDeferred();   /* juego nuevo: nada pendiente de la partida anterior */
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling GPU_open...\n");
    ret = GPU_open(NULL);
    if (ret < 0) { pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] GPU_open FAILED\n"); return -1; }
    /* Populate SPUConfig AFTER LoadPlugins (which already ran SPUinit
     * and set iVolume = 768 as the plugin default).  We must NOT
     * write iVolume = 0 here — that's how SPUinit signals "use the
     * plugin's default" the first time around, but afterwards 0 is
     * just zero and do_samples_finish's "muted" path zeroes every
     * mixed sample, producing total silence (this was exactly the
     * "no audio in Crash Bandicoot" symptom).
     *
     * Fields:
     *  - iVolume:           1024 = unity (100 %).  Use the full PSX
     *                       master, since RetroArch already exposes
     *                       its own volume control on top.
     *  - iUseReverb:        1 = enabled (PSX-correct reverb).
     *  - iUseInterpolation: 2 = gauss (good quality, fast on Xenon).
     *  - iTempo:            0 = no rate-stretch hack (RetroArch syncs).
     *  - iUseThread:        0 = run mixing inline with the CPU
     *                       emulator (cycle-driven model).  Worker
     *                       thread is intentionally disabled — it
     *                       trades 1 frame of latency for ~1 ms of
     *                       parallelism, not worth it on this build. */
    {
        spu_config.iVolume = 1024;
        spu_config.iXAPitch = 0;
        spu_config.iUseReverb = 1;
        spu_config.iUseInterpolation = 2;
        spu_config.iTempo = 0;
        spu_config.iUseThread = 0;
    }
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling SPU_open...\n");
    ret = SPU_open(NULL);
    if (ret < 0) { pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] SPU_open FAILED\n"); return -1; }
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling SPU_registerCallback...\n");
    /* Register the IRQ callback (cycles-aware: SPUirq(int cycles_after)).
     * The new plugin schedules a PSXINT_SPU_IRQ event via set_event when
     * cycles_after > 0, so the IRQ bit lands at the right cycle. */
    SPU_registerCallback(SPUirq);
    /* Also register the schedule callback — the SPU plugin uses this
     * to ask the CPU scheduler to re-enter SPUasync at the next
     * predicted IRQ point (PSXINT_SPU_UPDATE event).  This is the
     * core mechanism that replaces the legacy PEOPS-thread wait. */
    if (SPU_registerScheduleCb)
        SPU_registerScheduleCb(SPUschedule);
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling PAD1_open...\n");
    ret = PAD1_open(NULL);
    if (ret < 0) { pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] PAD1_open FAILED\n"); return -1; }
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling PAD2_open...\n");
    ret = PAD2_open(NULL);
    if (ret < 0) { pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] PAD2_open FAILED\n"); return -1; }
    pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] PADs OK\n");
	
    /* Modo BIOS-only: no hay disco que inspeccionar, asi que saltamos
     * CheckCdrom (lee la TOC + SYSTEM.CNF) y LoadCdrom (carga el EXE
     * del juego).  EmuReset si se llama porque deja CPU/SPU/GPU en
     * estado inicial coherente, que es lo que la BIOS PSX espera al
     * arrancar. */
    if (g_boot_bios_only) {
        pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] BIOS-only mode: skipping CheckCdrom/LoadCdrom\n");
        EmuReset();
    } else {
        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling CheckCdrom...\n");
        CheckCdrom();
        /* Arreglos por juego.  Va DESPUES de CheckCdrom (que es quien rellena
         * CdromId) y ANTES de EmuReset: EmuReset llama a psxReset y ese a
         * psxIcacheConfigure, asi que desde aqui todavia se puede cambiar la
         * I-cache. */
        game_db_apply();
        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling EmuReset...\n");
        EmuReset();
        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] Calling LoadCdrom...\n");
        LoadCdrom();
        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] LoadCdrom done\n");
    }

    Config.CpuRunning = 1;
    return 0;
}

/* Inverse of emu_setup: closes plugins and shuts down the GPU helper
 * thread.  Mirrors the legacy SysClose() but invoked directly.
 *
 * IMPORTANTE: este teardown puede ejecutarse despues de un emu_setup
 * que fallo a media ruta (e.g. LoadPlugins devuelve -1 porque la BIOS
 * o el plugin CD no estaba donde se esperaba).  En ese caso los punteros
 * de plugin (PAD1_close, CDR_close, etc.) son NULL — Salvia los declara
 * como globales sin inicializacion en libpcsxcore/plugins.c, y son
 * LoadPlugins quien los rellena.  Si invocamos PAD2_close() etc.
 * directamente sin guard, salta access violation 0xC0000005 leyendo
 * desde 0x00000000 (el call goes to NULL function pointer).  Por eso
 * cada close va gateado por un check de NULL. */
static void emu_teardown(void) {
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] CpuRunning = 0\n");
    Config.CpuRunning = 0;
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] gpuDmaThreadShutdown\n");
    gpuDmaThreadShutdown();
    PGXP_Shutdown();   /* [PGXP] libera la sombra de la RAM */
    g_pgxp_enabled = 0;
    g_pgxp_memory = 0;
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] PAD2_close\n");
    if (PAD2_close) PAD2_close();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] PAD1_close\n");
    if (PAD1_close) PAD1_close();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] cdra_close\n");
    cdra_close();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] GPU_close\n");
    if (GPU_close)  GPU_close();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] SPU_close\n");
    if (SPU_close)  SPU_close();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] EmuShutdown\n");
    EmuShutdown();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] ReleasePlugins\n");
    ReleasePlugins();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] end emu_teardown\n");
}

/* ======================================================================
 * DISK CONTROL (multi-disc M3U support)
 *
 * Exposes the libretro disk-control (+ EXT) interface so the frontend can
 * swap discs at runtime on multi-disc PSX games (MGS, FF7, FF8, FF9, etc.).
 *
 * Swap cycle:
 *   1. Frontend -> set_eject_state(true)
 *      We call SetCdOpenCaseTime(-1) (shell permanently open) and close
 *      the backing ISO (CDR_close).  The PSX BIOS/CD driver fires the lid
 *      interrupt -> games show "Please insert disc N".
 *   2. Frontend -> set_image_index(n)    (only valid while ejected)
 *      We record the new index.
 *   3. Frontend -> set_eject_state(false)
 *      We SetIsoFile(images[n]) + CDR_open(), then SetCdOpenCaseTime
 *      (now+2) so the lid closes shortly; game reads the new TOC and
 *      resumes.
 * ====================================================================== */

#define DISK_MAX_IMAGES  16
#define DISK_PATH_MAX    1024
#define DISK_LABEL_MAX   256

static char     disk_images[DISK_MAX_IMAGES][DISK_PATH_MAX];
static char     disk_labels[DISK_MAX_IMAGES][DISK_LABEL_MAX];
static unsigned disk_count        = 0;
static unsigned disk_current      = 0;
static bool     disk_ejected      = false;
static unsigned disk_initial_idx  = 0;
static char     disk_initial_path[DISK_PATH_MAX];

/* Derive a short label (basename without extension) from a path. */
static void disk_derive_label(char *out, const char *path, size_t outlen) {
    if (!out || outlen == 0) return;
    out[0] = '\0';
    if (!path) return;

    const char *base = path;
    for (const char *p = path; *p; ++p) {
        if (*p == '/' || *p == '\\' || *p == ':')
            base = p + 1;
    }

    size_t i = 0;
    while (base[i] && i + 1 < outlen && base[i] != '.') {
        out[i] = base[i];
        ++i;
    }
    /* If we stopped at an extension dot, check whether it's really the ext
     * (last dot).  If there's another dot later, keep going.  Simpler: we
     * accept first-dot truncation; file names like "Game Disc 1.bin" work. */
    out[i] = '\0';
}

static bool disk_path_is_absolute(const char *p) {
    if (!p || !p[0]) return false;
    /* Xbox 360 absolute: "hdd1:\...", "game:\...", "d:\..." — colon present */
    for (const char *q = p; *q; ++q) {
        if (*q == ':') return true;
        if (*q == '/' || *q == '\\') return (q == p); /* leading slash = absolute */
    }
    return false;
}

/* Directory (with trailing separator) part of a path, written into `out`. */
static void disk_dirname(char *out, size_t outlen, const char *path) {
    size_t lastsep = 0, i;
    out[0] = '\0';
    if (!path) return;
    for (i = 0; path[i]; ++i) {
        if (path[i] == '/' || path[i] == '\\' || path[i] == ':')
            lastsep = i + 1;
    }
    if (lastsep == 0) return;
    if (lastsep >= outlen) lastsep = outlen - 1;
    memcpy(out, path, lastsep);
    out[lastsep] = '\0';
}

/* Parse an M3U file and populate disk_images / disk_labels.
 * Returns the number of entries added (0 on failure). */
static unsigned disk_parse_m3u(const char *m3u_path) {
    FILE *f = fopen(m3u_path, "rb");
    if (!f) return 0;

    char dir[DISK_PATH_MAX];
    disk_dirname(dir, sizeof(dir), m3u_path);

    disk_count = 0;

    char line[DISK_PATH_MAX];
    while (disk_count < DISK_MAX_IMAGES && fgets(line, sizeof(line), f)) {
        /* Strip CR/LF and trailing whitespace */
        size_t len = strlen(line);
        while (len > 0 &&
               (line[len - 1] == '\n' || line[len - 1] == '\r' ||
                line[len - 1] == ' '  || line[len - 1] == '\t')) {
            line[--len] = '\0';
        }
        /* Strip leading whitespace */
        char *p = line;
        while (*p == ' ' || *p == '\t') ++p;
        /* Skip empty / comments / playlist directives */
        if (*p == '\0' || *p == '#') continue;

        char full[DISK_PATH_MAX];
        if (disk_path_is_absolute(p)) {
            strncpy(full, p, sizeof(full) - 1);
            full[sizeof(full) - 1] = '\0';
        } else {
            /* XDK CRT has _snprintf, not C99 snprintf — just build it
             * manually with bounds checks. */
            size_t dl = strlen(dir);
            size_t pl = strlen(p);
            if (dl >= sizeof(full)) dl = sizeof(full) - 1;
            memcpy(full, dir, dl);
            if (dl + pl >= sizeof(full)) pl = sizeof(full) - 1 - dl;
            memcpy(full + dl, p, pl);
            full[dl + pl] = '\0';
        }

        strncpy(disk_images[disk_count], full, DISK_PATH_MAX - 1);
        disk_images[disk_count][DISK_PATH_MAX - 1] = '\0';
        disk_derive_label(disk_labels[disk_count], full, DISK_LABEL_MAX);
        disk_count++;
    }

    fclose(f);
    return disk_count;
}

/* Case-insensitive suffix check. */
static bool disk_path_ends_with(const char *s, const char *suffix) {
    if (!s || !suffix) return false;
    size_t ls = strlen(s), lx = strlen(suffix);
    if (lx > ls) return false;
    for (size_t i = 0; i < lx; ++i) {
        char a = s[ls - lx + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return false;
    }
    return true;
}

/* ---------- libretro disk control callbacks ---------- */

static bool dc_set_eject_state(bool ejected) {
    /* No early-return cuando los flags coinciden: en BIOS-only arrancamos
     * con disk_ejected=true y cdOpenCaseTime=-1, y Salvia hara
     * set_eject_state(true) (redundante en flag) seguido de
     * set_image_index + set_eject_state(false).  Si el redundante
     * no-op, el BIOS PSX no ve nada anormal entre ambos calls; pero
     * tampoco hace daño re-llamar a SetCdOpenCaseTime/CDR_close, son
     * idempotentes y aseguran estado limpio para el siguiente swap. */
    if (ejected) {
        /* Open the shell permanently until we insert */
        SetCdOpenCaseTime((s64)-1);
        /* [XBOX360] Patear la maquina de tapa ANTES de cerrar (disco viejo aun
         * abierto): STANDBY -> LID_OPEN y se auto-reprograma, sin depender del
         * polling del juego (MGS al arrancar no sondea como FFVII). */
        LidInterrupt();
        /* CDR_close solo si previamente abierto: en BIOS-only inicial
         * nunca llamamos CDR_open, asi que cdHandle es NULL.  ISOclose
         * tolera handle NULL (early-return) pero llamarlo en bucle no
         * cuesta y nos protege de estados huerfanos. */
        if (!disk_ejected) cdra_close();
    } else {
        /* Swap the backing file, then close the shell shortly */
        if (disk_current < disk_count && disk_images[disk_current][0]) {
            SetIsoFile(disk_images[disk_current]);
            cdra_open();
        }
        /* +2 s keeps the lid-open window long enough for the BIOS to see
         * both states; games treat the close transition as a fresh TOC. */
        SetCdOpenCaseTime((s64)time(NULL) + 2);
        /* [XBOX360] Patear la maquina de tapa: arranca con shell OPEN
         * (cdOpenCaseTime futuro) y a los ~2s ve el cierre -> CheckCdrom ->
         * re-lee el TOC del disco nuevo. Asi el juego detecta el insert aunque
         * no sondee el status del CD. */
        LidInterrupt();
    }

    disk_ejected = ejected;
    return true;
}

static bool dc_get_eject_state(void) {
    return disk_ejected;
}

static unsigned dc_get_image_index(void) {
    return disk_current;
}

static bool dc_set_image_index(unsigned index) {
    /* Spec: only valid while ejected.  Allow index >= count ("no disc"). */
    if (!disk_ejected) return false;
    disk_current = index;
    return true;
}

static unsigned dc_get_num_images(void) {
    return disk_count;
}

static bool dc_replace_image_index(unsigned index, const struct retro_game_info *info) {
    if (index >= disk_count) return false;

    if (info == NULL) {
        /* Remove entry `index`, shifting the rest down */
        for (unsigned i = index; i + 1 < disk_count; ++i) {
            memcpy(disk_images[i], disk_images[i + 1], sizeof(disk_images[0]));
            memcpy(disk_labels[i], disk_labels[i + 1], sizeof(disk_labels[0]));
        }
        disk_count--;
        if (disk_current >= disk_count && disk_count > 0)
            disk_current = disk_count - 1;
        return true;
    }
    if (!info->path) return false;

    strncpy(disk_images[index], info->path, DISK_PATH_MAX - 1);
    disk_images[index][DISK_PATH_MAX - 1] = '\0';
    disk_derive_label(disk_labels[index], info->path, DISK_LABEL_MAX);
    return true;
}

static bool dc_add_image_index(void) {
    if (disk_count >= DISK_MAX_IMAGES) return false;
    disk_images[disk_count][0] = '\0';
    disk_labels[disk_count][0] = '\0';
    disk_count++;
    return true;
}

static bool dc_set_initial_image(unsigned index, const char *path) {
    if (!path) return false;
    disk_initial_idx = index;
    strncpy(disk_initial_path, path, sizeof(disk_initial_path) - 1);
    disk_initial_path[sizeof(disk_initial_path) - 1] = '\0';
    return true;
}

static bool dc_get_image_path(unsigned index, char *path, size_t len) {
    if (!path || len == 0 || index >= disk_count) return false;
    strncpy(path, disk_images[index], len - 1);
    path[len - 1] = '\0';
    return true;
}

static bool dc_get_image_label(unsigned index, char *label, size_t len) {
    if (!label || len == 0 || index >= disk_count) return false;
    strncpy(label, disk_labels[index], len - 1);
    label[len - 1] = '\0';
    return true;
}

static void disk_register_interface(void) {
    if (!environ_cb) return;

    static const struct retro_disk_control_ext_callback dc_ext = {
        dc_set_eject_state,
        dc_get_eject_state,
        dc_get_image_index,
        dc_set_image_index,
        dc_get_num_images,
        dc_replace_image_index,
        dc_add_image_index,
        dc_set_initial_image,
        dc_get_image_path,
        dc_get_image_label
    };
    static const struct retro_disk_control_callback dc_basic = {
        dc_set_eject_state,
        dc_get_eject_state,
        dc_get_image_index,
        dc_set_image_index,
        dc_get_num_images,
        dc_replace_image_index,
        dc_add_image_index
    };

    if (!environ_cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE, (void*)&dc_ext))
        environ_cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE, (void*)&dc_basic);
}

/* ======================================================================
 * PERFORMANCE METRICS
 *
 * Per-frame timing instrumentation, dumped once per second via
 * pcsxr_log(RETRO_LOG_DEBUG, (visible in DebugView or attached debug console).
 * Lets you read off where each retro_run frame spends its budget so you
 * can tell whether the CPU PSX, the video callback, the audio drain or
 * the frontend itself is the bottleneck — useful before deciding whether
 * to move psxCpu->Execute() into its own thread.
 *
 * Output line (one per second):
 *   [PERF] 60fr 999ms | exec=14.20 vid=1.10 aud=0.30 sync=0.20 gap=0.60 | fps=60.0 budget=16.40 | cores=0x18
 *
 *   exec    = mean ms inside psxCpu->Execute() per frame
 *   vid     = mean ms inside video_cb per frame
 *   aud     = residual ms post-vid pre-perf (audio se entrega ya
 *             dentro de exec via SoundFeedStreamData -> audio_batch_cb,
 *             asi que esta cifra suele ser ~0)
 *   sync    = mean ms in poll_input + hot-reload checks per frame
 *   gap     = mean ms between retro_run end and next retro_run start
 *             (== frontend-side cost: present, OSD, shaders, audio mix)
 *   fps     = effective frame rate over the 60-frame window
 *   budget  = mean total ms per frame (exec+vid+aud+sync+gap)
 *   cores   = bitmask of cores observed running retro_run en la ventana
 *
 * The whole block is gated by PCSXR_PERF_ENABLED (defined in
 * plugins/xbox_soft/peops_prof.h, default 0).  When disabled the storage,
 * helpers, and dump are all elided — retro_run does not call QPC, does
 * not accumulate, does not format strings, and does not emit
 * pcsxr_log(RETRO_LOG_DEBUG,.  Zero runtime cost.
 * ====================================================================== */

#if PCSXR_PERF_ENABLED

#define PERF_WINDOW_FRAMES 60

static LARGE_INTEGER perf_freq;
static LARGE_INTEGER perf_window_start;
static LARGE_INTEGER perf_last_frame_end;
static uint64_t      perf_acc_exec, perf_acc_vid, perf_acc_aud, perf_acc_sync, perf_acc_gap;
static uint64_t      perf_acc_gpu_wait;   /* subset of perf_acc_exec: time CPU stalled in WaitForGpuThread */
/* perf_aud_min/max/sum eliminados: ya no hay ring de audio interno que
 * monitorizar (audio se pasa directo al frontend desde el SPU
 * cycle-driven). */
static uint32_t      perf_frame_count;
static uint32_t      perf_core_mask;      /* bitfield of cores retro_run was observed on across the window */

static __inline uint64_t perf_us(LARGE_INTEGER a, LARGE_INTEGER b) {
    /* (delta * 1e6) / freq, in 64-bit ints to avoid overflow at large deltas. */
    return (uint64_t)((b.QuadPart - a.QuadPart) * 1000000ll / perf_freq.QuadPart);
}

static void perf_init(void) {
    QueryPerformanceFrequency(&perf_freq);
    perf_acc_exec = perf_acc_vid = perf_acc_aud = perf_acc_sync = perf_acc_gap = 0;
    perf_acc_gpu_wait = 0;
    perf_frame_count = 0;
    perf_core_mask = 0;
    perf_last_frame_end.QuadPart = 0;
    perf_window_start.QuadPart   = 0;
    /* Discard PEOPS bucket counters accumulated during boot/BIOS so the
     * first [PERF/GPU] line reflects gameplay only. */
    for (int i = 0; i < PEOPS_PROF_COUNT; ++i) {
        peops_prof_calls[i] = 0;
        peops_prof_ticks[i] = 0;
    }
}

static void perf_dump(LARGE_INTEGER t_window_end) {
    if (perf_frame_count == 0) return;

    uint64_t total_us = perf_us(perf_window_start, t_window_end);
    uint64_t fc       = perf_frame_count;
    /* Means as hundredths of a millisecond (so we can print N.NN). */
    uint64_t e  = (perf_acc_exec     * 100 / fc) / 1000;
    uint64_t gw = (perf_acc_gpu_wait * 100 / fc) / 1000;  /* subset of e */
    uint64_t v  = (perf_acc_vid      * 100 / fc) / 1000;
    uint64_t a  = (perf_acc_aud      * 100 / fc) / 1000;
    uint64_t s  = (perf_acc_sync     * 100 / fc) / 1000;
    uint64_t g  = (perf_acc_gap      * 100 / fc) / 1000;
    uint64_t budget = e + v + a + s + g;
    /* Effective fps with one decimal; guard against zero-window edge case. */
    uint64_t fps_x10 = total_us ? (fc * 10ull * 1000000ull / total_us) : 0;

    char buf[384];
    _snprintf(buf, sizeof(buf),
        "[PERF] %ufr %ums | exec=%u.%02u (gpu_wait=%u.%02u) vid=%u.%02u aud=%u.%02u sync=%u.%02u gap=%u.%02u | fps=%u.%u budget=%u.%02u | cores=0x%02X\n",
        (unsigned)fc, (unsigned)(total_us / 1000),
        (unsigned)(e  / 100), (unsigned)(e  % 100),
        (unsigned)(gw / 100), (unsigned)(gw % 100),
        (unsigned)(v  / 100), (unsigned)(v  % 100),
        (unsigned)(a  / 100), (unsigned)(a  % 100),
        (unsigned)(s  / 100), (unsigned)(s  % 100),
        (unsigned)(g  / 100), (unsigned)(g  % 100),
        (unsigned)(fps_x10 / 10), (unsigned)(fps_x10 % 10),
        (unsigned)(budget / 100), (unsigned)(budget % 100),
        (unsigned)perf_core_mask);
    buf[sizeof(buf) - 1] = '\0';
    pcsxr_log(RETRO_LOG_DEBUG,buf);

    /* Per-bucket PEOPS rasteriser breakdown.  Counters live in
     * plugins/xbox_soft/peops_prof.c and are written by the GPU helper
     * thread inside PEOPS_GPUwriteDataMem.  We exchange-and-zero them
     * here so each [PERF/GPU] line shows just the window's deltas. */
    {
        char gbuf[768];
        int  pos = 0;
        uint64_t total_ticks = 0;

        pos += _snprintf(gbuf + pos, sizeof(gbuf) - pos, "[PERF/GPU] ");
        for (int i = 0; i < PEOPS_PROF_COUNT; ++i) {
            /* "Read and reset".  Producer is the GPU thread, single-writer;
             * we accept the rare race on a 64-bit store — alignment makes
             * the read non-tearing on PPC. */
            uint64_t calls = peops_prof_calls[i];
            uint64_t ticks = peops_prof_ticks[i];
            peops_prof_calls[i] = 0;
            peops_prof_ticks[i] = 0;

            if (calls == 0) continue;

            /* Mean ticks per frame -> microseconds per frame. */
            uint64_t us_per_frame = (ticks * 1000000ull / perf_freq.QuadPart) / fc;
            /* Hundredths of a ms for "%u.%02u" formatting. */
            uint64_t ms_x100 = us_per_frame / 10;
            /* Calls per frame, rounded. */
            uint64_t cpf = (calls + fc / 2) / fc;

            total_ticks += ticks;

            pos += _snprintf(gbuf + pos, sizeof(gbuf) - pos,
                             "%s=%u(%u.%02u) ",
                             peops_prof_labels[i],
                             (unsigned)cpf,
                             (unsigned)(ms_x100 / 100),
                             (unsigned)(ms_x100 % 100));
            if (pos >= (int)sizeof(gbuf) - 32) break;
        }
        if (total_ticks > 0) {
            uint64_t total_us_per_frame = (total_ticks * 1000000ull / perf_freq.QuadPart) / fc;
            uint64_t total_ms_x100 = total_us_per_frame / 10;
            _snprintf(gbuf + pos, sizeof(gbuf) - pos,
                      "| total=%u.%02u ms\n",
                      (unsigned)(total_ms_x100 / 100),
                      (unsigned)(total_ms_x100 % 100));
            gbuf[sizeof(gbuf) - 1] = '\0';
            pcsxr_log(RETRO_LOG_DEBUG,gbuf);
        }
    }

    perf_acc_exec = perf_acc_vid = perf_acc_aud = perf_acc_sync = perf_acc_gap = 0;
    perf_acc_gpu_wait = 0;
    perf_frame_count = 0;
    perf_core_mask = 0;
}

#else  /* !PCSXR_PERF_ENABLED */

/* Stub perf_init so existing call sites in retro_init / retro_load_game
 * can be left untouched — the compiler will inline this empty body and
 * elide the call.  retro_run is wrapped at the call sites so it doesn't
 * need a stub for perf_dump or perf_us. */
static __inline void perf_init(void) {}

#endif /* PCSXR_PERF_ENABLED */

/* ======================================================================
 * RETRO CORE API
 * ====================================================================== */

void retro_init(void) {

	/* Obtener el log callback del frontend si lo soporta.  Sin esto,
     * pcsxr_log_cb queda NULL y todos los pcsxr_log() del core caen al
     * fallback (OutputDebugStringA) — funcional pero los mensajes no
     * llegan al log oficial del frontend.  El environ ya esta valido
     * en este punto (retro_set_environment se llamo antes que retro_init). */
    {
        struct retro_log_callback log_cb;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log_cb) && log_cb.log) {
            pcsxr_log_set_cb(log_cb.log);
        }
    }

	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] retro_init\n");
    emu_running = false;
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] PSE_PAD_TYPE_STANDARD 0\n");
    for (int i = 0; i < 6; i++)
        in_type[i]  = PSE_PAD_TYPE_STANDARD;
    g_multitap_port = -1;
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] perf_init\n");
    perf_init();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] check_pixel_format\n");
    check_pixel_format();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] check_game_fixes\n");
    check_game_fixes();
    check_gpu_busy_model();
    check_analog_saturation();
    check_guncon_calibration();
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] retro_init finished\n");
}

void retro_deinit(void) {
    /* emu_teardown ya corrio (retro_unload_game).  Lo unico que persiste
     * entre cargas es el HILO GPU: se crea una sola vez y se reutiliza,
     * porque crearlo/destruirlo en cada carga colgaba la consola de forma
     * intermitente dentro de CreateThread (ver el bloque "MODELO DE CICLO
     * DE VIDA" en libpcsxcore/gpu.c).  Aqui, al cerrar el core de verdad,
     * es donde se destruye. */
    pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] retro_deinit: gpuDmaThreadDestroy\n");
    gpuDmaThreadDestroy();
}

bool retro_load_game(const struct retro_game_info *game) {
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] retro_load_game\n");

    /* Modo "BIOS only": el frontend nos llama con game==NULL para
     * arrancar la consola sin disco (shell PSX: MemCard manager + CD
     * audio player).  Lo anunciamos via SET_SUPPORT_NO_GAME en
     * retro_set_environment. */
    g_boot_bios_only = (game == NULL || game->path == NULL || game->path[0] == '\0');
    if (g_boot_bios_only) {
        pcsxr_log(RETRO_LOG_INFO, "[PCSXR-LR] retro_load_game: BIOS-only mode (no disc)\n");
    }

    /* Defensiva: si por cualquier motivo el frontend nos llama a load
     * sin haber pasado por unload (o si una carga previa fallo a media
     * ruta sin limpiar bien), hacemos teardown implicito antes de
     * volver a allocar.  Sin esto, cargar varios juegos consecutivamente
     * acumula:
     *   - Threads (GPU helper, SPU MAIN) sin parar.
     *   - Buffers SPU (~1.2 MB), psxVSecure (~2-3 MB) duplicados.
     *   - File handles del ISO previo (cdHandle/subHandle) abiertos.
     * Eventualmente se agota el heap o un CreateThread/malloc devuelve
     * NULL y emu_setup falla silenciosamente -> Salvia se queda
     * mostrando "Cargando..." indefinidamente. */
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] checking emu_running\n");
    if (emu_running) {
        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] retro_load_game: emu_running=true, doing implicit teardown\n");
        emu_running = false;
        emu_teardown();
    }

    /* ---- Disk list population --------------------------------------- */
    disk_count   = 0;
    disk_current = 0;
    /* En BIOS-only el disco esta "ejected" — no hay nada metido y la
     * BIOS asi lo detecta al inicio.  El usuario podria luego usar
     * Disk Control del frontend para meter un disco si quisiera, pero
     * por defecto arrancamos sin nada. */
    disk_ejected = g_boot_bios_only;

    if (g_boot_bios_only) {
        /* Sin path de disco, no hay TOC ni labels que poblar.
         * game_path_store vacio + SetIsoFile(NULL) en emu_setup
         * dejan UsingIso() == false. */
        game_path_store[0] = '\0';
    } else {
        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] checking m3u\n");
        if (disk_path_ends_with(game->path, ".m3u")) {
            if (disk_parse_m3u(game->path) == 0) {
                pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] M3U parse failed or empty\n");
                return false;
            }
            /* Honor frontend's set_initial_image only if its cached path
             * matches the game we were actually asked to load.  Otherwise
             * the user edited the M3U and a wrong index would boot the
             * wrong disc — spec says fall back to 0 in that case. */
            if (disk_initial_idx < disk_count &&
                disk_initial_path[0] &&
                strcmp(disk_initial_path, game->path) == 0) {
                disk_current = disk_initial_idx;
            }
        } else {
            /* Single disc image — build a one-entry list. */
            strncpy(disk_images[0], game->path, DISK_PATH_MAX - 1);
            disk_images[0][DISK_PATH_MAX - 1] = '\0';
            disk_derive_label(disk_labels[0], game->path, DISK_LABEL_MAX);
            disk_count   = 1;
            disk_current = 0;
        }

        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] checking game_path_store\n");
        /* Seed the CDR with whatever image we'll boot from. */
        strncpy(game_path_store, disk_images[disk_current], sizeof(game_path_store) - 1);
        game_path_store[sizeof(game_path_store) - 1] = '\0';
    }

    /* Threading layout note: Bloody Roar 2 [PERF] traces showed that
     * playing with retro_run/GPU/SPU thread affinity does NOT raise the
     * fps ceiling.  The bottleneck in heavy battles is the PEOPS soft
     * rasteriser (consumes ~20 ms per frame's worth of GP0 commands),
     * and any rebalancing of cores just shifts time between the CPU
     * (exec) and the wait (gpu_wait) buckets — the sum stays the same.
     * Real gains would need a faster rasteriser (VMX, batching) or a
     * faster dynarec.  We keep the scheduler's default placement. */

	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] calling emu_setup\n");
    if (emu_setup() != 0) {
        pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] emu_setup FAILED\n");
        emu_teardown();
        return false;
    }

    /* Publish PSX memory descriptors (main RAM, scratchpad, BIOS) to
     * the frontend.  Done after EmuInit so psxM_2 / psxH_2 / psxR_2
     * are all live.  Required for RetroAchievements to see the full
     * PSX bus address space — without it the frontend skips the
     * scratchpad region with "WRAM buffer too small". */
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] calling set_retro_memmap\n");
    set_retro_memmap();

    /* Discard any timings accumulated during boot/BIOS so the [PERF]
     * report only reflects steady-state gameplay frames. */
	pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] calling perf_init\n");
    perf_init();

    emu_running = true;
    pcsxr_log(RETRO_LOG_DEBUG,"[PCSXR-LR] retro_load_game: init complete, ready\n");
    return true;
}

/* [Salvia, core en DLL] Obligatoria en la API de libretro aunque no se use: la
 * DLL exporta las 25 retro_* por ordinal (libretro\coredll\libretro_core.def de
 * Salvia), y sin ella no enlaza.  Sin contenidos especiales: siempre false. */
bool retro_load_game_special(unsigned game_type, const struct retro_game_info *info, size_t num_info) {
    (void)game_type; (void)info; (void)num_info;
    return false;
}

void retro_unload_game(void) {
    if (!emu_running)
        return;

    emu_running = false;
    /* La base de datos por juego vuelve a "sin override": el siguiente juego
     * tiene que partir de las opciones tal cual, y el modo BIOS-only no pasa
     * por game_db_apply() porque se salta CheckCdrom. */
    g_db_analog_pct = -1;
    check_analog_saturation();
    g_db_guncon_ratiox100 = -1;
    check_guncon_calibration();
    /* [2026-10-30] SwanStation HW: retirar nuestra textura del frontend ANTES
     * de soltarla (si no, su quad muestrearia memoria muerta en el menu). */
    if (duck_hw_enabled && environ_cb) {
        struct salvia_d3d_texture t;
        t.texture = NULL;
        t.width   = 0;
        t.height  = 0;
        environ_cb(RETRO_ENVIRONMENT_SALVIA_SET_D3D_TEXTURE, &t);
        duck_hw_release_output();
    }
    emu_teardown();
}

#if PCSXR_DIAG_INSTRUMENTATION
/* === [RR-PERSEC] timing por seccion (gated PCSXR_DIAG_INSTRUMENTATION) ===
 * Versiones envueltas de DIAG_SET_RR_SEC que ademas acumulan tiempo wall
 * en cada seccion.  Permite que [RR-SLOW] muestre breakdown por seccion
 * en lugar de solo "ultima seccion al salir".  Coste cero en release. */
static LARGE_INTEGER g_rr_sec_last_change = {0};
static int           g_rr_current_section = RR_SEC_OUT_OF_RUN;
static uint64_t      g_rr_sec_us[9] = {0};
static LARGE_INTEGER g_rr_perf_freq = {0};

static inline void rr_account_section(int new_sec) {
    LARGE_INTEGER now;
    uint64_t delta_us;
    if (g_rr_perf_freq.QuadPart == 0) QueryPerformanceFrequency(&g_rr_perf_freq);
    QueryPerformanceCounter(&now);
    if (g_rr_sec_last_change.QuadPart != 0 &&
        g_rr_current_section >= 0 && g_rr_current_section < 9) {
        delta_us = (uint64_t)((now.QuadPart - g_rr_sec_last_change.QuadPart)
                             * 1000000LL / g_rr_perf_freq.QuadPart);
        g_rr_sec_us[g_rr_current_section] += delta_us;
    }
    g_rr_current_section = new_sec;
    g_rr_sec_last_change = now;
    retro_run_section = new_sec;
}

#define RR_SET_SEC(sec) rr_account_section(sec)
#else
/* En release, RR_SET_SEC degenera a DIAG_SET_RR_SEC (que tambien es
 * no-op si PCSXR_DIAG_INSTRUMENTATION=0 en gpu.h).  Cero overhead. */
#define RR_SET_SEC(sec) DIAG_SET_RR_SEC(sec)
#endif

void retro_run(void) {
#if PCSXR_DIAG_INSTRUMENTATION
    /* === [RR-HEARTBEAT] instrumentacion diagnostico ===
     * Gateado tras PCSXR_DIAG_INSTRUMENTATION.  En release nada de
     * esto compila — coste cero. */
    LARGE_INTEGER rr_t_entry;
    /* Resetear contadores por seccion para este frame */
    {
        int i;
        for (i = 0; i < 9; i++) g_rr_sec_us[i] = 0;
    }
    {
        extern LARGE_INTEGER g_rr_last_exit;
        static LARGE_INTEGER s_rr_freq = {0};
        static LARGE_INTEGER s_rr_window_start = {0};
        static uint32_t s_rr_entry_count = 0;
        static uint32_t s_rr_total_calls = 0;
        const uint32_t  RR_LOG_EVERY = 60;
        const uint32_t  RR_GAP_WARN_MS = 100;

        if (s_rr_freq.QuadPart == 0)
            QueryPerformanceFrequency(&s_rr_freq);
        QueryPerformanceCounter(&rr_t_entry);

        if (g_rr_last_exit.QuadPart != 0) {
            uint64_t gap_us = (uint64_t)((rr_t_entry.QuadPart - g_rr_last_exit.QuadPart)
                                        * 1000000LL / s_rr_freq.QuadPart);
            if (gap_us >= RR_GAP_WARN_MS * 1000ULL) {
                pcsxr_log(RETRO_LOG_DEBUG,
                    "[RR-GAP] frontend gap=%u ms (call %u; >%u ms means Salvia held off the next retro_run)\n",
                    (unsigned)(gap_us / 1000ULL),
                    (unsigned)s_rr_total_calls,
                    (unsigned)RR_GAP_WARN_MS);
            }
        }
        s_rr_total_calls++;
        s_rr_entry_count++;

        if (s_rr_window_start.QuadPart == 0)
            s_rr_window_start = rr_t_entry;
        if (s_rr_entry_count >= RR_LOG_EVERY) {
            uint64_t window_us = (uint64_t)((rr_t_entry.QuadPart - s_rr_window_start.QuadPart)
                                           * 1000000LL / s_rr_freq.QuadPart);
            pcsxr_log(RETRO_LOG_DEBUG,
                "[RR-HEARTBEAT] %u entries in %u ms wall (avg %u ms/call) | total=%u\n",
                (unsigned)s_rr_entry_count,
                (unsigned)(window_us / 1000ULL),
                window_us ? (unsigned)(window_us / s_rr_entry_count / 1000ULL) : 0u,
                (unsigned)s_rr_total_calls);
            s_rr_entry_count  = 0;
            s_rr_window_start = rr_t_entry;
        }
    }
#endif /* PCSXR_DIAG_INSTRUMENTATION */

    /* Marca la fase actual de retro_run para el GPU watchdog (cuando
     * PCSXR_DIAG_INSTRUMENTATION=1 en gpu.h).  Si la macro esta ON,
     * RR_SET_SEC acumula tiempo por seccion para [RR-SLOW]; si esta
     * OFF, degenera a DIAG_SET_RR_SEC (tambien no-op). */
    RR_SET_SEC(RR_SEC_ENTRY);

    if (!emu_running) {
        if (video_cb)
            video_cb(NULL, display_width, display_height, 0);
        RR_SET_SEC(RR_SEC_OUT_OF_RUN);
        return;
    }

#if PCSXR_PERF_ENABLED
    LARGE_INTEGER t_start, t_after_sync, t_after_exec, t_after_vid, t_end;
    QueryPerformanceCounter(&t_start);

    /* gap = time the frontend spent between the previous retro_run's
     * return and our entry now (present, OSD, shaders, audio mixer...). */
    if (perf_last_frame_end.QuadPart != 0)
        perf_acc_gap += perf_us(perf_last_frame_end, t_start);
    if (perf_frame_count == 0)
        perf_window_start = t_start;

    /* Record which logical core retro_run is currently scheduled on
     * (bitfield across the [PERF] window) so we can verify the
     * XSetThreadProcessor pin from retro_load_game took effect. */
    {
        DWORD core = GetCurrentProcessorNumber();
        if (core < 32) perf_core_mask |= (1u << core);
    }
#endif

    /* Hot-reload of frontend variables */
    {
        bool updated = false;
        if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated) {
            check_pixel_format();
            check_game_fixes();
            check_gpu_busy_model();
            check_analog_saturation();
            check_guncon_calibration();
        }
    }

    /* Auto-frameskip: capturar si esta iter esta skipeando (decisicion tomada
     * en la iter anterior).  bSkipNextFrame se seteo abajo en la iter
     * pasada via GPU_setSkipNextFrame, asi que primTableSkip ya esta activo
     * para cuando psxCpu->Execute() arranque y se procesen los GP0. */
    int was_skipping_this_frame = s_skipping_this_frame;
    LARGE_INTEGER t_af_start;
    if (g_auto_frameskip) {
        QueryPerformanceCounter(&t_af_start);
        /* Lazy-init del budget la primera vez (depende de Config.PsxType
         * que retro_load_game ya tiene fijado).  +5% margen para no
         * toggle-spam en frames ligeramente sobre budget. */
        if (s_frame_budget_ticks == 0) {
            LARGE_INTEGER freq;
            QueryPerformanceFrequency(&freq);
            uint64_t budget_us = (Config.PsxType == PSX_TYPE_PAL) ? 20000 : 16667;
            budget_us += budget_us / 20;   /* +5% */
            s_frame_budget_ticks = (int64_t)((budget_us * (uint64_t)freq.QuadPart) / 1000000ull);
        }
    } else if (was_skipping_this_frame) {
        /* Auto-frameskip se acaba de desactivar; limpiar el flag para que
         * el GPU thread vuelva a render normal en proximas iters. */
        GPU_setSkipNextFrame(0);
        s_skipping_this_frame = 0;
        was_skipping_this_frame = 0;
    }

    RR_SET_SEC(RR_SEC_INPUT_POLL);
    poll_libretro_input();

    /* [2026-10-30] L3 + R3 arma el volcado del renderizador SwanStation HW
     * del frame siguiente (comandos de GPU al log + VRAM antes/despues en
     * BMP), como el volcado de texturas de xbox64.  Solo en el flanco: con
     * los dos sticks pulsados no se vuelca en cada frame.  Depende de que
     * Salvia mapee L3/R3 a RETRO_DEVICE_ID_JOYPAD_L3/R3 en el puerto 0. */
    if (duck_hw_enabled && input_state_cb)
    {
        static int s_l3r3_prev = 0;
        const uint32_t jm = read_joypad_mask(0);
        const int now = ((jm & (1u << RETRO_DEVICE_ID_JOYPAD_L3)) &&
                         (jm & (1u << RETRO_DEVICE_ID_JOYPAD_R3))) ? 1 : 0;
        if (now && !s_l3r3_prev)
            duck_hw_arm_dump();
        s_l3r3_prev = now;
    }
#if PCSXR_PERF_ENABLED
    QueryPerformanceCounter(&t_after_sync);
    perf_acc_sync += perf_us(t_start, t_after_sync);
#endif

    /* Run the emulator for one frame.  The CPU loop (interpreter or
     * dynarec) returns when EmuUpdate sets frame_done at VBlank.
     *
     * gpu_wait_ticks es un contador en libpcsxcore/gpu.c que acumula
     * los QueryPerformanceCounter ticks que la CPU emulada paso bloqueada
     * dentro de WaitForGpuThread esperando a que el GPU helper thread
     * (core 4) vacie su ring.  Lo reseteamos a 0 SIEMPRE (no solo bajo
     * PCSXR_PERF_ENABLED) porque el auto-frameskip lo lee abajo para
     * decidir si el cuello del frame es el GPU thread (skipear ayuda)
     * o el dynarec (skipear no ayuda y solo causa flicker). */
    gpu_wait_ticks = 0;
    frame_done = 0;
    /* [2026-10-30] SwanStation HW: a partir de aqui el trabajo de GPU dibuja
     * con el device de Salvia; duck_hw_frame_end se lo devuelve abajo.
     * [2026-10-31] Con hilo de GPU (Xbox) el device tiene que estar en este
     * hilo: gpuSync lo recupera si lo tenia el hilo de GPU (no deberia, ya se
     * recupero al final del frame anterior; con el ring vacio no cuesta nada). */
    if (duck_hw_enabled)
        gpuSync();
    duck_hw_frame_begin();
    RR_SET_SEC(RR_SEC_CPU_EXEC);
#if PCSXR_DIAG_INSTRUMENTATION
    diag_trace_mark(DIAG_TR_RUN_IN);
#endif
    psxCpu->Execute();
#if PCSXR_PERF_ENABLED
    QueryPerformanceCounter(&t_after_exec);
    perf_acc_exec     += perf_us(t_after_sync, t_after_exec);
    perf_acc_gpu_wait += (uint64_t)(gpu_wait_ticks * 1000000ll / perf_freq.QuadPart);
#endif

    RR_SET_SEC(RR_SEC_AUTOSKIP);

    /* Auto-frameskip: decision basada en (a) el exceso sobre el budget
     * y (b) la fraccion de ese exceso que se debe a esperas al GPU.
     *
     * Reglas:
     *  - Cap consecutivo: si esta iter ya estaba skipeando, NO encadenar
     *    otro skip (evita stuttering visible).
     *  - Solo skipear si el exceso sobre el budget proviene mayoritaria-
     *    mente del GPU thread.  Skipear ataca el GPU (primTableSkip salta
     *    rasterizacion + gate de BlitScreen32) pero NO el dynarec PPC ni
     *    el GTE en C — esos siguen corriendo igual.  Si el cuello es el
     *    dynarec, skipear seria perdida (flicker de stipple) sin ganancia
     *    (el frame seguiria siendo igual de lento).
     *
     *  Heuristica concreta: skip si gpu_wait >= 50% del exceso sobre
     *  budget.  El 50% es conservador — mejor no skipear que skipear sin
     *  ganancia clara.  Tras el skip, gpu_wait baja a casi 0 en ese frame,
     *  asi que el ahorro real es ~gpu_wait del frame anterior. */
    if (g_auto_frameskip) {
        LARGE_INTEGER t_af_end;
        QueryPerformanceCounter(&t_af_end);
        int64_t elapsed   = t_af_end.QuadPart - t_af_start.QuadPart;
        int64_t over      = elapsed - s_frame_budget_ticks;
        int64_t gpu_wait  = (int64_t)gpu_wait_ticks;

        int next_skip = 0;
        if (!was_skipping_this_frame && over > 0) {
            /* gpu_wait_ticks acumula sobre el frame entero (incluye el
             * wait que disparo el VBlank al final).  Si gpu_wait >= 50%
             * del exceso, asumimos que skipear va a recuperar la mayor
             * parte de ese tiempo.  Sino, el cuello es el dynarec y
             * skipear no ayudaria. */
            if (gpu_wait * 2 >= over)
                next_skip = 1;
        }
        if (next_skip != s_skipping_this_frame)
            GPU_setSkipNextFrame(next_skip);
        s_skipping_this_frame = next_skip;
    }

    /* Send video frame to frontend.
     *  - Frame skipeado: video_cb(NULL) -> el frontend duplica el ultimo,
     *    nos ahorramos el envio.
     *  - Frame normal: video_cb(pPsxScreen) tal cual. */
    RR_SET_SEC(RR_SEC_VIDEO_CB);
    if (duck_hw_enabled) {
        /* [2026-10-30] SwanStation HW: devolver el device al frontend y
         * entregarle la textura.  Si cambio de tamano se le vuelve a dar
         * (env 30003): su quad la muestrea entera.  Sin imagen nueva
         * (frameskip, sin VSync en este frame) -> NULL = repetir. */
        void *tex = NULL;
        unsigned tw = 0, th = 0;
        int changed = 0;
        int ready;
        /* [2026-10-31] Hilo de GPU: esperar a que termine lo encolado y
         * recuperar el device antes de cerrar el frame y devolverselo a
         * Salvia (ver "HILO DE GPU CON EL RENDERIZADOR HARDWARE" en
         * libpcsxcore/gpu.c).  Sin hilo es un no-op. */
        gpuSync();
        duck_hw_frame_end();
        ready = duck_hw_take_frame(&tex, &tw, &th, &changed);
        if (changed && tex && environ_cb) {
            struct salvia_d3d_texture t;
            t.texture = tex;
            t.width   = tw;
            t.height  = th;
            if (!environ_cb(RETRO_ENVIRONMENT_SALVIA_SET_D3D_TEXTURE, &t))
                pcsxr_log(RETRO_LOG_ERROR, "[DUCK-HW] el frontend no acepta la textura (env %d)\n",
                          RETRO_ENVIRONMENT_SALVIA_SET_D3D_TEXTURE);
        }
        if (video_cb)
            video_cb((ready && tex) ? RETRO_HW_FRAME_BUFFER_VALID : NULL, tw ? tw : (unsigned)display_width,
                     th ? th : (unsigned)display_height, 0);
    } else if (was_skipping_this_frame) {
        if (video_cb)
            video_cb(NULL, display_width, display_height, 0);
    } else if (video_cb) {
        if (pPsxScreen)
            video_cb(pPsxScreen, display_width, display_height, g_pPitch);
    }
#if PCSXR_PERF_ENABLED
    QueryPerformanceCounter(&t_after_vid);
    perf_acc_vid += perf_us(t_after_exec, t_after_vid);
#endif

    /* Audio: ya no hay drenado aqui.  El SPU cycle-driven invoca
     * audio_batch_cb directamente desde SoundFeedStreamData (~12 veces
     * por frame NTSC).  El frontend (Salvia) tiene su propio buffer
     * con WriteBlocking, que provee backpressure si el dispositivo de
     * salida va lento. */

#if PCSXR_PERF_ENABLED
    RR_SET_SEC(RR_SEC_PERF_DUMP);
    QueryPerformanceCounter(&t_end);
    /* perf_acc_aud queda como diferencia minima (sin drenado real) — la
     * mantenemos por compat con el dump. */
    perf_acc_aud      += perf_us(t_after_vid, t_end);
    perf_last_frame_end = t_end;
    perf_frame_count++;

    if (perf_frame_count >= PERF_WINDOW_FRAMES)
        perf_dump(t_end);
#endif

    /* Mark exit phase para watchdog GPU.  Si DIAG_INSTRUMENTATION
     * esta ON, RR_SET_SEC tambien acumula tiempo para el dump
     * [RR-SLOW] del bloque diagnostico que sigue. */
    RR_SET_SEC(RR_SEC_OUT_OF_RUN);

#if PCSXR_DIAG_INSTRUMENTATION
    /* === [RR-SLOW] desglose por seccion (gated DIAG) === */
    {
        extern LARGE_INTEGER g_rr_last_exit;
        const uint32_t RR_FRAME_WARN_MS = 100;
        const uint32_t RR_PERSEC_REPORT_MS = 20;  /* loguear secciones >=20 ms */
        uint64_t frame_us = 0;
        int i;

        for (i = 0; i < 9; i++) frame_us += g_rr_sec_us[i];

        if (frame_us >= RR_FRAME_WARN_MS * 1000ULL) {
            pcsxr_log(RETRO_LOG_DEBUG,
                "[RR-SLOW] frame_dur=%u ms wall, breakdown by section:\n",
                (unsigned)(frame_us / 1000ULL));
            for (i = 0; i < 9; i++) {
                uint64_t sec_us = g_rr_sec_us[i];
                const char *sec_name;
                if (sec_us < RR_PERSEC_REPORT_MS * 1000ULL) continue;
                switch (i) {
                    case RR_SEC_ENTRY:       sec_name = "ENTRY";       break;
                    case RR_SEC_INPUT_POLL:  sec_name = "INPUT_POLL";  break;
                    case RR_SEC_CPU_EXEC:    sec_name = "CPU_EXEC";    break;
                    case RR_SEC_AUTOSKIP:    sec_name = "AUTOSKIP";    break;
                    case RR_SEC_VIDEO_CB:    sec_name = "VIDEO_CB";    break;
                    case RR_SEC_PERF_DUMP:   sec_name = "PERF_DUMP";   break;
                    case RR_SEC_OUT_OF_RUN:  sec_name = "OUT_OF_RUN";  break;
                    default:                 sec_name = "?";           break;
                }
                pcsxr_log(RETRO_LOG_DEBUG,
                    "[RR-SLOW]   %-12s = %u ms (%u%%)\n",
                    sec_name,
                    (unsigned)(sec_us / 1000ULL),
                    frame_us ? (unsigned)((sec_us * 100ULL) / frame_us) : 0u);
            }
        }

        /* === [RR-PERF] media por frame de la ventana (1 linea/segundo) ===
         * [RR-SLOW] solo dispara por encima de 100 ms, asi que no ve el caso
         * "el core se pasa un poco del budget todos los frames" -- que es
         * exactamente lo que hace que el frontend caiga de 60 a 55 fps.
         *
         * Lectura, con budget NTSC = 16,6 ms:
         *   exec ~= budget y gpu_wait ~= exec  -> el cuello es el HILO GPU
         *       (rasterizado Unai).  El frameskip automatico ataca esto.
         *   exec ~= budget y gpu_wait ~= 0     -> el cuello es el DYNAREC/GTE.
         *       El frameskip NO ayuda; la unica palanca es que el juego haga
         *       menos trabajo (pcsxr360_gpu_busy=ring lo consigue frenandolo).
         *   over = frames de la ventana que se pasaron del budget. */
        {
            static uint64_t s_acc_exec_us = 0;
            static uint64_t s_acc_wait_us = 0;
            static uint64_t s_acc_vid_us  = 0;
            static uint32_t s_acc_frames  = 0;
            static uint32_t s_acc_over    = 0;
            static uint64_t s_last_thr_ticks = 0;
            static uint32_t s_last_drains    = 0;
            static uint64_t s_last_exec_ticks = 0;
            static uint64_t s_last_push_ticks = 0;
            uint64_t thr_us = 0;
            uint32_t drains = 0;
            uint64_t wait_us = 0;
            uint64_t budget_us = (Config.PsxType == PSX_TYPE_PAL) ? 20000 : 16667;
            /* OJO: frame_us incluye OUT_OF_RUN, que es el gap del FRONTEND
             * (present, shaders, audio, menu).  Con el frontend paceando a
             * 60 Hz, frame_us ~= 16,6 ms SIEMPRE y no dice nada.  Lo que
             * queremos es solo el trabajo del CORE. */
            uint64_t core_us = (frame_us > g_rr_sec_us[RR_SEC_OUT_OF_RUN])
                             ? frame_us - g_rr_sec_us[RR_SEC_OUT_OF_RUN] : 0;

            if (g_rr_perf_freq.QuadPart > 0)
                wait_us = (uint64_t)gpu_wait_ticks * 1000000ULL
                        / (uint64_t)g_rr_perf_freq.QuadPart;

            s_acc_exec_us += g_rr_sec_us[RR_SEC_CPU_EXEC];
            s_acc_vid_us  += g_rr_sec_us[RR_SEC_VIDEO_CB];
            s_acc_wait_us += wait_us;
            if (core_us > budget_us) s_acc_over++;
            if (++s_acc_frames >= 60) {
                /* Delta de la ventana para el hilo GPU: es un contador
                 * acumulado que escribe OTRO hilo, asi que se lee una vez
                 * y se resta el valor de la ventana anterior. */
                uint64_t thr_now  = diag_gpu_thread_busy_ticks;
                uint64_t exec_now = diag_gpu_busy_exec_ticks;
                uint64_t push_now = diag_push_spin_ticks;
                uint32_t drn_now  = diag_gpu_drain_waits;
                uint64_t thrx_us = 0, push_us = 0;
                if (g_rr_perf_freq.QuadPart > 0) {
                    thr_us  = (thr_now  - s_last_thr_ticks)  * 1000000ULL
                            / (uint64_t)g_rr_perf_freq.QuadPart;
                    thrx_us = (exec_now - s_last_exec_ticks) * 1000000ULL
                            / (uint64_t)g_rr_perf_freq.QuadPart;
                    push_us = (push_now - s_last_push_ticks) * 1000000ULL
                            / (uint64_t)g_rr_perf_freq.QuadPart;
                }
                drains = drn_now - s_last_drains;
                s_last_thr_ticks  = thr_now;
                s_last_exec_ticks = exec_now;
                s_last_push_ticks = push_now;
                s_last_drains     = drn_now;

                /* DOS llamadas separadas: un solo pcsxr_log con '\n' embebido
                 * sale entrelazado y corrupto en el log del frontend. */
                pcsxr_log(RETRO_LOG_DEBUG,
                    "[RR-PERF] avg/frame exec=%u.%02u ms (gpu_wait=%u.%02u) "
                    "vid=%u.%02u | gpu_thr=%u.%02u (dexec=%u.%02u)\n",
                    (unsigned)(s_acc_exec_us / 60 / 1000),
                    (unsigned)((s_acc_exec_us / 60 / 10) % 100),
                    (unsigned)(s_acc_wait_us / 60 / 1000),
                    (unsigned)((s_acc_wait_us / 60 / 10) % 100),
                    (unsigned)(s_acc_vid_us / 60 / 1000),
                    (unsigned)((s_acc_vid_us / 60 / 10) % 100),
                    (unsigned)(thr_us / 60 / 1000),
                    (unsigned)((thr_us / 60 / 10) % 100),
                    (unsigned)(thrx_us / 60 / 1000),
                    (unsigned)((thrx_us / 60 / 10) % 100));
                pcsxr_log(RETRO_LOG_DEBUG,
                    "[RR-PERF2] push=%u.%02u pend=%u drains=%u "
                    "| over_budget=%u/60\n",
                    (unsigned)(push_us / 60 / 1000),
                    (unsigned)((push_us / 60 / 10) % 100),
                    (unsigned)diag_lace_pend_words,
                    (unsigned)(drains / 60),
                    (unsigned)s_acc_over);

                /* Que comando GP1 se come el drain bloqueante.  El plugin no
                 * tiene case 0x01 ni 0x02, asi que si sale 01 es un no-op
                 * puro pagando un drain completo. */
                {
                    char gp1[128];
                    int  n = 0, i;
                    gp1[0] = '\0';
                    for (i = 0; i < 32; i++) {
                        if (diag_gp1_drain_cmd[i] && n < 100) {
                            n += sprintf(gp1 + n, " %02x=%u",
                                         i, (unsigned)(diag_gp1_drain_cmd[i] / 60));
                            diag_gp1_drain_cmd[i] = 0;
                        }
                    }
                    pcsxr_log(RETRO_LOG_DEBUG,
                        "[GP1-DRAIN] bloqueantes/frame por cmd:%s"
                        " | GP1 diferidos/frame=%u\n", gp1,
                        (unsigned)(diag_gp1_04_defer / 60));
                    diag_gp1_04_defer = 0;
                }

                /* free     = vblanks con el ring ya vacio (nada que esperar).
                 * disp_alt = cambios de origen de display; 30 de 60 = el juego
                 *            hace flip cada dos vblanks (doble bufer, 30 Hz).
                 *            0 = NO hace flip: o es de un solo bufer, o su
                 *            maquina de estados esta parada.
                 * El `partial`/`full` que habia aqui era invalido y se ha
                 * quitado: ver el comentario de gpuUpdateLace en gpu.c.
                 *
                 * [DISP] responde a las tres preguntas que disp_alt=0 deja
                 * abiertas cuando la pantalla sale negra con el juego vivo:
                 * esta el display APAGADO (GP1 0x03), es el modo 0x0
                 * (resolucion sin fijar), o dibuja con un offset que lo saca
                 * del rectangulo visible.  Solo es de fiar con free=60: esos
                 * campos los escribe el consumidor (ver PEOPS_GPUdiagDisplayRect). */
                pcsxr_log(RETRO_LOG_DEBUG,
                    "[SCANOUT] free=%u disp_alt=%u (de 60)\n",
                    (unsigned)diag_scanout_free,
                    (unsigned)diag_disp_alt);
                {
                    unsigned long dmode = 0, ddraw = 0, dpos;
                    int           doff  = 0;
                    unsigned int  vnz = 0, vtot = 0;
                    int           gun_y = 0, gun_vres = 0;
                    int           gun_x0 = 0, gun_hspan = 0;
                    dpos = PEOPS_GPUdiagDisplayRect(&dmode, &ddraw, &doff);
                    PEOPS_GPUdiagVramStats(&vnz, &vtot);
                    PEOPS_GPUgetScreenInfo(&gun_y, &gun_vres);
                    PEOPS_GPUgetHRange(&gun_x0, &gun_hspan);
                    /* OJO con drawoff: sale de PSXDisplay.DrawOffset, que
                     * escribe cmdDrawOffset() en prim.c, o sea el rasterizador
                     * de PEOPS.  Con el renderer Unai ese handler no corre y el
                     * campo se queda en 0,0 SIEMPRE.  No sirve para comparar
                     * renderers; solo vale dentro de una misma eleccion.
                     * vram = pixeles no negros / muestreados del rectangulo
                     * visible (ver PEOPS_GPUdiagVramStats): 0 = el rasterizador
                     * no esta dejando nada donde se mira. */
                    pcsxr_log(RETRO_LOG_DEBUG,
                        "[DISP] pos=%u,%u mode=%ux%u drawoff=%d,%d disabled=%d"
                        " vram=%u/%u gun=y%+d,vres%d raw=%d,%d pos=%d,%d hx=%d+%d\n",
                        (unsigned)(dpos >> 16), (unsigned)(dpos & 0xffff),
                        (unsigned)(dmode >> 16), (unsigned)(dmode & 0xffff),
                        (int)(short)(ddraw >> 16), (int)(short)(ddraw & 0xffff),
                        doff, vnz, vtot, gun_y, gun_vres,
                        g_diag_gun_raw_x, g_diag_gun_raw_y,
                        libretro_gun_absx[0], libretro_gun_absy[0],
                        gun_x0, gun_hspan);
                }
                diag_scanout_free = 0;
                diag_disp_alt     = 0;

                /* Quien se come el rasterizado.  Cuando el techo es el
                 * rasterizador (F1'99: gpu_thr ~5 ms de media, 10 en el frame
                 * pesado) esto dice si hay un comando GP0 dominante al que
                 * atacar o si el coste esta repartido. */
                gpuDumpCmdHist();

                /* --- Armado de la traza temporal ---------------------------
                 * NO armar en el primer frame fuera de presupuesto: los
                 * primeros frames tras la carga ya se pasan, y la traza
                 * (one-shot) se gastaba en la pantalla de arranque.
                 *
                 * El disparo es el TRABAJO DEL RASTERIZADOR, no el
                 * presupuesto: en el menu de NFS3 gpu_thr son 8,3 ms/frame y
                 * en la carga 0,00, asi que separa limpio.  over_budget no
                 * sirve de gatillo porque exec promedia 16,4 ms, justo en el
                 * filo de los 16,667. */
                {
                    static uint32_t s_perf_windows = 0;
                    s_perf_windows++;
                    if (s_perf_windows >= 10 && (thr_us / 60) >= 6000)
                        diag_trace_arm();
                }
                s_acc_exec_us = s_acc_wait_us = s_acc_vid_us = 0;
                s_acc_frames = s_acc_over = 0;
                diag_lace_pend_words = 0;   /* es un MAXIMO: reset por ventana */
            }
        }
        {
            LARGE_INTEGER rr_t_exit;
            QueryPerformanceCounter(&rr_t_exit);
            diag_trace_mark(DIAG_TR_RUN_OUT);
            g_rr_last_exit = rr_t_exit;
        }
    }
#endif /* PCSXR_DIAG_INSTRUMENTATION */
}

#if PCSXR_DIAG_INSTRUMENTATION
/* [RR-HEARTBEAT] timestamp de salida del ultimo retro_run, leido por
 * la siguiente entrada para calcular el gap del frontend. */
LARGE_INTEGER g_rr_last_exit = {0};
#endif

void retro_reset(void) {
    /* Tras el reset el ring y su contenido ya no significan nada: aplicar un
     * GP1 encolado pondria un modo de stream arbitrario. */
    gpuDiscardDeferred();
    EmuReset();
}

/* ======================================================================
 * CHEATS  (motor GameShark interno de PCSX-R; ApplyCheats() ya se llama por
 * frame en EmuUpdate()).  El frontend hace retro_cheat_reset() y luego un
 * retro_cheat_set() por cada cheat habilitado.
 * ====================================================================== */
void retro_cheat_reset(void) {
    ClearAllCheats();
}

void retro_cheat_set(unsigned index, bool enabled, const char *code) {
    (void)index;
    if (!code || !code[0])
        return;

    /* Los .cht de libretro-database (PSX/GameShark) separan CADA token con '+' y sin
     * espacios: "D002D51C+023A+8002D51E+1000".  AddCheat() en cambio espera lineas
     * "DIRECCION VALOR" (sscanf "%x %x"; parte por '\n' y MODIFICA el buffer).  Aqui
     * tokenizamos por cualquier separador (+, espacio, ;, salto) y reemitimos
     * emparejando: token impar = direccion, token par = valor -> "DIR VAL\n...". */
    char buf[2048];
    size_t o = 0;
    int    inLine = 0;         /* 0 = esperamos direccion, 1 = esperamos valor */
    size_t i = 0;

    while (code[i] && o < sizeof(buf) - 2) {
        /* saltar separadores */
        while (code[i] == '+' || code[i] == ' ' || code[i] == '\t' ||
               code[i] == '\n' || code[i] == '\r' || code[i] == ';')
            i++;
        if (!code[i])
            break;

        if (inLine)     buf[o++] = ' ';    /* separa direccion y valor */
        else if (o > 0) buf[o++] = '\n';   /* cierra la linea anterior */

        while (code[i] && code[i] != '+' && code[i] != ' ' && code[i] != '\t' &&
               code[i] != '\n' && code[i] != '\r' && code[i] != ';' && o < sizeof(buf) - 2)
            buf[o++] = code[i++];

        inLine ^= 1;
    }
    buf[o] = '\0';

    /* AddCheat anade el cheat con Enabled=0 y devuelve 0 si parseo algun codigo
     * valido; fijamos su estado segun 'enabled'. */
    if (AddCheat("", buf) == 0 && NumCheats > 0)
        Cheats[NumCheats - 1].Enabled = enabled ? 1 : 0;
}

unsigned retro_get_region(void) {
    return (Config.PsxType == PSX_TYPE_PAL) ? RETRO_REGION_PAL : RETRO_REGION_NTSC;
}

/* ======================================================================
 * SAVE STATES
 * ====================================================================== */

/*
 * Savestate buffer sizing (worst-case, uncompressed):
 *   header (37) + thumb 128*96*3 (36864)
 *   + psxM_2 2 MiB (0x00200000)
 *   + psxR_2 512 KiB (0x00080000)
 *   + psxH_2 64 KiB  (0x00010000)
 *   + psxRegs (~8.5 KiB — ICache included)
 *   + GPUFreeze_t (1 MiB VRAM + header)
 *   + SPU size(4) + SPUFreeze_t (cSPURam 0x80000 + cSPUPort + xa) + SPUOSSFreeze_t (s_chan[MAXCHAN])
 *   + sio/cdr/hw/rcnt/mdec (< 32 KiB)
 * Sum ~4.3 MiB.  8 MiB gives comfortable headroom for any future struct
 * growth (cdr, SPU channel counts, GPU plugin versions).  The frontend
 * handles persistence — no disk I/O from the library.
 */
#define SAVESTATE_MAX_SIZE (8 * 1024 * 1024)

size_t retro_serialize_size(void) {
    return SAVESTATE_MAX_SIZE;
}

bool retro_serialize(void *data, size_t size) {
    if (!data || size == 0) return false;
    size_t used = 0;
    if (SaveStateMem(data, size, &used) != 0) return false;
    /* Zero the tail so hashes/compression of the returned buffer are
     * deterministic — not required by libretro but cheap and useful. */
    if (used < size)
        memset((uint8_t*)data + used, 0, size - used);
    return true;
}

bool retro_unserialize(const void *data, size_t size) {
    if (!data || size == 0) return false;
    /* Igual que en retro_reset: el estado cargado trae su propia VRAM. */
    gpuDiscardDeferred();
    return (LoadStateMem(data, size) == 0);
}

/* ======================================================================
 * MEMORY ACCESS
 *
 * Two libretro memory regions are exposed:
 *
 *   RETRO_MEMORY_SYSTEM_RAM (0x200000 / 2 MiB)
 *     The PSX main RAM (psxM_2).  Used by RetroAchievements and the
 *     frontend's cheat / state inspectors.  See also the descriptors
 *     published in set_retro_memmap() below — those expose the rest
 *     of the PSX bus address space (scratchpad at 0x1F800000, BIOS
 *     ROM at 0x1FC00000).  Without those descriptors the frontend
 *     falls back to assuming WRAM and scratchpad are contiguous in
 *     the SYSTEM_RAM buffer, which hits the
 *
 *         "WRAM buffer too small: need 2098176, have 2097152"
 *
 *     warning in rcheevos and disables the scratchpad portion of
 *     the PSX memory map.
 *
 *   RETRO_MEMORY_SAVE_RAM (MCD_SIZE / 128 KiB)
 *     Memory-card slot 1 (Mcd1Data).  Frontends that auto-snapshot
 *     SAVE_RAM (e.g. RetroArch's "Save SaveRAM" feature, the
 *     achievement runtime's per-game save state) use this rather
 *     than reaching into the PSX bus.  Mirrors pcsx_rearmed's
 *     handling.
 * ====================================================================== */

void *retro_get_memory_data(unsigned id) {
    switch (id) {
        case RETRO_MEMORY_SYSTEM_RAM:
            return psxM_2;
        case RETRO_MEMORY_SAVE_RAM:
            return Mcd1Data;
        default:
            return NULL;
    }
}

size_t retro_get_memory_size(unsigned id) {
    switch (id) {
        case RETRO_MEMORY_SYSTEM_RAM:
            return 0x200000;
        case RETRO_MEMORY_SAVE_RAM:
            return MCD_SIZE;
        default:
            return 0;
    }
}

/* Publish memory descriptors so the frontend can see the scratchpad
 * and BIOS ROM in addition to the main RAM exposed via
 * RETRO_MEMORY_SYSTEM_RAM.  Pattern mirrors pcsx_rearmed's
 * set_retro_memmap.
 *
 * Each descriptor entry is { flags, ptr, offset, start, select, disconnect, len }:
 *   flags       - RETRO_MEMDESC_SYSTEM_RAM marks the region as RAM
 *                 the frontend may snapshot / inspect.
 *   ptr         - host pointer to the buffer.
 *   offset      - byte offset into ptr where the region starts (0).
 *   start       - address at which the region appears.
 *   select      - address mask used to match addresses to this
 *                 descriptor.  Zero means "simple range match"
 *                 (start..start+len).
 *   disconnect  - bits to clear from a matched address before
 *                 indexing into the buffer (0 — len is power of 2).
 *   len         - region length in bytes.
 *
 * Three regions:
 *   1. Main RAM      psxM_2  @ 0x00000000   (0x200000 = 2 MiB)
 *   2. Scratchpad    psxH_2  @ 0x00200000   (0x000400 = 1 KiB)
 *   3. BIOS ROM      psxR_2  @ 0x1FC00000   (0x080000 = 512 KiB)
 *
 * NOTE on the scratchpad address: rcheevos uses a flat virtual
 * address space when describing PSX memory (consoleinfo.c puts WRAM
 * at 0x000000-0x1FFFFF and scratchpad at 0x200000-0x2003FF).  The
 * Salvia frontend's build_memory_map matches descriptor->start
 * against rcheevos' virtual start_address (not the real bus address
 * 0x1F800000).  So we publish the scratchpad descriptor at virtual
 * 0x00200000 to align with that lookup convention.
 *
 * Other libretro frontends (RetroArch) interpret descriptor->start
 * as the emulated bus address (where pcsx_rearmed publishes
 * scratchpad at 0x1F800000).  This pcsxr-360 fork is built
 * specifically for Salvia, so we adopt Salvia's convention.  If
 * porting to a frontend that expects bus addresses, change the
 * scratchpad descriptor below to start=0x1F800000 + select=0x7ffffc00.
 *
 * BIOS at 0x1FC00000 is published in PSX bus form for completeness;
 * rcheevos doesn't query a BIOS region for PSX so the address
 * convention here doesn't matter for achievements.
 *
 * Called from retro_load_game after EmuInit so all three pointers
 * are valid.  Re-calling on subsequent loads is harmless — pointers
 * don't move once allocated. */
static void set_retro_memmap(void) {
    if (!environ_cb) return;

    static struct retro_memory_descriptor descs[3];
    struct retro_memory_map retromap;

    /* Main RAM: virtual addr 0x00000000 = bus addr 0x00000000 (same
     * for PSX WRAM, no namespace conflict).  Salvia maps WRAM via
     * the SYSTEM_RAM buffer directly so it never reaches this
     * descriptor in practice — kept for frontends that prefer
     * descriptors. */
    descs[0].flags      = RETRO_MEMDESC_SYSTEM_RAM;
    descs[0].ptr        = psxM_2;
    descs[0].offset     = 0;
    descs[0].start      = 0x00000000;
    descs[0].select     = 0;
    descs[0].disconnect = 0;
    descs[0].len        = 0x200000;
    descs[0].addrspace  = NULL;

    /* Scratchpad: published at rcheevos virtual address 0x00200000
     * (the address that comes out of consoleinfo.c's PSX memory map
     * for "Scratchpad RAM").  select=0 + len=0x400 makes Salvia's
     * simple range-match resolve it to psxH_2[0..0x3FF].
     *
     * psxH_2 is 64 KiB total: bytes [0..0x3FF] are scratchpad, the
     * rest is hardware registers — we deliberately don't expose the
     * HW regs as RAM (they have side effects on read). */
    descs[1].flags      = RETRO_MEMDESC_SYSTEM_RAM;
    descs[1].ptr        = psxH_2;
    descs[1].offset     = 0;
    descs[1].start      = 0x00200000;
    descs[1].select     = 0;
    descs[1].disconnect = 0;
    descs[1].len        = 0x000400;
    descs[1].addrspace  = NULL;

    /* BIOS ROM at PSX bus address 0x1FC00000.  Frontends that read
     * descriptors for cheats or save-state augmentation may use it;
     * rcheevos doesn't have a BIOS region for PSX. */
    descs[2].flags      = RETRO_MEMDESC_SYSTEM_RAM;
    descs[2].ptr        = psxR_2;
    descs[2].offset     = 0;
    descs[2].start      = 0x1FC00000;
    descs[2].select     = 0x5ff80000;
    descs[2].disconnect = 0;
    descs[2].len        = 0x080000;
    descs[2].addrspace  = NULL;

    retromap.descriptors     = descs;
    retromap.num_descriptors = sizeof(descs) / sizeof(descs[0]);

    environ_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &retromap);
}

/* ======================================================================
 * LEGACY Sys* / PluginTable SHIMS
 *
 * The PCSX-R core (libpcsxcore, plugins/) was originally built around the
 * standalone-app model: dynamic plugin .dll loading and a Sys* abstraction
 * over the host environment.  In a libretro core none of that adds value
 * — every plugin is statically linked, and there is no host UI to return
 * to.  We keep just enough of those symbols here so the unmodified core
 * keeps compiling and linking.
 *
 * Equivalent code used to live in 360/Xdk/pcsxr/xb_sys.c, which has been
 * removed.  Migrating it here keeps the libretro entry point and its
 * static deps in a single translation unit.
 * ====================================================================== */

extern "C" {

/* ---- Logging ---- */
void SysPrintf(const char *fmt, ...) {
    char msg[512];
    va_list args;
    va_start(args, fmt);
    _vsnprintf(msg, sizeof(msg), fmt, args);
    msg[sizeof(msg) - 1] = '\0';
    va_end(args);
    pcsxr_log(RETRO_LOG_DEBUG,msg);
}

void SysMessage(const char *fmt, ...) {
    char msg[512];
    va_list args;
    va_start(args, fmt);
    _vsnprintf(msg, sizeof(msg), fmt, args);
    msg[sizeof(msg) - 1] = '\0';
    va_end(args);
    pcsxr_log(RETRO_LOG_DEBUG,msg);
}

/* ---- Static plugin "loader" ----
 *
 * libpcsxcore/plugins.c calls SysLoadLibrary("GPU") / SysLoadSym(drv, "GPUinit")
 * to populate function-pointer tables.  We map "library names" to indexes
 * into a static plugins[] table and resolve symbols by name lookup.  No
 * actual DLL loading happens.
 */
PluginTable plugins[] = {
    PLUGIN_SLOT_0,
    PLUGIN_SLOT_1,
    PLUGIN_SLOT_2,
    PLUGIN_SLOT_3,
    PLUGIN_SLOT_4,
    PLUGIN_SLOT_5,
    PLUGIN_SLOT_6,
    PLUGIN_SLOT_7
};

void *SysLoadLibrary(const char *lib) {
    for (int i = 0; i < NUM_PLUGINS; i++) {
        if (plugins[i].lib != NULL && !strcmp(lib, plugins[i].lib))
            return (void*)i;
    }
    return NULL;
}

void *SysLoadSym(void *lib, const char *sym) {
    PluginTable *plugin = plugins + (int)lib;
    for (int i = 0; i < plugin->numSyms; i++) {
        if (plugin->syms[i].sym && !strcmp(sym, plugin->syms[i].sym))
            return plugin->syms[i].pntr;
    }
    return NULL;
}

const char *SysLibError(void) { return NULL; }
void SysCloseLibrary(void *lib) { (void)lib; }

/* ---- Lifecycle / GUI hooks ----
 *
 * SysReset, SysUpdate, SysClose, SysRunGui and ClosePlugins are still
 * referenced by libpcsxcore (debug.c, misc.c, sio.c) and the PPC
 * dynarec (recError).  In libretro the frontend owns the lifecycle:
 *   - SysReset    -> EmuReset (used by recError after a recompiler fault).
 *   - SysUpdate   -> no-op   (frame_done is set directly by EmuUpdate).
 *   - SysClose    -> no-op   (retro_unload_game already calls emu_teardown).
 *   - SysRunGui   -> no-op   (no GUI to return to).
 *   - ClosePlugins-> no-op   (plugin shutdown lives in emu_teardown). */
void SysReset(void) { EmuReset(); }
void SysUpdate(void)    { /* no-op in libretro */ }
void SysClose(void)     { /* no-op in libretro */ }
void SysRunGui(void)    { /* no GUI to return to in libretro */ }
void ClosePlugins(void) { /* handled by emu_teardown() */ }

} /* extern "C" */
