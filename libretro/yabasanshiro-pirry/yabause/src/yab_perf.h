/*
 * yab_perf.h - medidor de rendimiento por subsistema (logs [PERF]).
 *
 * Interruptor de compilacion: YAB_PERF_ENABLED (por defecto 0).
 *   0 -> todas las macros YPERF_* quedan vacias: ni llamadas a
 *        QueryPerformanceCounter, ni acumuladores, ni texto. Coste cero.
 *   1 -> cada 60 frames se escriben por el log del core (RETRO_LOG_INFO)
 *        unas lineas [PERF], [PERF/CPU], [PERF/VID], [PERF/SND] y
 *        [PERF/CNT] con la media por frame en milisegundos.
 * Para activarlo: anadir YAB_PERF_ENABLED=1 a las definiciones del
 * preprocesador del vcxproj (o cambiar el 0 de abajo).
 *
 * MODELO
 * Hilo principal (el que llama a retro_run): pila de tiempo EXCLUSIVO.
 * YPERF_PUSH(b) carga el tiempo transcurrido al cubo que estaba arriba y
 * empieza a contar para b; YPERF_POP() carga a b y vuelve al anterior.
 * Asi un Vdp1Draw disparado por una escritura del SH2 maestro cuenta en
 * vdp1 y NO en msh2, y la suma de todos los cubos es exactamente el tiempo
 * dentro de retro_run. Lo que no esta instrumentado cae en "other".
 * Las llamadas desde otro hilo se ignoran (contador "offthr").
 *
 * Hilo SCSP/68K: cubos INCLUSIVOS propios (YPERF_T_BEGIN/END). Cada cubo lo
 * escribe un solo hilo; el hilo principal solo lee y calcula diferencias
 * con la lectura anterior (u32 en modulo 2^32), sin poner a cero, asi no
 * hay carreras de escritura. Los contadores YPERF_COUNT siguen el mismo
 * esquema.
 *
 * Todo el codigo es C89 (sin declaraciones mezcladas en las macros).
 */
#ifndef YAB_PERF_H
#define YAB_PERF_H

#ifndef YAB_PERF_ENABLED
#define YAB_PERF_ENABLED 0
#endif

#include "core.h"               
#include "yab_prof.h"   /* [yabause] deep probes (YAB_PERF_DEEP) */

