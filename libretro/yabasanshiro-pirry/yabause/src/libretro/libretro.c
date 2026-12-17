#ifndef _MSC_VER
#include <stdbool.h>
#endif
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <math.h>

#if defined(_MSC_VER) && !defined(snprintf)
#define snprintf _snprintf
#endif

#include <sys/stat.h>

#include <libretro.h>

#include <file/file_path.h>
#include <rthreads/rthreads.h>

#include "vdp1.h"
#include "vdp2.h"
#include "peripheral.h"
#include "cdbase.h"
#include "yabause.h"
#include "yui.h"
#include "cheat.h"
#include "sh2drc.h"
#include "sh2core.h"   /* [yabause] MSH2, SH2GetRegisters (BIOS skip) */
#include "threads.h"
#include "yab_perf.h"

#include "cs0.h"
#include "cs2.h"
#include "smpc.h"   /* [yabause] SmpcInternalVars->regionid (yab_apply_region) */

#include "m68kcore.h"
#if !defined(YAB_SOFT_RENDER)
#include "vidogl.h"
#include "ygl.h"
#endif
#include "vidsoft.h"
#if defined(YAB_YGL_RENDER)
#include "ygl_master/vidogl.h"

/* Salvia: Direct3D 9 device of the frontend and the texture handed back to it
   (the same as pcsxr-360 and xbox64; the struct must match src/salvia.cpp) */
#define RETRO_ENVIRONMENT_SALVIA_GET_D3D_DEVICE   30002  /* IDirect3DDevice9 ** */
#define RETRO_ENVIRONMENT_SALVIA_SET_D3D_TEXTURE  30003  /* salvia_d3d_texture * */
struct salvia_d3d_texture
{
   void     *texture;
   unsigned  width;
   unsigned  height;
};

static int ygl_attach(void);
#endif

/* YAB_SOFT_RENDER: build with the software renderer (VIDSoft) only, without
   OpenGL. Each frame is handed to the frontend as an XRGB8888 buffer. Used by
   the Visual Studio 2010 builds (Windows and Xbox 360). */
#if defined(YAB_SOFT_RENDER) && !defined(PERSPECTIVE_CORRECTION)
#define PERSPECTIVE_CORRECTION 0
#endif

yabauseinit_struct yinit;

static char slash = path_default_slash_c();

static char g_save_dir[PATH_MAX];
static char g_system_dir[PATH_MAX];
static char full_path[PATH_MAX];
static char bios_path[PATH_MAX];
static char bup_path[PATH_MAX];

static int game_width  = 320;
static int game_height = 240;
static int game_interlace;

static int current_width;
static int current_height;

static bool renderer_running = false;
static void yab_set_memory_maps(void);   /* [yabause] below, with retro_get_memory_data */
static void yab_apply_region(void);     /* [yabause] below, with retro_get_region */
static bool hle_bios_force = false;
/* read by vdp2.cpp: HLE BIOS in use (OSD hint when a game needs the real BIOS) */
int g_emulated_bios = 0;
static bool one_frame_rendered = false;

static bool libretro_supports_bitmasks = false;
static int16_t libretro_input_bitmask[12] = {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
 
#if defined(DYNAREC_DEVMIYAX) || defined(SH2_PICODRC)
#if defined(SH2_PICODRC)
static int g_sh2coretype = SH2CORE_PICODRC;
#else
static int g_sh2coretype = 3;
#endif
#else
static int g_sh2coretype = SH2CORE_INTERPRETER;
#endif

static int g_frame_skip = 1;
#if defined(YAB_YGL_RENDER)
static int g_ygl_gpu = 1;   /* yabasanshiro_videocore: GPU renderer (ygl_master) or VIDSoft */
#endif
static int g_rbg_resolution_mode = 0;
static int g_rbg_use_compute_shader = 1;
static int addon_cart_type = CART_DRAM32MBIT;
static int resolution_mode = 1;
static int initial_resolution_mode = 0;
static int g_resolution_mode = 0;
#ifdef LOW_END
static int max_resolution_mode = 2;
#else
static int max_resolution_mode = 4;
#endif
static int polygon_mode = PERSPECTIVE_CORRECTION;
static int pad_type[12] = {1,1,1,1,1,1,1,1,1,1,1,1};
static PerGun_struct *gun_ctl[2] = { NULL, NULL };   /* [yabause] the Virtua Gun of ports 1 and 2 */
static int multitap[2] = {0,0};
static unsigned players = 7;

struct retro_perf_callback perf_cb;
retro_get_cpu_features_t perf_get_cpu_features_cb = NULL;

static retro_log_printf_t log_cb;
static retro_video_refresh_t video_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static retro_environment_t environ_cb;
static retro_audio_sample_batch_t audio_batch_cb;
/* [yabause] BIOS skip (option yabasanshiro_skip_bios): frames of the real BIOS still to run at full speed,
   without picture or sound; -1 = to be decided at the next retro_run (after loading or a reset) */
static int bios_skip_frames = -1;

#if defined(YAB_SOFT_RENDER)
/* no hardware rendering context */
#elif defined(_USEGLEW_)
static struct retro_hw_render_callback hw_render;
#else
extern struct retro_hw_render_callback hw_render;
#endif

void retro_set_environment(retro_environment_t cb)
{
   static const struct retro_variable vars[] = {
      { "yabasanshiro_skip_bios", "Skip the BIOS intro (restart); disabled|enabled" },
      { "yabasanshiro_force_hle_bios", "Force HLE BIOS (restart, deprecated, debug only); disabled|enabled" },
      { "yabasanshiro_frameskip", "Auto-frameskip (prevent fast-forwarding); enabled|disabled" },
      { "yabasanshiro_audio_normalize", "Same volume for every game (automatic gain); enabled|disabled" },
      { "yabasanshiro_perline", "Per-line timing (faster: 2 SH2 slices per line); enabled|disabled" },
#if defined(YAB_YGL_RENDER)
      { "yabasanshiro_videocore", "Video renderer (restart); gpu|software" },
#endif
      { "yabasanshiro_addon_cart", "Addon Cartridge (restart); 4M_extended_ram|1M_extended_ram" },
      { "yabasanshiro_multitap_port1", "6Player Adaptor on Port 1; disabled|enabled" },
      { "yabasanshiro_multitap_port2", "6Player Adaptor on Port 2; disabled|enabled" },
#if defined(DYNAREC_DEVMIYAX) || defined(SH2_PICODRC)
      { "yabasanshiro_sh2coretype", "SH2 Core (restart); dynarec|interpreter" },
      { "yabasanshiro_sh2_idleskip", "SH2 idle loop skip (dynarec); enabled|disabled" },
#endif
#if defined(YAB_YGL_RENDER)   /* [yabause] ygl_master renderer, with any SH2 core (Windows uses the interpreter) */
      { "yabasanshiro_vdp1_gpu", "VDP1 textures decoded on the GPU; enabled|disabled" },
      { "yabasanshiro_vdp2_gpu", "VDP2 layers decoded on the GPU; enabled|disabled" },
#endif
#ifdef ALLOW_POLYGON_MODE
      { "yabasanshiro_polygon_mode", "Polygon Mode; perspective_correction|gpu_tesselation|cpu_tesselation" },
#endif
#if !defined(YAB_SOFT_RENDER) /* OpenGL renderer options */
#ifndef LOW_END
      { "yabasanshiro_resolution_mode", "Resolution Mode; original|2x|4x" },
#else
      { "yabasanshiro_resolution_mode", "Resolution Mode; original|2x" },
#endif
      { "yabasanshiro_rbg_resolution_mode", "RGB resolution mode; original|2x|720p|1080p" },
      { "yabasanshiro_rbg_use_compute_shader", "RGB use compute shader for RGB; enabled|disabled" },
#endif
      { NULL, NULL },
   };

   static const struct retro_controller_description peripherals[] = {
       { "Saturn Pad", RETRO_DEVICE_JOYPAD },
       { "Saturn 3D Pad", RETRO_DEVICE_ANALOG },
       { "None", RETRO_DEVICE_NONE },
   };

   /* [yabause] ports 1 and 2 also take the Virtua Gun (a light gun does not work through a multitap) */
   static const struct retro_controller_description peripherals_gun[] = {
       { "Saturn Pad", RETRO_DEVICE_JOYPAD },
       { "Saturn 3D Pad", RETRO_DEVICE_ANALOG },
       { "Virtua Gun", RETRO_DEVICE_LIGHTGUN },
       { "None", RETRO_DEVICE_NONE },
   };

   static const struct retro_controller_info ports[] = {
      { peripherals_gun, 4 },
      { peripherals_gun, 4 },
      { peripherals, 3 },
      { peripherals, 3 },
      { peripherals, 3 },
      { peripherals, 3 },
      { peripherals, 3 },
      { peripherals, 3 },
      { peripherals, 3 },
      { peripherals, 3 },
      { peripherals, 3 },
      { peripherals, 3 },
      { NULL, 0 },
   };

   environ_cb = cb;

   cb(RETRO_ENVIRONMENT_SET_VARIABLES, (void*)vars);
   environ_cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*)ports);
}
void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
void retro_set_input_poll(retro_input_poll_t cb) { input_poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb) { input_state_cb = cb; }

