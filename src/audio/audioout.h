#pragma once

#include <stdint.h>

/* ==========================================================================
 * Salida de audio propia sobre XAudio2, la misma en Xbox 360 y en Windows.
 *
 * POR QUE NO SDL.  Con SDL 1.2 habia DOS colchones de latencia en serie: el
 * anillo del frontend (AudioBuffer, que es el que controla el DRC) y el del
 * driver de SDL, que nadie controlaba:
 *
 *   - Xbox (SDL_xboxaudio.c): hasta 3 bloques de 1024 frames en la cola de
 *     XAudio2 mas otro ya rellenado esperando hueco, unos 85 ms.
 *   - Windows (SDL 1.2.14 -> DirectSound, emulado sobre el mezclador de
 *     Windows): un buffer secundario de 8 bloques de 1024 frames, escribiendo
 *     uno o dos bloques por delante del cursor de escritura de DirectSound.
 *
 * Aqui el unico colchon es el anillo.  El dispositivo solo guarda una cola
 * corta de bloques pequenos (ver audioout.cpp), y se rellena desde un hilo
 * propio que despierta cada vez que XAudio2 termina un bloque.
 *
 * MODELO.  Sigue siendo de "pull", igual que el callback de SDL: el hilo de
 * salida pide `len` bytes a la funcion de relleno (la musica de menu o el
 * anillo, ver audio_output_callback en salvia.cpp).  Formato fijo: PCM de 16
 * bits con signo, estereo intercalado, a la tasa que devuelve open().
 *
 * PAUSA SINCRONA.  pause(true) no vuelve hasta que el relleno en curso, si lo
 * hay, ha terminado, y desde ese momento no se llama a la funcion de relleno:
 * el dispositivo sigue sonando, pero silencio.  Es lo que permite vaciar el
 * anillo (AudioBuffer::Clear) justo despues, sin la espera a ciegas que hacia
 * falta con SDL_PauseAudio.
 *
 * WINDOWS.  Usa XAudio2 2.7, la del SDK de DirectX de junio de 2010: viene en
 * el mismo runtime de DirectX que instala d3dx9_43.dll, que Salvia ya
 * necesita.  Si no esta, open() falla con un error claro en el log y el
 * frontend sigue sin sonido, igual que antes si SDL no abria el dispositivo.
 * ========================================================================== */

/* Consigna de latencia del ANILLO (AudioBuffer), en ms: el ajuste audioTargetMs
 * de la configuracion.  Va aqui porque es la otra mitad de la latencia y su
 * margen depende de esta salida.
 *
 * El DRC mide el anillo al EMPEZAR cada frame, antes de que el core entregue
 * el audio de ese frame: la consigna es el nivel minimo del diente de sierra,
 * no el medio.  El core entrega un frame de video de golpe (16,7 ms) y la
 * salida se lleva un bloque cada 5,3 ms (360) o 10 ms (Windows), asi que con
 * 32 ms quedan unos 15 ms de margen para que un frame llegue tarde sin vaciar
 * el anillo.  Latencia media del frontend con el valor por defecto: 32 ms + ~8
 * de medio frame + la cola de salida (16 ms en la 360, 30 en Windows).
 *
 * El minimo, 10 ms, es para probar: por debajo de ~20 lo normal es que haya
 * huecos en cuanto el frame tarde un poco mas de la cuenta. */
#define AUDIO_TARGET_MS_MIN     10
#define AUDIO_TARGET_MS_MAX     250
#define AUDIO_TARGET_MS_DEFAULT 32

namespace AudioOut {

	/* Rellena `len` bytes de `stream` (int16 estereo intercalado).  Se llama
	 * desde el hilo de salida, nunca con la pausa puesta. */
	typedef void (*FillFn)(void* user, uint8_t* stream, int len);

	/* Abre el dispositivo y arranca el hilo de salida, EN PAUSA.  En
	 * `obtainedRate` devuelve la tasa real a la que hay que entregar el audio:
	 * en Windows es la del mezclador (asi XAudio2 no remuestrea otra vez), en
	 * Xbox la pedida.  Devuelve false si no hay dispositivo. */
	bool open(int wantedRate, FillFn fill, void* user, int* obtainedRate);

	/* Para el hilo y libera XAudio2.  Seguro de llamar aunque no este abierto. */
	void close();

	/* Sincrona: ver arriba. */
	void pause(bool paused);

	bool isOpen();

	/* Tamano de cada bloque de la cola, en frames, y cuantos se mantienen
	 * encolados.  Para el log. */
	int periodFrames();
	int queueBuffers();

	/* Audio ya entregado a XAudio2 y aun sin sonar, en ms (a la resolucion de
	 * un bloque).  Es la parte de la latencia que esta FUERA del anillo. */
	double queuedMs();

	/* Veces que el hilo encontro la cola de XAudio2 vacia sin estar en pausa:
	 * un hueco audible a nivel de dispositivo.  Distinto de los underruns del
	 * anillo, que la rampa de ganancia de AudioBuffer ya suaviza. */
	long starvations();
}
