#include "sync.h"
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <utils/logger.h>
#include <io/presentclock.h>

#ifdef _XBOX
#include <xtl.h>
#elif defined(WIN)
#include <windows.h>
#include <xmmintrin.h>
/* SDL_XBOX_SetPresentInterval / SDL_XBOX_SetAdaptiveVSync: en Windows los da
 * la capa D3D9 propia, con los mismos nombres que en Xbox (no-ops). */
#include <video/win_d3d9.h>
#endif

#include <audio/audiorate.h>

/* Maxima diferencia (relativa) entre el ritmo del core y un numero entero de
 * vblanks para que el juego se ate al panel.  El audio se corrige con el mismo
 * factor, asi que el cambio de tono es como mucho este: 1% (un sexto de
 * semitono). */
#define MAX_TIMING_SKEW         0.01

/* Presentaciones seguidas que se pueden omitir por frames duplicados, para que
 * el overlay (FPS, mensajes, mira) no se congele si un core manda muchos. */
#define MAX_DUPED_SIN_PRESENTAR 5

/* Tope de cada espera de vblank (ms): si el reloj de presentacion deja de
 * latir (cambio de modo de video) se sigue en vez de colgar el frontend. */
#define VBLANK_ESPERA_MAX_MS    100

/* Re-ancla del planificador para acotar la aritmetica de frame * r. */
#define FRAMES_REANCLA          65536u

Sync::Sync(const int* modoCfg, AudioRateControl* rate)
{
	modoConfig  = modoCfg;
	modo        = modoCfg ? *modoCfg : SYNC_TO_VIDEO;
	coreFps     = FPS_DESIRED;
	ffActivo    = false;
	ffMult      = 1.0f;
	audioRate   = rate;

	audioCb            = NULL;
	catchUp            = false;
	coreDuplicado      = false;
	duplicadosSeguidos = 0;

	configurado = false;
	cfgEnJuego  = false;
	conRitmo    = true;
	porVblanks  = false;
	refresco    = 0.0;
	r           = 1.0;
	periodoMs   = 1000.0 / FPS_DESIRED;
	intervalo   = -1;     /* -1 = aun sin aplicar: el primer configure lo fija */
	adaptativo  = -1;
	skew        = 1.0;

	anclado             = false;
	frame               = 0;
	vblAncla            = 0;
	cpuAncla            = 0.0;
	finDeGrupo          = true;
	sinEsperaVbl        = 0;
	esperaExtraCooldown = 0;

	/* Contadores para el overlay */
	fps         = FPS_DESIRED;
	g_actualFps = FPS_DESIRED;
	utilization = 0.0f;
	memset(fpsText, 0, sizeof(fpsText));
	memset(cpuText, 0, sizeof(cpuText));
	sprintf(fpsText, FPS_FORMAT, g_actualFps);
	sprintf(cpuText, CPU_FORMAT, utilization);
	fpsFrames          = 0;
	fpsWindowStartTick = 0;
#if defined(_XBOX) || defined(WIN)
	cpuPrev100ns       = 0;
	wallPrevRaw        = 0;
	cpuPrevValid       = false;
#endif

#ifdef SYNC_STATS
	statIni = 0.0;
	statFrames = statPresents = statTarde = statVblIni = 0;
	statEsperaMs = 0.0;
#endif
}

/* ===========================================================================
 * Configuracion
 * =========================================================================== */

void Sync::setCoreFps(double fpsCore) {
	if (fpsCore > 0.0) {
		coreFps = fpsCore;
		fps     = (float)fpsCore;
	}
	configurado = false;
}

void Sync::setFastForward(bool activo, float mult) {
	ffActivo    = activo;
	ffMult      = (mult > 0.0f) ? mult : 1.0f;
	configurado = false;
}

void Sync::setAudioStatusCallback(retro_audio_buffer_status_callback_t cb) {
	audioCb = cb;
	if (!cb) catchUp = false;
}

