/* ==========================================================================
 * Parte comun de todos los cores de Salvia compilados como DLL.
 *
 * El core en si es su biblioteca estatica de siempre (p.ej. gambatte-libretro.lib):
 * el proyecto DLL solo la enlaza con libretro_core.def, que exporta sus retro_*
 * por ordinal.  Aqui va lo que no sale de la biblioteca: la version del contrato,
 * para que Salvia rechace una DLL de otra version (src/libretro/coredll_abi.h).
 *
 * No hace falta DllMain: la que trae la biblioteca C, a la que llama
 * _DllMainCRTStartup, inicializa y libera la del core.
 * ========================================================================== */

#include <coredll_abi.h>

unsigned salvia_core_abi(void)
{
	return SALVIA_CORE_ABI;
}