// PERLIBRETRO
#define PERCORE_LIBRETRO 2

int PERLIBRETROInit(void)
{
   void *controller;

   uint32_t i, j;
   PortData_struct* portdata = NULL;

   //1 multitap + 1 peripherial
   if(multitap[0] == 0 && multitap[1] == 0)
      players = 2;
   else if(multitap[0] == 1 && multitap[1] == 1)
      players = 12;

   PerPortReset();
   gun_ctl[0] = gun_ctl[1] = NULL;

   for(i = 0; i < players; i++)
   {
      //Ports can handle 6 peripherals, fill port 1 first.
      if((players > 2 && i < 6) || i == 0)
         portdata = &PORTDATA1;
      else
         portdata = &PORTDATA2;

      switch(pad_type[i])
      {
         case RETRO_DEVICE_LIGHTGUN:
            /* [yabause] Virtua Gun: ports 1 and 2 only, never through a multitap (PerAddPeripheral) */
            controller = (i < 2) ? (void*)PerGunAdd(portdata) : NULL;
            if (i < 2)
               gun_ctl[i] = (PerGun_struct *)controller;
            break;
         case RETRO_DEVICE_NONE:
            controller = NULL;
            break;
         case RETRO_DEVICE_ANALOG:
            controller = (void*)Per3DPadAdd(portdata);
            for(j = PERPAD_UP; j <= PERPAD_Z; j++)
               PerSetKey((i << 8) + j, j, controller);
            for(j = PERANALOG_AXIS1; j <= PERANALOG_AXIS7; j++)
               PerSetKey((i << 8) + j, j, controller);
            break;
         case RETRO_DEVICE_JOYPAD:
         default:
            controller = (void*)PerPadAdd(portdata);
            for(j = PERPAD_UP; j <= PERPAD_Z; j++)
               PerSetKey((i << 8) + j, j, controller);
            break;
      }
   }

   return 0;
}

static int input_state_cb_wrapper(unsigned port, unsigned device, unsigned index, unsigned id)
{
   if (libretro_supports_bitmasks && device == RETRO_DEVICE_JOYPAD)
   {
      if (libretro_input_bitmask[port] == -1)
         libretro_input_bitmask[port] = input_state_cb(port, RETRO_DEVICE_JOYPAD, index, RETRO_DEVICE_ID_JOYPAD_MASK);
      return (libretro_input_bitmask[port] & (1 << id));
   }
   else
      return input_state_cb(port, device, index, id);
}

void YuiMsg(const char *format, ...);   /* [yabause] below */

/* [yabause] Virtua Gun (Stunner in America): the libretro light gun of ports 1 and 2. libretro gives the aim
   as an absolute position over the picture, -0x7FFF to 0x7FFF; the gun reports it in dots of the low
   resolution and lines of a field, the values VDP2 latches (vdp2.cpp, Vdp2SendExternalLatch). Aimed off the
   screen, or reloading, the gun sees no light: 0xFFFF, no latch, and the trigger pulled with it is the
   off-screen shot Virtua Cop reloads with. Start: START or AUX A (Salvia: the pad's Start or the right
   mouse button). */
static void yab_gun_update(unsigned port, PerGun_struct *gun)
{
   const int sx = input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_SCREEN_X);
   const int sy = input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_SCREEN_Y);
   const int reload = input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_RELOAD) != 0;
   const int off = reload || input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_IS_OFFSCREEN) != 0;
   const int trigger = reload || input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_TRIGGER) != 0;
   const int start = input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_START) != 0 ||
                     input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_AUX_A) != 0;
   const int w = (game_width > 0) ? game_width : 320;
   const int h = (game_height > 0) ? game_height : 224;
   int x = ((sx + 0x7FFF) * w) / 0xFFFE;
   int y = ((sy + 0x7FFF) * h) / 0xFFFE;

   if (x < 0) x = 0; else if (x >= w) x = w - 1;
   if (y < 0) y = 0; else if (y >= h) y = h - 1;
   if (w >= 640) x >>= 1;   /* high resolution: the latch counts low resolution dots */
   if (h >= 400) y >>= 1;   /* double density: lines of a field */
   if (off)
      x = y = 0xFFFF;
   gun->gunbits[1] = (u8)(x >> 8);
   gun->gunbits[2] = (u8)x;
   gun->gunbits[3] = (u8)(y >> 8);
   gun->gunbits[4] = (u8)y;
   if (trigger) PerGunTriggerPressed(gun); else PerGunTriggerReleased(gun);
   if (start) PerGunStartPressed(gun); else PerGunStartReleased(gun);
}

static int PERLIBRETROHandleEvents(void)
{
   unsigned i = 0;

   YPERF_PUSH(YPERF_INPUT);
   input_poll_cb();

#if YAB_V1DUMP
   {
      /* [yabause] L3+R3 on pad 1 (on the press, not while held): dump of the VDP1 drawing of the next
         2 frames (vidogl.c, yab_prof.h YAB_V1DUMP). As in xbox64 and pcsxr-360, it needs the frontend
         to map L3 and R3 to RETRO_DEVICE_ID_JOYPAD_L3/R3. */
      static int l3r3_prev = 0;
      const int l3r3 = (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3) &&
                        input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3)) ? 1 : 0;
      if (l3r3 && !l3r3_prev)
      {
         g_v1dump_arm = 1;
         g_cramlog_left = 1;   /* and the CRAM write log of 4 frames (vdp2.cpp) */
         YuiMsg("[V1DUMP] L3+R3: dump of the next 2 VDP1 frames armed\n");
      }
      l3r3_prev = l3r3;
   }
#endif

   for(i = 0; i < players; i++)
   {
         int analog_left_x = 0;
         int analog_left_y = 0;
         int analog_right_x = 0;
         int analog_right_y = 0;
         uint16_t l_trigger, r_trigger;
         libretro_input_bitmask[i] = -1;

         switch(pad_type[i])
         {
            case RETRO_DEVICE_ANALOG:
               analog_left_x = input_state_cb_wrapper(i, RETRO_DEVICE_ANALOG,
                     RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X);

               PerAxisValue((i << 8) + PERANALOG_AXIS1, (u8)((analog_left_x + 0x8000) >> 8));

               analog_left_y = input_state_cb_wrapper(i, RETRO_DEVICE_ANALOG,
                     RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y);

               PerAxisValue((i << 8) + PERANALOG_AXIS2, (u8)((analog_left_y + 0x8000) >> 8));

               // analog triggers
               l_trigger = input_state_cb_wrapper( i, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_BUTTON, RETRO_DEVICE_ID_JOYPAD_L2 );
               r_trigger = input_state_cb_wrapper( i, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_BUTTON, RETRO_DEVICE_ID_JOYPAD_R2 );

               // if no analog trigger support, use digital
               if (l_trigger == 0)
                  l_trigger = input_state_cb_wrapper( i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2 ) ? 0x7FFF : 0;
               if (r_trigger == 0)
                  r_trigger = input_state_cb_wrapper( i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2 ) ? 0x7FFF : 0;

               PerAxisValue((i << 8) + PERANALOG_AXIS3, (u8)((r_trigger > 0 ? r_trigger + 0x8000 : 0) >> 8));
               PerAxisValue((i << 8) + PERANALOG_AXIS4, (u8)((l_trigger > 0 ? l_trigger + 0x8000 : 0) >> 8));

            case RETRO_DEVICE_JOYPAD:

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP))
                  PerKeyDown((i << 8) + PERPAD_UP);
               else
                  PerKeyUp((i << 8) + PERPAD_UP);
               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN))
                  PerKeyDown((i << 8) + PERPAD_DOWN);
               else
                  PerKeyUp((i << 8) + PERPAD_DOWN);
               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT))
                  PerKeyDown((i << 8) + PERPAD_LEFT);
               else
                  PerKeyUp((i << 8) + PERPAD_LEFT);
               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT))
                  PerKeyDown((i << 8) + PERPAD_RIGHT);
               else
                  PerKeyUp((i << 8) + PERPAD_RIGHT);

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X))
                  PerKeyDown((i << 8) + PERPAD_C);   /* [yabause] pad X -> C, LB -> X; A/B and X/Y of the pad swapped at the user's request */
               else
                  PerKeyUp((i << 8) + PERPAD_C);

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A))
                  PerKeyDown((i << 8) + PERPAD_A);
               else
                  PerKeyUp((i << 8) + PERPAD_A);

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B))
                  PerKeyDown((i << 8) + PERPAD_B);
               else
                  PerKeyUp((i << 8) + PERPAD_B);

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y))
                  PerKeyDown((i << 8) + PERPAD_Y);
               else
                  PerKeyUp((i << 8) + PERPAD_Y);

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L))
                  PerKeyDown((i << 8) + PERPAD_X);
               else
                  PerKeyUp((i << 8) + PERPAD_X);

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R))
                  PerKeyDown((i << 8) + PERPAD_Z);
               else
                  PerKeyUp((i << 8) + PERPAD_Z);

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START))
                  PerKeyDown((i << 8) + PERPAD_START);
               else
                  PerKeyUp((i << 8) + PERPAD_START);

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2))
                  PerKeyDown((i << 8) + PERPAD_LEFT_TRIGGER);
               else
                  PerKeyUp((i << 8) + PERPAD_LEFT_TRIGGER);

               if (input_state_cb_wrapper(i, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2))
                  PerKeyDown((i << 8) + PERPAD_RIGHT_TRIGGER);
               else
                  PerKeyUp((i << 8) + PERPAD_RIGHT_TRIGGER);
               break;

            case RETRO_DEVICE_LIGHTGUN:
               if (i < 2 && gun_ctl[i] != NULL)
                  yab_gun_update(i, gun_ctl[i]);
               break;

            default:
               break;
         }
   }

   YPERF_POP();
   if ( YabauseExec() != 0 )
      return -1;
   return 0;
}