void Sync::resetGame() {
	audioCb            = NULL;
	catchUp            = false;
	coreDuplicado      = false;
	duplicadosSeguidos = 0;
	ffActivo           = false;
	ffMult             = 1.0f;
	configurado        = false;
}

/* Tras un Reset del device D3D (p. ej. al cambiar el refresco del panel): el
 * Reset devuelve el intervalo de presentacion y el present inmediato a los
 * valores de D3D_PP, y configure() solo los aplica cuando cambian.  Se olvida
 * lo aplicado para que se reapliquen, y se reconfigura para releer el
 * refresco. */
void Sync::invalidateDeviceState() {
	intervalo   = -1;
	adaptativo  = -1;
	configurado = false;
}

/* Recalcula la configuracion si ha cambiado el modo pedido, el fps del core,
 * el avance rapido o si se entra o se sale del juego. */
void Sync::actualizaConfig(bool enJuego) {
	if (modoConfig && *modoConfig != modo) {
		modo        = *modoConfig;
		configurado = false;
	}
	/* El contador de vblanks aun no latia cuando se configuro (arranque): en
	 * cuanto lo haga se pasa del reloj de CPU al de vblanks.  En Windows
	 * pc_vblanks() es siempre 0, asi que esto no se dispara nunca. */
	if (configurado && conRitmo && !porVblanks && refresco > 0.0 && pc_vblanks() != 0)
		configurado = false;
	if (!configurado || enJuego != cfgEnJuego)
		configure(enJuego);
}

/* === configure ===============================================================
 * Decide el reloj del frame (ver la tabla de sync.h) y aplica lo que depende de
 * el: el vsync del Present, el present inmediato del modo adaptativo y el
 * factor de tiempo del audio.  Solo corre cuando algo cambia. */
void Sync::configure(bool enJuego) {
	configurado = true;
	cfgEnJuego  = enJuego;

	const float  hz       = pc_refresh_hz();
	refresco              = (hz > 0.0f) ? (double)hz : 0.0;
	const int    m       = enJuego ? modo : SYNC_TO_VIDEO;   /* los menus, siempre por video */
	const bool   ff       = enJuego && ffActivo;

	double fpsEfec = enJuego ? coreFps : ((refresco > 0.0) ? refresco : (double)FPS_DESIRED);
	if (ff) fpsEfec *= ffMult;
	if (fpsEfec <= 0.0) fpsEfec = FPS_DESIRED;

	/* Audio y Ninguna no esperan: el reloj es el audio o no hay reloj. */
	conRitmo  = !enJuego || ff || m == SYNC_TO_VIDEO || m == SYNC_TO_VIDEO_ADAPT;
	periodoMs = 1000.0 / fpsEfec;
	r         = ((refresco > 0.0) ? refresco : (double)FPS_DESIRED) / fpsEfec;

	/* Atar el juego al panel si el ritmo esta a menos de MAX_TIMING_SKEW de un
	 * numero entero de vblanks.  skew = (refresco / n) / fpsCore = r / n. */
	double skewNuevo = 1.0;
	if (!ff) {
		const double n = floor(r + 0.5);
		if (n >= 1.0 && fabs(r - n) <= n * MAX_TIMING_SKEW) {
			if (enJuego && refresco > 0.0) skewNuevo = r / n;
			r = n;
		}
	}

	porVblanks = conRitmo && refresco > 0.0 && pc_vblanks() != 0 && r >= 0.05 && r <= 8.0;

	/* El factor de tiempo solo vale cuando el juego va al ritmo de los vblanks;
	 * con el reloj de CPU el juego corre a su fps exacto. */
	if (!porVblanks || !conRitmo) skewNuevo = 1.0;

	const int iv = conRitmo ? 1 : 0;
	const int ad = (enJuego && !ff && m == SYNC_TO_VIDEO_ADAPT) ? 1 : 0;
	if (iv != intervalo)  { SDL_XBOX_SetPresentInterval(iv); intervalo  = iv; }
	if (ad != adaptativo) { SDL_XBOX_SetAdaptiveVSync(ad);   adaptativo = ad; }
	if (audioRate && skewNuevo != skew) {
		audioRate->setTimingSkew(skewNuevo);
		skew = skewNuevo;
	}

	reancla();

	LOG_DEBUG("Sync: %s modo=%d ff=%d fps=%.4f panel=%.3f r=%.4f reloj=%s vsync=%d adapt=%d skew=%.5f\n",
		enJuego ? "juego" : "menu", m, ff ? 1 : 0, fpsEfec, refresco, r,
		!conRitmo ? "ninguno" : (porVblanks ? "vblanks" : "cpu"), iv, ad, skew);
}