#ifdef __cplusplus
extern "C" {
#endif

/* Cubos del hilo principal (tiempo exclusivo). El orden es el de impresion. */
enum {
   YPERF_OTHER = 0, /* bucle de emulacion y todo lo no instrumentado     */
   YPERF_INPUT,     /* input_poll + lectura de mandos                    */
   YPERF_MSH2,      /* SH2 maestro (interprete + accesos a memoria)      */
   YPERF_SSH2,      /* SH2 esclavo                                       */
   YPERF_ONCHIP,    /* FRT/WDT/DMA internos de los SH2                   */
   YPERF_SCU,       /* SCU: timers y DMA                                 */
   YPERF_SCUDSP,    /* SCU DSP                                           */
   YPERF_SMPC,      /* SMPC                                              */
   YPERF_CDB,       /* bloque CD (Cs2Exec)                               */
   YPERF_CDIO,      /* lectura de sectores de la imagen (disco)          */
   YPERF_SCSP,      /* parte del SCSP en el hilo principal               */
   YPERF_HBL,       /* Vdp2HBlankIN/OUT                                  */
   YPERF_VBLIN,     /* Vdp2VBlankIN (resto)                              */
   YPERF_VBLOUT,    /* Vdp2VBlankOUT (resto)                             */
   YPERF_V1,        /* VDP1: recorrido de la lista de comandos           */
   YPERF_V1SPR,     /* VDP1: sprites normales y escalados                */
   YPERF_V1DIST,    /* VDP1: sprites distorsionados                      */
   YPERF_V1POLY,    /* VDP1: poligonos                                   */
   YPERF_V1LINE,    /* VDP1: lineas y polilineas                         */
   YPERF_V1ERASE,   /* VDP1: borrado del framebuffer                     */
   YPERF_V2SPR,     /* VDP2: capa de sprites (framebuffer VDP1)          */
   YPERF_V2NBG,     /* VDP2: NBG0..NBG3                                  */
   YPERF_V2RBG,     /* VDP2: RBG0 (rotacion)                             */
   YPERF_V2MISC,    /* VDP2: resto de DrawScreens (TitanErase, ...)      */
   YPERF_TITAN,     /* TitanRender (composicion de prioridades)          */
   YPERF_SWAP,      /* conversion RGBA -> XRGB8888                       */
   YPERF_VIDCB,     /* video_cb del frontend                             */
   YPERF_LIMIT,     /* frameSkipAndLimit (limitador interno: espera)     */
   YPERF_V2UP,      /* YGL: subida de VRAM/CRAM del VDP2 a la GPU         */
   YPERF_YR1,       /* YGL: YglRenderVDP1 (dibujo del framebuffer VDP1)   */
   YPERF_YR2,       /* YGL: YglRender (composicion VDP2 + presentacion)   */
   YPERF_COUNT_MAIN
};

/* Cubos del hilo SCSP/68K (tiempo inclusivo, un escritor). */
enum {
   YPERF_T_68K = 0, /* MM68KExec                                         */
   YPERF_T_GEN,     /* new_scsp_exec / scsp_update_timer                 */
   YPERF_T_OUT,     /* ScspExecAsync (mezcla + envio)                    */
   YPERF_T_CB,      /* SNDCore->UpdateAudio -> audio_batch_cb (de OUT)   */
   YPERF_T_PACE,    /* espera de ritmo (bucle con Sleep(0)/yield)        */
   YPERF_T_LOCK,    /* aparcado por savestate/reset                      */
   YPERF_COUNT_THR
};

/* Contadores (u32, un escritor por contador). */
enum {
   YPERF_C_SH2EXEC = 0, /* llamadas a SH2Exec                            */
   YPERF_C_V1CMD,       /* comandos VDP1 procesados                      */
   YPERF_C_CDSECT,      /* sectores leidos de la imagen                  */
   YPERF_C_SPIN,        /* vueltas del bucle de espera del hilo SCSP     */
   YPERF_C_SAMPLES,     /* muestras de audio entregadas al frontend      */
   YPERF_C_LIMWAIT,     /* frames en los que el limitador interno espero */
   YPERF_C_IDLEM,       /* slices del SH2 maestro saltados (bucle ocioso) */
   YPERF_C_IDLES,       /* slices del SH2 esclavo saltados (bucle ocioso) */
   YPERF_COUNT_CNT
};

#if YAB_PERF_ENABLED

void yab_perf_push(int bucket);
void yab_perf_pop(void);
void yab_perf_switch(int bucket);

u32 yab_perf_tick32(void);
extern volatile u32 yab_perf_thr_t0[YPERF_COUNT_THR];
extern volatile u32 yab_perf_thr_acc[YPERF_COUNT_THR];
extern volatile u32 yab_perf_cnt[YPERF_COUNT_CNT];

/* libretro.c */
void yab_perf_set_log(void (*sink)(const char *line));
void yab_perf_frame_begin(void);
void yab_perf_frame_end(void);

#define YPERF_PUSH(b)      yab_perf_push(b)
#define YPERF_POP()        yab_perf_pop()
#define YPERF_SWITCH(b)    yab_perf_switch(b)
#define YPERF_COUNT(c, n)  (yab_perf_cnt[(c)] += (u32)(n))
#define YPERF_T_BEGIN(b)   (yab_perf_thr_t0[(b)] = yab_perf_tick32())
#define YPERF_T_END(b)     (yab_perf_thr_acc[(b)] += yab_perf_tick32() - yab_perf_thr_t0[(b)])

#else

#define YPERF_PUSH(b)      ((void)0)
#define YPERF_POP()        ((void)0)
#define YPERF_SWITCH(b)    ((void)0)
#define YPERF_COUNT(c, n)  ((void)0)
#define YPERF_T_BEGIN(b)   ((void)0)
#define YPERF_T_END(b)     ((void)0)

#endif /* YAB_PERF_ENABLED */

#ifdef __cplusplus
}
#endif

#endif /* YAB_PERF_H */