void PERLIBRETRODeInit(void) {}

void PERLIBRETRONothing(void) {}

u32 PERLIBRETROScan(u32 flags) { return 0;}

void PERLIBRETROKeyName(u32 key, char *name, int size) {}

PerInterface_struct PERLIBRETROJoy = {
    PERCORE_LIBRETRO,
    "Libretro Input Interface",
    PERLIBRETROInit,
    PERLIBRETRODeInit,
    PERLIBRETROHandleEvents,
    PERLIBRETROScan,
    0,
    PERLIBRETRONothing,
    PERLIBRETROKeyName
};

// SNDLIBRETRO
#define SNDCORE_LIBRETRO   11
#define SAMPLERATE         44100

static u32 audio_size;
static u32 soundlen;
static u32 soundbufsize;
static s16 *sound_buf;

static int SNDLIBRETROInit(void) {
    int vertfreq = (yabsys.IsPal == 1 ? 50 : 60);
    soundlen = (SAMPLERATE * 100 + (vertfreq >> 1)) / vertfreq;
    soundbufsize = (soundlen<<2 * sizeof(s16));
    if ((sound_buf = (s16 *)malloc(soundbufsize)) == NULL)
        return -1;
    memset(sound_buf, 0, soundbufsize);
    return 0;
}

static void SNDLIBRETRODeInit(void) {
   if (sound_buf)
      free(sound_buf);
}

static int SNDLIBRETROReset(void) { return 0; }

static int SNDLIBRETROChangeVideoFormat(int vertfreq)
{
    soundlen = (SAMPLERATE * 100 + (vertfreq >> 1)) / vertfreq;
    soundbufsize = (soundlen<<2 * sizeof(s16));
    if (sound_buf)
        free(sound_buf);
    if ((sound_buf = (s16 *)malloc(soundbufsize)) == NULL)
        return -1;
    memset(sound_buf, 0, soundbufsize);
    return 0;
}

static void sdlConvert32uto16s(int32_t *srcL, int32_t *srcR, int16_t *dst, size_t len)
{
   u32 i;

   for (i = 0; i < len; i++)
   {
      // Left Channel
      if (*srcL > 0x7FFF)
         *dst = 0x7FFF;
      else if (*srcL < -0x8000)
         *dst = -0x8000;
      else
         *dst = *srcL;
      srcL++;
      dst++;

      // Right Channel
      if (*srcR > 0x7FFF)
         *dst = 0x7FFF;
      else if (*srcR < -0x8000)
         *dst = -0x8000;
      else
         *dst = *srcR;
      srcR++;
      dst++;
   }
}

/* Audio delivery. libretro callbacks may only be called from the thread that
   runs retro_run, but the samples come from the scsp sound thread
   (ScspExecAsync). Calling audio_batch_cb from there raced with the frontend:
   on Xbox 360 Salvia crashed in its audio code on the second frame. The sound
   thread now stores the samples in this ring and retro_run hands them to the
   frontend (audio_ring_flush). */
#define AUDIO_RING_FRAMES 16384   /* power of two; about 370 ms at 44100 Hz */
static s16 audio_ring[AUDIO_RING_FRAMES * 2];
static u32 audio_ring_w;   /* frames written, free running (sound thread)  */
static u32 audio_ring_r;   /* frames delivered, free running (retro_run)   */
static slock_t *audio_ring_lock = NULL;

static INLINE s16 audio_clamp16(s32 v)
{
   if (v > 0x7FFF)
      return 0x7FFF;
   if (v < -0x8000)
      return -0x8000;
   return (s16)v;
}

/* [yabause] Volume normalisation between games (automatic gain). Every game mixes the SCSP at its
   own level (Fighters Megamix plays its CD music about 20 dB under the disc, Burning Rangers about
   10 dB), so the volume had to be changed with every game. A slow gain brings each game to the same
   loudness: the level is measured in blocks of 23 ms, silence does not count, it follows louder
   passages in about 1 s and quieter ones in about 6 s (fades and quiet scenes are not pumped up).
   An instant limiter keeps the boosted peaks from clipping. Cost: a few float operations per
   sample in the sound thread. Core option yabasanshiro_audio_normalize. */
#define AGC_BLOCK   1024        /* frames per level measurement (23 ms at 44100 Hz) */
#define AGC_TARGET  3000.0f     /* target RMS, about -21 dBFS */
#define AGC_GATE    150.0f      /* quieter blocks (about -47 dBFS) leave the level alone */
#define AGC_GMIN    0.5f        /* -6 dB */
#define AGC_GMAX    10.0f       /* +20 dB */
#define AGC_PEAK    30000.0f    /* limiter ceiling */
static int    agc_enabled = 1;
static float  agc_level;         /* integrated mean square of the game, 0 = not known yet */
static float  agc_gain = 1.0f;   /* gain applied now */
static float  agc_goal = 1.0f;   /* gain for the measured level */
static double agc_acc;
static int    agc_n, agc_blocks;

static void audio_agc_reset(void)
{
   agc_level = 0.0f; agc_gain = 1.0f; agc_goal = 1.0f;
   agc_acc = 0.0; agc_n = 0; agc_blocks = 0;
}

static void audio_agc_block(void)
{
   const float ms = (float)(agc_acc / (2.0 * AGC_BLOCK));
   agc_acc = 0.0;
   agc_n = 0;
   if (ms <= AGC_GATE * AGC_GATE)
      return;
   if (agc_level <= 0.0f)
      agc_level = ms;
   else
   {
      float a;
      if (agc_blocks < 86)
         a = 0.10f;          /* first 2 s of sound of a game: settle fast */
      else if (ms > agc_level)
         a = 0.02f;          /* louder: about 1 s */
      else
         a = 0.004f;         /* quieter: about 6 s */
      agc_level += (ms - agc_level) * a;
   }
   agc_blocks++;
   {
      float g = AGC_TARGET / (float)sqrt(agc_level);
      if (g < AGC_GMIN) g = AGC_GMIN;
      if (g > AGC_GMAX) g = AGC_GMAX;
      agc_goal = g;
   }
}

/* one stereo frame through the gain; values in and out are 16-bit ranged */
static INLINE void audio_agc_frame(s32 * vl, s32 * vr)
{
   const s32 al = (*vl < 0) ? -*vl : *vl, ar = (*vr < 0) ? -*vr : *vr;
   const s32 pk = (al > ar) ? al : ar;
   float g;
   agc_acc += (double)*vl * *vl + (double)*vr * *vr;
   if (++agc_n >= AGC_BLOCK)
      audio_agc_block();
   g = agc_gain + (agc_goal - agc_gain) * 0.0002f;   /* glides in about 0.1 s */
   if ((float)pk * g > AGC_PEAK)
      g = AGC_PEAK / (float)pk;                       /* limiter: down at once, back up gliding */
   agc_gain = g;
   *vl = (s32)((float)*vl * g);
   *vr = (s32)((float)*vr * g);
}