void Sync::reancla() {
	anclado             = false;
	frame               = 0;
	sinEsperaVbl        = 0;
	esperaExtraCooldown = 0;
}

/* ===========================================================================
 * Por frame
 * =========================================================================== */

/* Antes de retro_run: el estado del anillo de audio, para el frameskip. */
void Sync::beginGameFrame(size_t audioUsado, size_t audioCapacidad) {
	/* La referencia es la consigna del DRC, no la capacidad.  Si no hay
	 * consigna todavia (arranque), se usa el 50% de la capacidad como antes. */
	const size_t target = (audioRate && audioRate->getTargetSamples() > 0)
	                      ? audioRate->getTargetSamples()
	                      : audioCapacidad / 2;

	/* El core interpreta `occupancy` como "cerca del 100 = buffer lleno", y
	 * muchos hacen frameskip cuando baja de un umbral fijo (25-40%).  Con la
	 * capacidad grande y la consigna baja, reportar usado/capacidad daria ~30%
	 * en regimen y dispararia frameskip sin motivo.  Se normaliza la CONSIGNA
	 * al 50%, que es el centro que esos cores esperaban del DRC antiguo. */
	unsigned ocup = 0;
	if (target > 0)
		ocup = (unsigned)(audioUsado * 50 / target);
	if (ocup > 100) ocup = 100;

	if (audioCb)
		audioCb(true, ocup, audioUsado < target / 2);

	/* Catch-up solo cuando el anillo esta por debajo del 80% de la consigna;
	 * si no, con una consigna baja (p.ej. 30 ms) el umbral fijo del 40% de la
	 * capacidad se cumpliria casi siempre y el core correria sin esperas. */
	catchUp = (audioCb != NULL) && audioCapacidad != 0 &&
	          target > 0 && audioUsado < target * 4 / 5;
}

void Sync::onVideoRefresh(bool duplicado) {
	coreDuplicado = duplicado;
}

/* Con r < 1 (avance rapido) varios frames comparten vblank: solo el ultimo de
 * cada grupo se presenta y espera.  Frame i -> vblank floor(i * r). */
bool Sync::calculaFinDeGrupo() const {
	if (!conRitmo || r >= 1.0 || (cfgEnJuego && catchUp))
		return true;
	const unsigned int i = anclado ? frame + 1 : 1;
	return floor((double)(i + 1) * r) > floor((double)i * r);
}

bool Sync::shouldPresent(bool enJuego) {
	actualizaConfig(enJuego);

	bool presenta = true;

	/* Frame que el core no ha dibujado (frameskip): no hay nada nuevo que
	 * presentar, y presentarlo haria esperar al vblank a un frame que el core
	 * se salto justo para ganar tiempo. */
	if (enJuego && coreDuplicado && duplicadosSeguidos < MAX_DUPED_SIN_PRESENTAR) {
		presenta = false;
		duplicadosSeguidos++;
	} else {
		duplicadosSeguidos = 0;
	}
	coreDuplicado = false;

	finDeGrupo = calculaFinDeGrupo();
	if (!finDeGrupo)
		presenta = false;

#ifdef SYNC_STATS
	if (presenta) statPresents++;
#endif
	return presenta;
}

/* === endFrame ================================================================
 * La UNICA espera del frame.  Se llama despues del Present (si lo hubo), asi
 * que la latencia de entrada es la minima: el frame ya esta en cola y aqui se
 * espera al vblank en el que se va a mostrar. */
