# YabaSanshiro libretro para Visual Studio 2010 (Win32 y Xbox 360)

Proyecto: `vs2010/yabasanshiro/yabasanshiro.vcxproj` (biblioteca estática
`yabasanshiro_libretro.lib`, configuraciones Debug/Release para Win32 y Xbox 360).

## Qué se compila

- Núcleo: intérprete SH2 (`sh2int.c`), SCU, SCSP (68000 con Musashi), CD block,
  SMPC, VDP1/VDP2 y el renderizador por software **VIDSoft** + Titan.
- No entran: OpenGL/Vulkan, el dynarec devMiyax, CHD (no hay libchdr),
  PlayRecorder, interfaz web. Los símbolos que el núcleo usa de esas partes
  están en `src/libretro/libretro_stubs.c`.
- `YAB_SOFT_RENDER` hace que `libretro.c` entregue cada fotograma en XRGB8888
  con `video_cb` (sin contexto de hardware) y arranque el emulador en
  `retro_load_game`.

## Defines

| Común | `__LIBRETRO__ NO_CLI HAVE_MUSASHI=1 IMPROVED_SAVESTATES VERSION="2.5.1" HAVE_STDINT_H=1 HAVE_C99_VARIADIC_MACROS=1 HAVE_FLOORF=1 YAB_SOFT_RENDER=1 _CRT_SECURE_NO_WARNINGS` |
|---|---|
| Win32 | `WIN32 _WINDOWS HAVE_WFOPEN` |
| Xbox 360 | `WIN32 _XBOX WORDS_BIGENDIAN MSB_FIRST` (sin `_WINDOWS`: no hay mapeo de ficheros) |

Todas las configuraciones fuerzan `src/libretro/vs2010/yab_vs2010_compat.h` (/FI).
La Xbox 360 añade `src/libretro/vs2010/xbox` al include path (`windows.h` -> `xtl.h`).

## Capa de compatibilidad

- `src/libretro/vs2010/yab_vs2010_compat.h`: `compat/msvc.h` de libretro-common,
  `inline` en C, `struct timespec`/`clock_gettime`, `stricmp`, `strtok_r`.
- `src/libretro/vs2010/include/inttypes.h`: macros `PRI*` (VS2010 no la trae).
- `src/yab_atomic.h`: `__atomic_*` y `std::atomic` (32 y 64 bits) para MSVC < 2012.
- `src/yab_pthread.h`: mutex/cond/self estáticos para MSVC (XP y Xbox 360 no
  tienen variables de condición nativas).
- `src/libretro/vs2010/yab_vs2010_port.c`: implementación de lo anterior con
  Interlocked*, `__lwsync`/`__sync` en Xbox 360, secciones críticas y eventos.
- `src/thr-rthreads.c`: hilos de yabause sobre rthreads (Win32, Xbox 360 y POSIX).

## Cosas a comprobar en el XDK

- Al arrancar, `retro_init` comprueba el orden de los campos de bits; si el
  compilador no los asigna desde el bit más significativo sale en el log:
  "the bit-field order of this compiler does not match the WORDS_BIGENDIAN setting".
- Se asume que el XDK trae `stdint.h`, `direct.h`, `strtok_s` e
  `InterlockedCompareExchange64` y que su `time.h` no define `struct timespec`.
- Pila de los hilos: rthreads usa `CreateThread(NULL, 0, ...)` (pila por defecto).

## Medidor de rendimiento ([PERF])

Desactivado por defecto: `YAB_PERF_ENABLED=0` en las definiciones del proyecto
(C/C++ > Preprocesador). Con `YAB_PERF_ENABLED=1` el core escribe en el log
(nivel INFO) cada 60 frames:

```
[PERF] 60fr 1000ms fps=60.0 | run=.. gap=.. max=.. | ovh~.. probes=.. | top: msh2 41% titan 12% ...
[PERF/CPU] msh2 ssh2 onchip scu dsp smpc cdb cdio scsp hbl vblin vblout input other
[PERF/VID] v1 v1spr v1dist v1poly v1line v1erase v2spr v2nbg v2rbg v2misc titan swap vidcb limit
[PERF/SND] busy=..% 68k gen out (cb) pace spins lock
[PERF/CNT] sh2exec v1cmd cdsect samples limwait offthr unbal
[PERF/SLOW] (frames de mas de 33 ms, con los cubos de mas de 1 ms)
```

- Todos los valores son milisegundos medios por frame emulado.
- `run` es el tiempo dentro de `retro_run`; `gap`, el del frontend entre dos
  llamadas. Los cubos de CPU y VID son tiempo exclusivo y suman `run`.
- `limit` es el limitador de fotogramas interno del core.
- `[PERF/SND]` es el hilo del 68K/SCSP: `pace` es el tiempo de espera de ritmo y
  `spins`, las vueltas por frame de ese bucle.
- `ovh` es el coste estimado de las propias mediciones (va incluido en `run`).
- Con 0 las macros quedan vacías: no hay coste. Detalles en `src/yab_perf.h` y
  `src/yab_perf.c`.