static void SNDLIBRETROUpdateAudio(u32 *leftchanbuffer, u32 *rightchanbuffer, u32 num_samples)
{
   const s32 *l = (const s32 *)leftchanbuffer;
   const s32 *r = (const s32 *)rightchanbuffer;
   u32 i, w;

   audio_size -= num_samples;
   if (audio_ring_lock == NULL)
      return;

   slock_lock(audio_ring_lock);
   w = audio_ring_w;
   for (i = 0; i < num_samples; i++)
   {
      u32 idx;
      if (w - audio_ring_r >= AUDIO_RING_FRAMES)
         break;   /* the frontend is not taking audio: drop the rest */
      idx = (w & (AUDIO_RING_FRAMES - 1)) * 2;
      if (agc_enabled)
      {
         s32 vl = l[i], vr = r[i];
         audio_agc_frame(&vl, &vr);
         audio_ring[idx]     = audio_clamp16(vl);
         audio_ring[idx + 1] = audio_clamp16(vr);
      }
      else
      {
         audio_ring[idx]     = audio_clamp16(l[i]);
         audio_ring[idx + 1] = audio_clamp16(r[i]);
      }
      w++;
   }
   audio_ring_w = w;
   slock_unlock(audio_ring_lock);
}

/* Called from retro_run: hand the pending samples to the frontend. */
static void audio_ring_flush(void)
{
   static s16 out[AUDIO_RING_FRAMES * 2];
   u32 n = 0, done = 0;

   if (audio_ring_lock == NULL || audio_batch_cb == NULL)
      return;

   slock_lock(audio_ring_lock);
   while (audio_ring_r != audio_ring_w)
   {
      u32 idx = (audio_ring_r & (AUDIO_RING_FRAMES - 1)) * 2;
      out[n * 2]     = audio_ring[idx];
      out[n * 2 + 1] = audio_ring[idx + 1];
      audio_ring_r++;
      n++;
   }
   slock_unlock(audio_ring_lock);

   /* in batches of at most 1024 frames, as many frontends expect */
   while (done < n)
   {
      u32 c = n - done;
      if (c > 1024)
         c = 1024;
      audio_batch_cb(&out[done * 2], c);
      done += c;
   }
}

/* [yabause] Drop the samples produced so far (BIOS skip: no sound from the fast BIOS run). */
static void audio_ring_discard(void)
{
   if (audio_ring_lock == NULL)
      return;
   slock_lock(audio_ring_lock);
   audio_ring_r = audio_ring_w;
   slock_unlock(audio_ring_lock);
}

/* [yabause] BIOS skip: the real BIOS runs at full speed, without picture or sound, about 25 ms of frames
   per retro_run, until the master SH2 reaches the security code of the disc's IP at 0x06002100 (the
   recompiler sets g_yab_ip_started; the PC check is for the interpreter) or BIOS_SKIP_MAX frames have gone
   by (no game disc: the BIOS menu). The game then starts from the state the BIOS leaves, the same as with
   the intro. The quick load used before (YabauseQuickLoadGame) only copied some BIOS tables and loaded the
   first file: Burning Rangers jumped to address 0 with it. The BIOS reaches 0x06002100 at frame 625. */
#define BIOS_SKIP_MAX 1500
static void bios_skip_run(void)
{
   const u64 t0 = YabauseGetTicks();
   const u64 budget = yabsys.tickfreq / 40;
   sh2regs_struct r;
   do
   {
      PERCore->HandleEvents();
      audio_ring_discard();
      bios_skip_frames--;
      SH2GetRegisters(MSH2, &r);
      if (g_yab_ip_started || (r.PC & 0x1FFFF000) == 0x06002000)
         bios_skip_frames = 0;
   } while (bios_skip_frames > 0 && YabauseGetTicks() - t0 < budget);
}

static u32 SNDLIBRETROGetAudioSpace(void) { return audio_size; }

void SNDLIBRETROMuteAudio(void) {}

void SNDLIBRETROUnMuteAudio(void) {}

void SNDLIBRETROSetVolume(int volume) {}

SoundInterface_struct SNDLIBRETRO = {
    SNDCORE_LIBRETRO,
    "Libretro Sound Interface",
    SNDLIBRETROInit,
    SNDLIBRETRODeInit,
    SNDLIBRETROReset,
    SNDLIBRETROChangeVideoFormat,
    SNDLIBRETROUpdateAudio,
    SNDLIBRETROGetAudioSpace,
    SNDLIBRETROMuteAudio,
    SNDLIBRETROUnMuteAudio,
    SNDLIBRETROSetVolume
};

M68K_struct *M68KCoreList[] = {
    &M68KDummy,
#ifdef HAVE_MUSASHI
    &M68KMusashi,
#else
    &M68KC68K,
#endif
    NULL
};

SH2Interface_struct *SH2CoreList[] = {
    &SH2Interpreter,
    &SH2DebugInterpreter,
#if defined(DYNAREC_DEVMIYAX) || defined(SH2_PICODRC)
#if defined(SH2_PICODRC)
    &SH2PicoDrc,
#else
    &SH2Dyn,
#endif
#endif
    NULL
};

PerInterface_struct *PERCoreList[] = {
    &PERDummy,
    &PERLIBRETROJoy,
    NULL
};

CDInterface *CDCoreList[] = {
    &DummyCD,
    &ISOCD,
    NULL
};

SoundInterface_struct *SNDCoreList[] = {
    &SNDDummy,
    &SNDLIBRETRO,
    NULL
};

VideoInterface_struct *VIDCoreList[] = {
    //&VIDDummy,
#if !defined(YAB_SOFT_RENDER)
    &VIDOGL,
#endif
    &VIDSoft,
#if defined(YAB_YGL_RENDER)
    &VIDYGL,
#endif
    NULL
};

/* Yabause Callbacks */

void YuiMsg(const char *format, ...)
{
  char buf[512]; 
  va_list arglist;
  int rc;
  va_start( arglist, format );
  rc = vsnprintf(buf, 512, format, arglist);
  va_end( arglist );
  log_cb(RETRO_LOG_INFO, buf);
}

void YuiErrorMsg(const char *string)
{
   if (log_cb)
      log_cb(RETRO_LOG_ERROR, "Yabause: %s\n", string);
}

#if defined(YAB_SOFT_RENDER)

/* No OpenGL context: the render thread hooks have nothing to do. */
int YuiUseOGLOnThisThread() { return 0; }
int YuiRevokeOGLOnThisThread() { return 0; }
int YuiGetFB(void) { return 0; }

void retro_reinit_av_info(void)
{
    struct retro_system_av_info av_info;
    retro_get_system_av_info(&av_info);
    environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &av_info);
}

void retro_set_resolution()
{
   /* VIDSoft renders at the native resolution only */
   current_width = game_width;
   current_height = game_height;
#if defined(YAB_YGL_RENDER)
   if (VIDCore && VIDCore->id == VIDCORE_YGL)
      VIDCore->Resize(0, 0, current_width, current_height, 0, 0);
#endif
   retro_reinit_av_info();
}

/* Frame in the libretro XRGB8888 format (native-endian 0x00RRGGBB). Titan
   leaves the bytes R, G, B, A in memory on both byte orders. */
static u32 soft_frame[704 * 512];

void YuiSwapBuffers(void)
{
   int prev_game_width = game_width;
   int prev_game_height = game_height;
   int i, n;
   const u8 *src;

   VIDCore->GetNativeResolution(&game_width, &game_height, &game_interlace);
#if defined(YAB_YGL_RENDER)
   if (VIDCore->id == VIDCORE_YGL)
   {
      void *tex;
      unsigned tw = 0, th = 0;
      int changed = 0;
      if (game_width <= 0 || game_height <= 0)
         return;
      if ((prev_game_width != game_width) || (prev_game_height != game_height))
         retro_set_resolution();
      audio_size = soundlen;
      if (bios_skip_frames > 0)   /* [yabause] BIOS skip: the BIOS runs without picture (bios_skip_run) */
         return;
      YPERF_PUSH(YPERF_VIDCB);
      tex = YglSubOutputTexture(&tw, &th, &changed);
      if (tex && changed)
      {
         struct salvia_d3d_texture t;
         t.texture = tex;
         t.width = tw;
         t.height = th;
         environ_cb(RETRO_ENVIRONMENT_SALVIA_SET_D3D_TEXTURE, &t);
      }
      video_cb(RETRO_HW_FRAME_BUFFER_VALID, current_width, current_height, 0);
      YPERF_POP();
      one_frame_rendered = true;
      return;
   }
#endif
   if (game_width <= 0 || game_width > 704 || game_height <= 0 || game_height > 512 || dispbuffer == NULL)
      return;
   if ((prev_game_width != game_width) || (prev_game_height != game_height))
      retro_set_resolution();
   audio_size = soundlen;

   if (bios_skip_frames > 0)   /* [yabause] BIOS skip: the BIOS runs without picture (bios_skip_run) */
      return;
   YPERF_PUSH(YPERF_SWAP);
   src = (const u8 *)dispbuffer;
   n = game_width * game_height;
   for (i = 0; i < n; i++, src += 4)
      soft_frame[i] = ((u32)src[0] << 16) | ((u32)src[1] << 8) | (u32)src[2];

   YPERF_SWITCH(YPERF_VIDCB);
   video_cb(soft_frame, game_width, game_height, game_width * sizeof(u32));
   YPERF_POP();
   one_frame_rendered = true;
}