void Sync::endFrame(bool enJuego, GameTicks& gameTicks) {
	const double ahora = Constant::getTicks();
	gameTicks.ticks++;
	gameTicks.dt       = (float)(ahora - gameTicks.lastTime);
	gameTicks.lastTime = ahora;

	actualizaConfig(enJuego);

#ifdef SYNC_STATS
	if (statIni == 0.0) { statIni = ahora; statVblIni = pc_vblanks(); }
	statFrames++;
	if (ahora - statIni >= 2000.0) {
		const unsigned vbl = pc_vblanks() - statVblIni;
		LOG_INFO("[SYNC] %u frames %u presents tarde=%u vbl/present=%.3f espera=%.2f ms/frame reloj=%s r=%.4f catchup=%d\n",
			statFrames, statPresents, statTarde,
			statPresents ? (double)vbl / (double)statPresents : 0.0,
			statEsperaMs / (double)statFrames,
			!conRitmo ? "ninguno" : (porVblanks ? "vblanks" : "cpu"), r, catchUp ? 1 : 0);
		statIni = ahora; statVblIni = pc_vblanks();
		statFrames = statPresents = statTarde = 0;
		statEsperaMs = 0.0;
	}
#endif

	/* Sin reloj (Audio, Ninguna) o recuperando con frameskip: no se espera, y el
	 * planificador se queda pegado al presente para no arrastrar deuda. */
	if (!conRitmo || (enJuego && catchUp)) {
		reancla();
		return;
	}

#ifdef SYNC_STATS
	const double t0 = Constant::getTicks();
#endif
	if (porVblanks) esperaVblank();
	else            esperaCpu();
#ifdef SYNC_STATS
	statEsperaMs += Constant::getTicks() - t0;
#endif
}

/* Pacer por vblanks: espera BLOQUEANTE al evento del vblank, sin girar. */
void Sync::esperaVblank() {
	const unsigned int ahora = pc_vblanks();

	if (!anclado) {
		vblAncla = ahora;
		frame    = 0;
		anclado  = true;
	}
	++frame;

	/* Frame intermedio de un grupo (avance rapido): ni se espera. */
	if (!finDeGrupo)
		return;

	const unsigned int objetivo = vblAncla + (unsigned int)floor((double)frame * r);
	const int diff = (int)(objetivo - ahora);

	/* Llega tarde: no se persigue la deuda (eso es el efecto camara rapida),
	 * se re-ancla en el presente.  Comparacion con signo por si el contador
	 * gira. */
	if (diff < 0) {
		vblAncla     = ahora;
		frame        = 0;
		sinEsperaVbl = 0;
#ifdef SYNC_STATS
		statTarde++;
#endif
		return;
	}

	if (esperaExtraCooldown > 0)
		--esperaExtraCooldown;

	/* Si Present() con D3DPRESENT_INTERVAL_ONE se quedo atrapado esperando en
	 * spin-wait, devuelve justo tras el vblank objetivo (diff == 0) y nunca
	 * entramos a dormir en pc_wait_vblank().  Tras varios frames seguidos asi
	 * (con r >= 1.0), esperamos 1 vblank extra una sola vez para drenar el swap
	 * en vuelo y devolver la espera al evento bloqueante. */
	if (diff == 0) {
		if (r >= 1.0 && esperaExtraCooldown == 0 && ++sinEsperaVbl >= 4) {
			sinEsperaVbl        = 0;
			esperaExtraCooldown = 60;
			const unsigned int tras = pc_wait_vblank(ahora + 1, VBLANK_ESPERA_MAX_MS);
			vblAncla = (tras != 0) ? tras : ahora + 1;
			frame    = 0;
		}
		return;
	}

	sinEsperaVbl = 0;
	pc_wait_vblank(objetivo, VBLANK_ESPERA_MAX_MS);

	if (frame >= FRAMES_REANCLA) {
		vblAncla += (unsigned int)floor((double)frame * r);
		frame     = 0;
	}
}