#else /* !YAB_SOFT_RENDER */

static int first_ctx_reset = 1;

int YuiUseOGLOnThisThread()
{
#if !defined(_USEGLEW_)
  return glsm_ctl(GLSM_CTL_STATE_BIND, NULL);
#endif
}

int YuiRevokeOGLOnThisThread()
{
#if !defined(_USEGLEW_)
  return glsm_ctl(GLSM_CTL_STATE_UNBIND, NULL);
#endif
}

int YuiGetFB(void)
{
  return hw_render.get_current_framebuffer();
}

void retro_reinit_av_info(void)
{
    struct retro_system_av_info av_info;
    retro_get_system_av_info(&av_info);
    environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &av_info);
}

void retro_set_resolution()
{
   // If resolution_mode > initial_resolution_mode, we'll need a restart to reallocate the max size for buffer
   if (resolution_mode > initial_resolution_mode)
   {
      log_cb(RETRO_LOG_INFO, "Restart the core for x%d resolution\n", resolution_mode);
      resolution_mode = initial_resolution_mode;
   }
   // Downscale resolution_mode for Hi-Res games
   if (game_height > 256 && resolution_mode > max_resolution_mode/2)
   {
      log_cb(RETRO_LOG_INFO, "Halving Hi-Res games resolution mode\n", resolution_mode);
      resolution_mode = max_resolution_mode/2;
   }
   switch(resolution_mode)
   {
      case 1:
         g_resolution_mode = 3;
         break;
      case 2:
         g_resolution_mode = 2;
         break;
      case 4:
         g_resolution_mode = 1;
         break;
   }
   current_width = game_width * resolution_mode;
   current_height = game_height * resolution_mode;
   VIDCore->Resize(0, 0, current_width, current_height, 0, 0);
   retro_reinit_av_info();
   VIDCore->SetSettingValue(VDP_SETTING_RESOLUTION_MODE, g_resolution_mode);
}

void YuiSwapBuffers(void)
{
   int prev_game_width = game_width;
   int prev_game_height = game_height;
   VIDCore->GetNativeResolution(&game_width, &game_height, &game_interlace);
   if ((prev_game_width != game_width) || (prev_game_height != game_height))
      retro_set_resolution();
   audio_size = soundlen;
   if (bios_skip_frames > 0)   /* [yabause] BIOS skip: the BIOS runs without picture (bios_skip_run) */
      return;
   video_cb(RETRO_HW_FRAME_BUFFER_VALID, current_width, current_height, 0);
   one_frame_rendered = true;
}

static void context_reset(void)
{
#if !defined(_USEGLEW_)
   glsm_ctl(GLSM_CTL_STATE_CONTEXT_RESET, NULL);
   glsm_ctl(GLSM_CTL_STATE_SETUP, NULL);
#endif
   if (first_ctx_reset == 1)
   {
      first_ctx_reset = 0;
      YabauseInit(&yinit);
      renderer_running = true;
      yab_set_memory_maps();   /* [yabause] */
      yab_apply_region();      /* [yabause] */
      retro_set_resolution();
      OSDChangeCore(OSDCORE_DUMMY);
   }
   else
   {
      if (!renderer_running)
         VIDCore->Init();
      renderer_running = true;
      retro_set_resolution();
   }
}

static void context_destroy(void)
{
   if (renderer_running)
      VIDCore->DeInit();
   renderer_running = false;
#if !defined(_USEGLEW_)
   glsm_ctl(GLSM_CTL_STATE_CONTEXT_DESTROY, NULL);
#endif
}

static bool retro_init_hw_context(void)
{
#if defined(_USEGLEW_)
   hw_render.context_reset = context_reset;
   hw_render.context_destroy = context_destroy;
   hw_render.depth = true;
   hw_render.bottom_left_origin = true;
#ifdef _OGLES3_
   hw_render.context_type = RETRO_HW_CONTEXT_OPENGLES3;
   if (!environ_cb(RETRO_ENVIRONMENT_SET_HW_RENDER, &hw_render))
      return false;
#else
   hw_render.context_type = RETRO_HW_CONTEXT_OPENGL;
   if (!environ_cb(RETRO_ENVIRONMENT_SET_HW_RENDER, &hw_render))
       return false;
#endif
#else
   glsm_ctx_params_t params = {0};
   params.context_reset = context_reset;
   params.context_destroy = context_destroy;
   params.environ_cb = environ_cb;
   params.stencil = true;
#ifdef _OGLES3_
   params.context_type = RETRO_HW_CONTEXT_OPENGLES_VERSION;
   params.major = 3;
   params.minor = 1;
   if (!glsm_ctl(GLSM_CTL_STATE_CONTEXT_INIT, &params))
      return false;
#else
   params.context_type = RETRO_HW_CONTEXT_OPENGL;
   if (!glsm_ctl(GLSM_CTL_STATE_CONTEXT_INIT, &params))
      return false;
#endif
#endif
   return true;
}

#endif /* YAB_SOFT_RENDER */

/************************************
 * libretro implementation
 ************************************/

static struct retro_system_av_info g_av_info;

void retro_get_system_info(struct retro_system_info *info)
{
   memset(info, 0, sizeof(*info));
   info->library_name     = "YabaSanshiro";
#ifndef GIT_VERSION
#define GIT_VERSION ""
#endif
   info->library_version  = "v" VERSION GIT_VERSION;
   info->need_fullpath    = true;
   info->block_extract    = false;
   info->valid_extensions = "cue|iso|mds|ccd|chd";
}

void check_variables(void)
{
   struct retro_variable var;

   var.key = "yabasanshiro_skip_bios";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
      g_yab_skip_bios = (strcmp(var.value, "enabled") == 0);

   var.key = "yabasanshiro_audio_normalize";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
      agc_enabled = (strcmp(var.value, "disabled") != 0);

   var.key = "yabasanshiro_force_hle_bios";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "disabled") == 0 && hle_bios_force)
         hle_bios_force = false;
      else if (strcmp(var.value, "enabled") == 0 && !hle_bios_force)
         hle_bios_force = true;
   }

   var.key = "yabasanshiro_frameskip";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "enabled") == 0)
         g_frame_skip = 1;
      else if (strcmp(var.value, "disabled") == 0)
         g_frame_skip = 0;
   }

#if defined(YAB_YGL_RENDER)
   var.key = "yabasanshiro_videocore";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
      g_ygl_gpu = (strcmp(var.value, "software") != 0);
#endif

   var.key = "yabasanshiro_rbg_resolution_mode";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "original") == 0)
      {
         g_rbg_resolution_mode = 0;
      }
      else if (strcmp(var.value, "2x") == 0)
      {
         g_rbg_resolution_mode = 1;
      }
      else if (strcmp(var.value, "720p") == 0)
      {
         g_rbg_resolution_mode = 2;
      }
      else if (strcmp(var.value, "1080p") == 0)
      {
         g_rbg_resolution_mode = 3;
      }
   }

   var.key = "yabasanshiro_rbg_use_compute_shader";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "enabled") == 0)
         g_rbg_use_compute_shader = 1;
      else if (strcmp(var.value, "disabled") == 0)
         g_rbg_use_compute_shader = 0;
   }

#if defined(YAB_YGL_RENDER)
   {
      /* [yabause] ygl_master/vidogl.c: decode on the GPU (enabled) or on the CPU as before */
      extern int g_ygl_vdp1_gpu, g_ygl_vdp2_gpu;
      var.key = "yabasanshiro_vdp1_gpu";
      var.value = NULL;
      if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
         g_ygl_vdp1_gpu = (strcmp(var.value, "disabled") != 0);
      var.key = "yabasanshiro_vdp2_gpu";
      var.value = NULL;
      if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
         g_ygl_vdp2_gpu = (strcmp(var.value, "disabled") != 0);
   }
#endif
#if defined(SH2_PICODRC)
   {
      /* [yabause] sh2drc.c: skip the slices of an SH2 waiting in an idle loop */
      extern int g_sh2_idle_skip;
      var.key = "yabasanshiro_sh2_idleskip";
      var.value = NULL;
      if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
         g_sh2_idle_skip = (strcmp(var.value, "disabled") != 0);
   }