/* Limitador por reloj de CPU (Windows, o si no hay contador de vblanks):
 * duerme el grueso con SDL_Delay y clava el instante con una espera activa
 * corta. */
void Sync::esperaCpu() {
	const double ahora = Constant::getTicks();

	if (!anclado) {
		cpuAncla = ahora;
		frame    = 0;
		anclado  = true;
	}
	++frame;

	const double limite = cpuAncla + (double)frame * periodoMs;

	/* Mas de un frame tarde (carga, savestate): se re-ancla. */
	if (limite < ahora - periodoMs) {
		cpuAncla = ahora;
		frame    = 0;
#ifdef SYNC_STATS
		statTarde++;
#endif
		return;
	}

	if (limite > ahora) {
		const double resto = limite - ahora;
		if (resto > 2.0)
			SDL_Delay((Uint32)(resto - 1.5));

		#if defined(_XBOX) || defined(WIN)
			const long long limiteTk = (long long)(limite * Constant::getTickFreqMs());
			while (Constant::getRawTicks() < limiteTk) {
				#ifdef _XBOX
					YieldProcessor();
				#else
					_mm_pause();
				#endif
			}
		#else
			while (Constant::getTicks() < limite) { }
		#endif
	}

	if (frame >= FRAMES_REANCLA) {
		cpuAncla += (double)frame * periodoMs;
		frame     = 0;
	}
}

/* ===========================================================================
 * Contadores para el overlay
 * =========================================================================== */

void Sync::update_fps_counter(bool updateFpsOverlay, uint32_t currentTick) {
	if (fpsWindowStartTick == 0) {
		fpsWindowStartTick = currentTick;
		fpsFrames = 0;
		return;
	}

	++fpsFrames;

	if (updateFpsOverlay) {
		const uint32_t elapsed = currentTick - fpsWindowStartTick;
		if (elapsed > 0) {
			g_actualFps = (fpsFrames * 1000.0f) / (float)elapsed;
		}
		fpsFrames = 0;
		fpsWindowStartTick = currentTick;
	}
}

/* === sample_cpu_utilization ==================================================
 * Porcentaje del tiempo real que el hilo principal estuvo ejecutando en la CPU
 * (GetThreadTimes: user + kernel) sobre la ventana desde la muestra anterior.
 * Se invoca al refrescar el overlay (~500 ms), no por frame, para eliminar
 * syscalls repetidas y reducir el error de cuantizacion del scheduler. */
void Sync::sample_cpu_utilization() {
#if defined(_XBOX) || defined(WIN)
	FILETIME creation_ft, exit_ft, kernel_ft, user_ft;
	if (!GetThreadTimes(GetCurrentThread(), &creation_ft, &exit_ft, &kernel_ft, &user_ft)) {
		return;
	}

	const uint64_t cpuNow100ns =
		(((uint64_t)kernel_ft.dwHighDateTime << 32) | kernel_ft.dwLowDateTime) +
		(((uint64_t)user_ft.dwHighDateTime   << 32) | user_ft.dwLowDateTime);
	const long long wallNowRaw = Constant::getRawTicks();

	if (cpuPrevValid && wallNowRaw > wallPrevRaw) {
		const double freqMs = Constant::getTickFreqMs();
		if (freqMs > 0.0) {
			const uint64_t deltaCpu100ns  = (cpuNow100ns > cpuPrev100ns) ? (cpuNow100ns - cpuPrev100ns) : 0;
			const double   deltaWall100ns = (double)(wallNowRaw - wallPrevRaw) * (10000.0 / freqMs);
			if (deltaWall100ns > 0.0) {
				float pct = (float)(((double)deltaCpu100ns * 100.0) / deltaWall100ns);
				if (pct < 0.0f)   pct = 0.0f;
				if (pct > 100.0f) pct = 100.0f;
				utilization = pct;
			}
		}
	}

	cpuPrev100ns = cpuNow100ns;
	wallPrevRaw  = wallNowRaw;
	cpuPrevValid = true;
#endif
}