#endif
   {
      /* [yabause] vdp2.cpp, yabause.c: per-line timing, as the original's frontend for RK3326 handhelds
         (retro_arena/main.cpp): once the game has drawn for 3 seconds the loop runs one pass per line with
         2 SH2 slices (3 or 10 when the game needs them) instead of 10 passes per line. Disabled: back to
         10 passes per line at once. */
      extern int g_perline_requested;
      var.key = "yabasanshiro_perline";
      var.value = NULL;
      g_perline_requested = 1;
      if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
         g_perline_requested = (strcmp(var.value, "disabled") != 0);
      if (!g_perline_requested)
         YabauseSetDecilineMode(1);
   }
#if defined(DYNAREC_DEVMIYAX) || defined(SH2_PICODRC)
   var.key = "yabasanshiro_sh2coretype";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "dynarec") == 0)
#if defined(SH2_PICODRC)
         g_sh2coretype = SH2CORE_PICODRC;
#else
         g_sh2coretype = 3;
#endif
      else if (strcmp(var.value, "interpreter") == 0)
         g_sh2coretype = SH2CORE_INTERPRETER;
   }
#endif

   var.key = "yabasanshiro_addon_cart";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "none") == 0 && addon_cart_type != CART_NONE)
         addon_cart_type = CART_NONE;
      else if (strcmp(var.value, "1M_extended_ram") == 0 && addon_cart_type != CART_DRAM8MBIT)
         addon_cart_type = CART_DRAM8MBIT;
      else if (strcmp(var.value, "4M_extended_ram") == 0 && addon_cart_type != CART_DRAM32MBIT)
         addon_cart_type = CART_DRAM32MBIT;
   }

   var.key = "yabasanshiro_multitap_port1";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "disabled") == 0)
         multitap[0] = 0;
      else if (strcmp(var.value, "enabled") == 0)
         multitap[0] = 1;
   }

   var.key = "yabasanshiro_multitap_port2";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "disabled") == 0)
         multitap[1] = 0;
      else if (strcmp(var.value, "enabled") == 0)
         multitap[1] = 1;
   }

   var.key = "yabasanshiro_resolution_mode";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "original") == 0)
      {
         resolution_mode = 1;
         g_resolution_mode = 3;
      }
      else if (strcmp(var.value, "2x") == 0)
      {
         resolution_mode = 2;
         g_resolution_mode = 2;
      }
#ifndef LOW_END
      else if (strcmp(var.value, "4x") == 0)
      {
         resolution_mode = 4;
         g_resolution_mode = 1;
      }
#endif
   }

#ifdef ALLOW_POLYGON_MODE
   var.key = "yabasanshiro_polygon_mode";
   var.value = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (strcmp(var.value, "perspective_correction") == 0)
         polygon_mode = PERSPECTIVE_CORRECTION;
      else if (strcmp(var.value, "gpu_tesselation") == 0)
         polygon_mode = GPU_TESSERATION;
      else if (strcmp(var.value, "cpu_tesselation") == 0)
         polygon_mode = CPU_TESSERATION;
   }
#endif
}

void retro_get_system_av_info(struct retro_system_av_info *info)
{
   memset(info, 0, sizeof(*info));

   if(initial_resolution_mode == 0)
   {
      // Get the initial resolution mode at start
      // It will be the resolution_mode limit until the core is restarted
      check_variables();
      initial_resolution_mode = resolution_mode;
   }

   info->timing.fps            = (retro_get_region() == RETRO_REGION_NTSC) ? 60.0f : 50.0f;
   info->timing.sample_rate    = SAMPLERATE;
   info->geometry.base_width   = game_width;
   info->geometry.base_height  = game_height;
#if defined(YAB_SOFT_RENDER)
   info->geometry.max_width    = 704;
   info->geometry.max_height   = 512;
#else
   // No need to go above 8x what is needed by Hi-Res games, we disallow 16x for Hi-Res games
   info->geometry.max_width    = 704 * (initial_resolution_mode == max_resolution_mode ? max_resolution_mode/2 : initial_resolution_mode);
   info->geometry.max_height   = 512 * (initial_resolution_mode == max_resolution_mode ? max_resolution_mode/2 : initial_resolution_mode);
#endif
   info->geometry.aspect_ratio = (retro_get_region() == RETRO_REGION_NTSC) ? 4.0 / 3.0 : 5.0 / 4.0;
}

void retro_set_controller_port_device(unsigned port, unsigned device)
{
   if(pad_type[port] != device)
   {
      pad_type[port] = device;
      if(PERCore)
         PERCore->Init();
   }
}

/* [yabause] Save states (rewind too), written and read in memory (memory.c). Salvia reads back exactly
   retro_serialize_size bytes, so the size has to be the same for the whole game: the size of a state
   measured once, plus 64 KB of headroom, rounded up to 64 KB; retro_serialize pads the state with zeros
   up to it and YabLoadStateBuffer takes the true length from the header. The state has no screenshot
   any more, the one thing whose size changed while a game runs (it followed the output resolution). */
static size_t yab_state_size = 0;

static size_t yab_serialize_size(void)
{
   if (!renderer_running)
      return 0;
   if (yab_state_size == 0)
   {
      size_t sz = 0;
      if (YabSaveStateBuffer(NULL, &sz) == 0 && sz > 0)
         yab_state_size = (sz + 0x10000 + 0xFFFF) & ~(size_t)0xFFFF;
   }
   return yab_state_size;
}

size_t retro_serialize_size(void)
{
   return yab_serialize_size();
}

bool retro_serialize(void *data, size_t size)
{
   size_t need = yab_serialize_size(), got = 0;

   if (data == NULL || need == 0 || size < need)
      return false;
   if (YabSaveStateToBuffer(data, size, &got) != 0)
      return false;
   if (got < size)
      memset((u8 *)data + got, 0, size - got);
   return true;
}

bool retro_unserialize(const void *data, size_t size)
{
   if (!renderer_running || data == NULL || size == 0)
      return false;
   if (YabLoadStateBuffer(data, size) != 0)
      return false;
   bios_skip_frames = 0;   /* [yabause] a loaded state ends the BIOS skip */
   retro_set_resolution();
   return true;
}

void retro_cheat_reset(void)
{
   CheatClearCodes();
}

void retro_cheat_set(unsigned index, bool enabled, const char *code)
{
   (void)index;
   (void)enabled;
   (void)code;

   if (CheatAddARCode(code) == 0)
      return;
}

static int does_file_exist(const char *filename)
{
   struct stat st;
   int result = stat(filename, &st);
   return result == 0;
}

static void extract_basename(char *buf, const char *path, size_t size)
{
   char *ext;
   strncpy(buf, path_basename(path), size - 1);
   buf[size - 1] = '\0';

   ext = strrchr(buf, '.');
   if (ext)
      *ext = '\0';
}

/* The SH2, SCU and VDP2 registers are described with bit fields whose order
   depends on WORDS_BIGENDIAN: the big-endian variant assumes the compiler
   allocates bit fields from the most significant bit (as GCC on PowerPC
   does). Report a compiler that does it the other way round. */
static void check_bitfield_order(void)
{
   sh2regs_struct r;
   memset(&r, 0, sizeof(r));
   r.SR.all = 1; /* T flag */
   if (r.SR.part.T != 1 && log_cb)
      log_cb(RETRO_LOG_ERROR, "Yabause: the bit-field order of this compiler does not match "
             "the WORDS_BIGENDIAN setting, the emulated registers will be wrong\n");
}

#if YAB_PERF_ENABLED
/* Salida de las lineas [PERF] (ver yab_perf.h). */
static void yab_perf_log_sink(const char *line)
{
   if (log_cb)
      log_cb(RETRO_LOG_INFO, "%s\n", line);
}
#endif

void retro_init(void)
{
   struct retro_log_callback log;
   const char *dir = NULL;

   char save_dir[PATH_MAX];
   uint64_t serialization_quirks;
   unsigned level;
   log_cb                   = NULL;
   if (audio_ring_lock == NULL)
      audio_ring_lock = slock_new();
   audio_ring_r = audio_ring_w = 0;
   perf_get_cpu_features_cb = NULL;
   /* [yabause] raw host structures: a state loads in another session of the same build, not on a host of
      the other endianness (the header says which; YabLoadStateStream refuses it) */
   serialization_quirks = RETRO_SERIALIZATION_QUIRK_ENDIAN_DEPENDENT | RETRO_SERIALIZATION_QUIRK_PLATFORM_DEPENDENT;
   /* Performance level for interpreter CPU core is 16 */
   level                    = 16;

   if (environ_cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log))
      log_cb = log.log;

#if YAB_PERF_ENABLED
   yab_perf_set_log(yab_perf_log_sink);
   if (log_cb)
      log_cb(RETRO_LOG_INFO, "[PERF] medidor de rendimiento activo (YAB_PERF_ENABLED)\n");
#endif

   check_bitfield_order();

   if (environ_cb(RETRO_ENVIRONMENT_GET_PERF_INTERFACE, &perf_cb))
      perf_get_cpu_features_cb = perf_cb.get_cpu_features;

   if (environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &dir) && dir)
   {
      strncpy(g_system_dir, dir, sizeof(g_system_dir));
   }

   if (environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &dir) && dir)
   {
      strncpy(g_save_dir, dir, sizeof(g_save_dir));
   }

   snprintf(save_dir, sizeof(save_dir), "%s%cyabasanshiro%c", g_save_dir, slash, slash);
   path_mkdir(save_dir);

   if (environ_cb(RETRO_ENVIRONMENT_GET_INPUT_BITMASKS, NULL))
      libretro_supports_bitmasks = true;

   environ_cb(RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL, &level);

   environ_cb(RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS, &serialization_quirks);
}

#if defined(YAB_YGL_RENDER)
/* 1 when the GPU renderer can be used: the Direct3D 9 device of Salvia, or a
   current OpenGL context in the YGL_REAL_GL build (test harness) */
static int ygl_attach(void)
{
   void *device = NULL;
   if (!g_ygl_gpu)
   {
      log_cb(RETRO_LOG_INFO, "Yabause: software renderer (core option)\n");
      return 0;
   }
#if !defined(YGL_REAL_GL)
   if (!environ_cb(RETRO_ENVIRONMENT_SALVIA_GET_D3D_DEVICE, &device) || device == NULL)
   {
      log_cb(RETRO_LOG_INFO, "Yabause: no Direct3D device from the frontend, software renderer\n");
      return 0;
   }
#endif
   if (!YglSubAttach(device))
   {
      log_cb(RETRO_LOG_WARN, "Yabause: the GPU renderer cannot start, software renderer\n");
      return 0;
   }
   log_cb(RETRO_LOG_INFO, "Yabause: GPU renderer\n");
   return 1;
}

#endif
bool retro_load_game_common()
{
   enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_XRGB8888;
   audio_agc_reset();   /* [yabause] new game: measure its level again */
   if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt))
      return false;
#if defined(YAB_SOFT_RENDER)
#if defined(YAB_YGL_RENDER)
   /* GPU renderer (Yabause master, src/ygl_master) when the frontend gives a
      device; VIDSoft otherwise */
   yinit.vidcoretype               = ygl_attach() ? VIDCORE_YGL : VIDCORE_SOFT;
#else
   yinit.vidcoretype               = VIDCORE_SOFT;
#endif
#else
   if (!retro_init_hw_context())
      return false;

   yinit.vidcoretype               = VIDCORE_OGL;
#endif
   yinit.percoretype               = PERCORE_LIBRETRO;
   yinit.sh2coretype               = g_sh2coretype;
   yinit.sndcoretype               = SNDCORE_LIBRETRO;
#ifdef HAVE_MUSASHI
   yinit.m68kcoretype              = M68KCORE_MUSASHI;
#else
   yinit.m68kcoretype              = M68KCORE_C68K;
#endif
   yinit.mpegpath                  = NULL;
   yinit.frameskip                 = g_frame_skip;
   /* The frontend paces the frames. The core's own limiter (vdp2.cpp frameSkipAndLimit) would
      wait a second time, partly by spinning; it only runs when auto-frameskip needs its timing. */
   yinit.framelimit                = g_frame_skip ? 0 : 1;
   yinit.rbg_resolution_mode       = g_rbg_resolution_mode;
   yinit.rbg_use_compute_shader    = g_rbg_use_compute_shader;
   yinit.usethreads                = 0;
   yinit.rotate_screen             = 0;
   yinit.skip_load                 = 0;
   yinit.polygon_generation_mode   = polygon_mode;
   yinit.extend_backup             = 0;
   yinit.buppath                   = bup_path;
   yinit.use_new_scsp              = 1;
   yinit.scsp_sync_count_per_frame = 1;
   yinit.extend_backup             = 1;
   yinit.scsp_main_mode            = 1;
   yinit.videoformattype           = VIDEOFORMATTYPE_NTSC;
   yinit.video_filter_type         = 0;

#if defined(YAB_SOFT_RENDER)
   /* Without a hardware context there is no context_reset callback: start
      the emulator now. */
   if (YabauseInit(&yinit) != 0)
      return false;
   renderer_running = true;
   yab_state_size = 0;      /* [yabause] measured again for this game */
   yab_set_memory_maps();
   yab_apply_region();      /* [yabause] 50 Hz for PAL discs */
   OSDChangeCore(OSDCORE_DUMMY);
   retro_set_resolution();
#if defined(YAB_YGL_RENDER)
   if (VIDCore && VIDCore->id == VIDCORE_YGL)
      YglSubRelease();
#endif
#endif

   return true;
}

static struct retro_input_descriptor input_desc[] = {
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 1, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 1, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 1, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 1, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 2, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 2, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 2, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 2, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 2, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 3, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 3, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 3, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 3, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 3, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 4, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 4, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 4, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 4, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 4, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 5, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 5, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 5, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 5, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 5, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 6, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 6, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 6, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 6, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 6, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 7, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 7, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 7, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 7, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 7, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 8, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 8, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 8, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 8, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 8, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 9, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 9, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 9, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 9, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 9, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 10, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 10, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 10, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 10, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 10, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "D-Pad Left" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "D-Pad Up" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "D-Pad Down" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,     "B" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,     "X" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,     "C" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,     "A" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,     "Y" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,     "Z" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,    "L" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,    "R" },
   { 11, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
   { 11, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Analog X" },
   { 11, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y" },
   { 11, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Analog X (Right)" },
   { 11, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Analog Y (Right)" }, 

   { 0 },
};

bool retro_load_game(const struct retro_game_info *info)
{
   if (!info)
      return false;

   check_variables();

   snprintf(full_path, sizeof(full_path), "%s", info->path);
   /* [yabause] A .bin given directly (the frontend lists it next to its .cue) was opened as a single data
      track, so the CD audio tracks were missing: no music in Darius Gaiden. Use the .cue of the same name
      when there is one. */
   {
      const size_t len = strlen(full_path);
      if (len > 4 && full_path[len - 4] == '.' &&
          (full_path[len - 3] | 0x20) == 'b' && (full_path[len - 2] | 0x20) == 'i' && (full_path[len - 1] | 0x20) == 'n')
      {
         char cue[PATH_MAX];
         snprintf(cue, sizeof(cue), "%s", full_path);
         memcpy(cue + len - 3, "cue", 3);
         if (does_file_exist(cue) != 1)
            memcpy(cue + len - 3, "CUE", 3);
         if (does_file_exist(cue) == 1)
         {
            log_cb(RETRO_LOG_INFO, "using %s instead of the .bin\n", cue);
            snprintf(full_path, sizeof(full_path), "%s", cue);
         }
      }
   }
   snprintf(bios_path, sizeof(bios_path), "%s%csaturn_bios.bin", g_system_dir, slash);
   if (does_file_exist(bios_path) != 1)
   {
      log_cb(RETRO_LOG_WARN, "%s NOT FOUND\n", bios_path);
      snprintf(bios_path, sizeof(bios_path), "%s%csega_101.bin", g_system_dir, slash);
      if (does_file_exist(bios_path) != 1)
      {
         log_cb(RETRO_LOG_WARN, "%s NOT FOUND\n", bios_path);
         snprintf(bios_path, sizeof(bios_path), "%s%cmpr-17933.bin", g_system_dir, slash);
         if (does_file_exist(bios_path) != 1)
         {
            log_cb(RETRO_LOG_WARN, "%s NOT FOUND\n", bios_path);
         }
      }
   }

   // Real bios is REQUIRED, even if we support HLE bios
   // HLE bios is deprecated and causing more issues than it solves
   // No "autoselect HLE when bios is missing" ever again !
   if (does_file_exist(bios_path) != 1)
   {
      log_cb(RETRO_LOG_ERROR, "We are missing the bios, ABORTING\n");
      return false;
   }
   if (hle_bios_force)
   {
      log_cb(RETRO_LOG_WARN, "HLE bios is enabled, this is for debugging purpose only, expect lots of issues\n");
   }

   snprintf(bup_path, sizeof(bup_path), "%s%cyabasanshiro%cbackup.bin", g_save_dir, slash, slash);


   environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, input_desc);

   yinit.cdcoretype       = CDCORE_ISO;
   yinit.cdpath           = full_path;
   yinit.biospath         = (hle_bios_force ? NULL : bios_path);
   g_emulated_bios        = hle_bios_force ? 1 : 0;
   yinit.carttype         = addon_cart_type;
   yinit.cartpath         = "\0";

   return retro_load_game_common();
}

bool retro_load_game_special(unsigned game_type, const struct retro_game_info *info, size_t num_info)
{
   return false;
}

void retro_unload_game(void)
{
#if !defined(YAB_SOFT_RENDER)
   if (!renderer_running)
      VIDCore->Init();
#endif
#if defined(YAB_YGL_RENDER)
   /* Salvia: the texture is going away, back to its own path (env 30003
      with NULL), before the renderer frees it */
   if (VIDCore && VIDCore->id == VIDCORE_YGL)
   {
      struct salvia_d3d_texture t;
      t.texture = NULL;
      t.width = 0;
      t.height = 0;
      environ_cb(RETRO_ENVIRONMENT_SALVIA_SET_D3D_TEXTURE, &t);
   }
#endif
   YabauseDeInit();
#if defined(YAB_YGL_RENDER)
   YglSubRelease();
   YglSubDetach();   /* [yabause] everything the renderer made on the device (glsub_d3d9.cpp) */
#endif
   renderer_running = false;
   yab_state_size = 0;   /* [yabause] */
}

/* [yabause] The video format follows the region of the disc, which SmpcRecheckRegion reads from the
   disc header during YabauseInit (area codes A, E and L: SMPC 0xA, 0xC, 0xD are the PAL ones). The core
   started every game as NTSC (yinit.videoformattype), so a European disc ran at 60 Hz with 263 lines.
   YabauseSetVideoFormat switches lines, frame time and sound (ScspChangeVideoFormat); the frontend reads
   the 50 Hz from retro_get_system_av_info after retro_load_game. */
static void yab_apply_region(void)
{
   int pal = 0;
   if (SmpcInternalVars != NULL)
   {
      const u8 r = SmpcInternalVars->regionid;
      pal = (r == 0xA || r == 0xC || r == 0xD);
   }
   if (pal != (yabsys.IsPal ? 1 : 0))
      YabauseSetVideoFormat(pal ? VIDEOFORMATTYPE_PAL : VIDEOFORMATTYPE_NTSC);
   if (log_cb)
      log_cb(RETRO_LOG_INFO, "Saturn region %X: %s, %d Hz\n", SmpcInternalVars ? SmpcInternalVars->regionid : 0,
             pal ? "PAL" : "NTSC", pal ? 50 : 60);
}

unsigned retro_get_region(void)
{
   return yabsys.IsPal ? RETRO_REGION_PAL : RETRO_REGION_NTSC;   /* [yabause] set by yab_apply_region */
}

unsigned retro_api_version(void)
{
    return RETRO_API_VERSION;
}

/* [yabause] RetroAchievements: the system RAM is the 2 MB block of both work RAMs, low (0x000000) then
   high (0x100000), the layout of Beetle Saturn and of the rcheevos regions of the Saturn. Each 16-bit
   word is kept in host order (T2 memory), so on a little-endian host the bytes are swapped as in Beetle
   Saturn, where the sets are made; on the Xbox 360 the frontend swaps them (XOR 1). The backup RAM stays
   with the core (backup.bin), no SAVE_RAM. */
static int yab_wram_contiguous(void)
{
   return renderer_running && LowWram != NULL && HighWram == LowWram + 0x100000;
}

void *retro_get_memory_data(unsigned id)
{
   if ((id & RETRO_MEMORY_MASK) == RETRO_MEMORY_SYSTEM_RAM && yab_wram_contiguous())
      return LowWram;
   return NULL;
}

size_t retro_get_memory_size(unsigned id)
{
   if ((id & RETRO_MEMORY_MASK) == RETRO_MEMORY_SYSTEM_RAM && yab_wram_contiguous())
      return 0x200000;
   return 0;
}

/* The same RAM for frontends that use memory maps (RetroArch): Saturn addresses of both work RAMs. */
static void yab_set_memory_maps(void)
{
   static struct retro_memory_descriptor desc[2];
   static struct retro_memory_map map;
   if (!yab_wram_contiguous())
      return;
   memset(desc, 0, sizeof(desc));
   desc[0].flags = RETRO_MEMDESC_SYSTEM_RAM;
   desc[0].ptr = LowWram;
   desc[0].start = 0x00200000;
   desc[0].len = 0x100000;
   desc[1].flags = RETRO_MEMDESC_SYSTEM_RAM;
   desc[1].ptr = HighWram;
   desc[1].start = 0x06000000;
   desc[1].len = 0x100000;
   map.descriptors = desc;
   map.num_descriptors = 2;
   environ_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &map);
}

void retro_deinit(void)
{
   libretro_supports_bitmasks = false;
   if (audio_ring_lock)
      slock_free(audio_ring_lock);
   audio_ring_lock = NULL;
}

void retro_reset(void)
{
   YabauseReset();
   bios_skip_frames = -1;   /* [yabause] the BIOS skip starts again */
   VdpResume();
   // The following function crashes the core when you use "restart"
   //YabauseResetButton();
}

#if defined(YAB_SOFT_RENDER)
void reset_global_gl_state() {}
#else
void reset_global_gl_state()
{
   glUseProgram(0);
   glGetError();
   glBindBuffer(GL_ARRAY_BUFFER, 0);
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
   glDisableVertexAttribArray(0);
   glDisableVertexAttribArray(1);
   glDisableVertexAttribArray(2);
   glDisable(GL_DEPTH_TEST);
   glDisable(GL_SCISSOR_TEST);
   glDisable(GL_STENCIL_TEST);
   glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);   
}
#endif

/* [yabause] vdp2.cpp frameSkipAndLimit: the frontend paces the frames; the time spent outside
   retro_run is not the core's */
extern int g_fs_paced;
extern u64 g_frontend_ticks;
static u64 retro_run_exit = 0;

void retro_run(void)
{
   unsigned i;
   bool updated  = false;
   {
      const u64 now = YabauseGetTicks();
      if (retro_run_exit != 0)
         g_frontend_ticks += now - retro_run_exit;
      g_fs_paced = 1;
   }
#if YAB_PERF_ENABLED
   yab_perf_frame_begin();
#endif
   one_frame_rendered = false;

   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated)
   {
      int prev_resolution_mode = resolution_mode;
      int prev_multitap[2];
      prev_multitap[0] = multitap[0];
      prev_multitap[1] = multitap[1];
      check_variables();
      if(prev_resolution_mode != resolution_mode)
         retro_set_resolution();
      // Unlike Kronos, this core dislike changing tesselation on the fly
      //VIDCore->SetSettingValue(VDP_SETTING_POLYGON_MODE, polygon_mode);
      VIDCore->SetSettingValue(VDP_SETTING_RBG_RESOLUTION_MODE, g_rbg_resolution_mode);
      VIDCore->SetSettingValue(VDP_SETTING_RBG_USE_COMPUTESHADER, g_rbg_use_compute_shader);
      if(PERCore && (prev_multitap[0] != multitap[0] || prev_multitap[1] != multitap[1]))
         PERCore->Init();
      /* the internal frame limiter only runs for auto-frameskip (see retro_load_game_common) */
      if(g_frame_skip == 1)
      {
         VDP2SetFrameLimit(0);
         EnableAutoFrameSkip();
      }
      else
      {
         VDP2SetFrameLimit(1);
         DisableAutoFrameSkip();
      }
   }

   //YabauseExec(); runs from handle events
   if(PERCore)
   {
      if (bios_skip_frames < 0)   /* [yabause] after loading or a reset */
      {
         g_yab_ip_started = 0;
         bios_skip_frames = g_yab_skip_bios ? BIOS_SKIP_MAX : 0;
      }
      if (bios_skip_frames > 0)
         bios_skip_run();
      else
         PERCore->HandleEvents();
   }

   /* audio produced by the sound thread during this frame */
   audio_ring_flush();

#if defined(YAB_YGL_RENDER)
   /* the frontend's Direct3D device back (ygl_master/glsub_d3d9.cpp) */
   if (VIDCore && VIDCore->id == VIDCORE_YGL)
      YglSubRelease();
#endif

   // If no frame rendered, dupe
   if(!one_frame_rendered)
      video_cb(NULL, current_width, current_height, 0);

   reset_global_gl_state();
#if YAB_PERF_ENABLED
   yab_perf_frame_end();
#endif
   retro_run_exit = YabauseGetTicks();
}

#ifdef ANDROID
#include <wchar.h>

size_t mbstowcs(wchar_t *pwcs, const char *s, size_t n)
{
   if (!pwcs)
      return strlen(s);
   return mbsrtowcs(pwcs, &s, n, NULL);
}

size_t wcstombs(char *s, const wchar_t *pwcs, size_t n)
{
   return wcsrtombs(s, &pwcs, n, NULL);
}

#endif
