/* Salida de audio sobre XAudio2.  Ver audioout.h para el porque del diseno. */

#ifdef _XBOX
	#include <xtl.h>
	#include <xaudio2.h>
#else
	#include <windows.h>
	#include <objbase.h>
	/* XAudio2 2.7, del SDK de DirectX de junio de 2010 ($(DXSDK_DIR)Include).
	 * XAudio2Create es inline y crea el motor con CoCreateInstance: de ahi COM
	 * y ole32. */
	#include <XAudio2.h>
	#pragma comment(lib, "ole32.lib")
#endif

#include <string.h>
#include <stdlib.h>

#include <audio/audioout.h>
#include <utils/logger.h>

/* --------------------------------------------------------------------------
 * Tamano de la cola.  Esta es TODA la latencia de la salida: lo que haya en
 * cola de XAudio2 mas lo que tarde su motor en mezclarlo.
 *
 * El bloque coincide con el quantum del motor de XAudio2, que procesa a
 * pasadas de tamano fijo y se lleva un bloque entero en cada una:
 *   - Xbox 360: 256 muestras (5,33 ms a 48 kHz).
 *   - Windows (XAudio2 2.7): 10 ms.
 * Con QUEUE_BUFFERS = 3, tras cada pasada quedan dos bloques en cola mientras
 * el hilo rellena el tercero: 10,7 ms de margen en la 360 y 20 ms en Windows,
 * de sobra para que el hilo despierte.  Latencia de la salida: 16 ms en la
 * 360 y 30 ms en Windows, frente a los ~85 ms (360) y 60-90 ms (DirectSound)
 * que anadia SDL.
 *
 * El anillo de bloques tiene uno mas que la cola: el que se rellena nunca
 * puede estar todavia en manos de XAudio2.
 * -------------------------------------------------------------------------- */
#ifdef _XBOX
static int periodFor(int rate) { (void)rate; return 256; }
#else
static int periodFor(int rate) { return (rate + 50) / 100; }
#endif

static const int QUEUE_BUFFERS   = 3;
static const int RING_BUFFERS    = QUEUE_BUFFERS + 1;
static const int BYTES_PER_FRAME = 4;          /* int16 estereo */

#ifdef _XBOX
/* El mismo hilo hardware que usaba el hilo de audio de SDL (THREAD_SDL_AUDIO
 * en SDL_xboxaudio.c): el reparto de hilos de los cores ya cuenta con el. */
#define AUDIOOUT_HW_THREAD 4
#endif

/* --------------------------------------------------------------------------
 * Estado.  Todo lo crea y lo destruye el hilo de salida: en Windows asi COM se
 * inicializa en un hilo nuestro, sin tocar el modelo del hilo principal.
 * -------------------------------------------------------------------------- */
static IXAudio2*               s_xa     = NULL;
static IXAudio2MasteringVoice* s_master = NULL;
static IXAudio2SourceVoice*    s_voice  = NULL;
static uint8_t*                s_blocks = NULL;

static HANDLE           s_thread      = NULL;
static HANDLE           s_bufferEvent = NULL;  /* XAudio2 termino un bloque */
static HANDLE           s_readyEvent  = NULL;  /* el hilo ya sabe si abrio  */
static CRITICAL_SECTION s_fillLock;            /* relleno vs pause()        */
static bool             s_lockInit    = false;

static volatile LONG s_quit     = 0;
static volatile LONG s_paused   = 1;
static volatile LONG s_queued   = 0;           /* bloques en cola (telemetria) */
static volatile LONG s_starv    = 0;

static bool              s_open       = false;
static volatile bool     s_openOk     = false;
static AudioOut::FillFn  s_fill       = NULL;
static void*             s_user       = NULL;
static int               s_wantedRate = 48000;
static int               s_rate       = 0;
static int               s_period     = 0;

/* XAudio2 avisa del fin de cada bloque desde su propio hilo; aqui solo se
 * despierta al hilo de salida, que es el que rellena. */
class OutputVoiceCallback : public IXAudio2VoiceCallback {
public:
	HANDLE ev;
	OutputVoiceCallback() : ev(NULL) {}
	void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) {}
	void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() {}
	void STDMETHODCALLTYPE OnStreamEnd() {}
	void STDMETHODCALLTYPE OnBufferStart(void*) {}
	void STDMETHODCALLTYPE OnBufferEnd(void*) { if (ev) SetEvent(ev); }
	void STDMETHODCALLTYPE OnLoopEnd(void*) {}
	void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) { if (ev) SetEvent(ev); }
};

static OutputVoiceCallback s_callback;

/* -------------------------------------------------------------------------- */

static void destroyEngine() {
	if (s_voice) {
		s_voice->Stop(0, XAUDIO2_COMMIT_NOW);
		s_voice->FlushSourceBuffers();
		s_voice->DestroyVoice();          /* espera a que XAudio2 lo suelte */
		s_voice = NULL;
	}
	if (s_master) {
		s_master->DestroyVoice();
		s_master = NULL;
	}
	if (s_xa) {
		s_xa->Release();
		s_xa = NULL;
	}
	if (s_blocks) {
		free(s_blocks);
		s_blocks = NULL;
	}
}

static bool createEngine() {
	HRESULT hr = XAudio2Create(&s_xa, 0, XAUDIO2_DEFAULT_PROCESSOR);
	if (FAILED(hr) || s_xa == NULL) {
#ifdef _XBOX
		LOG_ERROR("AudioOut: XAudio2Create fallo (0x%08X)\n", (unsigned)hr);
#else
		LOG_ERROR("AudioOut: XAudio2Create fallo (0x%08X). Falta XAudio2 2.7: hay que instalar el runtime de DirectX de junio de 2010, el mismo que trae d3dx9_43.dll\n", (unsigned)hr);
#endif
		s_xa = NULL;
		return false;
	}

	hr = s_xa->CreateMasteringVoice(&s_master, XAUDIO2_DEFAULT_CHANNELS,
	                                XAUDIO2_DEFAULT_SAMPLERATE, 0, 0, NULL);
	if (FAILED(hr) || s_master == NULL) {
		LOG_ERROR("AudioOut: no hay dispositivo de salida (CreateMasteringVoice 0x%08X)\n", (unsigned)hr);
		s_master = NULL;
		return false;
	}

	/* En Windows se entrega a la tasa del mezclador: si no, XAudio2 haria un
	 * segundo remuestreo detras del de AudioRateControl.  En la 360 el
	 * mastering voice va siempre a 48000, que es lo que se pide. */
	int rate = s_wantedRate;
#ifndef _XBOX
	{
		XAUDIO2_DEVICE_DETAILS det;
		memset(&det, 0, sizeof(det));
		if (SUCCEEDED(s_xa->GetDeviceDetails(0, &det))) {
			const int r = (int)det.OutputFormat.Format.nSamplesPerSec;
			if (r >= 8000 && r <= 192000)
				rate = r;
		}
	}
#endif
	s_rate   = rate;
	s_period = periodFor(rate);

	WAVEFORMATEX fmt;
	memset(&fmt, 0, sizeof(fmt));
	fmt.wFormatTag      = WAVE_FORMAT_PCM;
	fmt.nChannels       = 2;
	fmt.nSamplesPerSec  = (DWORD)rate;
	fmt.wBitsPerSample  = 16;
	fmt.nBlockAlign     = (WORD)BYTES_PER_FRAME;
	fmt.nAvgBytesPerSec = (DWORD)(rate * BYTES_PER_FRAME);
	fmt.cbSize          = 0;

	hr = s_xa->CreateSourceVoice(&s_voice, &fmt, 0, XAUDIO2_DEFAULT_FREQ_RATIO,
	                             &s_callback, NULL, NULL);
	if (FAILED(hr) || s_voice == NULL) {
		LOG_ERROR("AudioOut: CreateSourceVoice fallo (0x%08X)\n", (unsigned)hr);
		s_voice = NULL;
		return false;
	}

	s_blocks = (uint8_t*)malloc((size_t)RING_BUFFERS * s_period * BYTES_PER_FRAME);
	if (s_blocks == NULL) {
		LOG_ERROR("AudioOut: sin memoria para los bloques de salida\n");
		return false;
	}
	memset(s_blocks, 0, (size_t)RING_BUFFERS * s_period * BYTES_PER_FRAME);

	hr = s_voice->Start(0, XAUDIO2_COMMIT_NOW);
	if (FAILED(hr)) {
		LOG_ERROR("AudioOut: Start fallo (0x%08X)\n", (unsigned)hr);
		return false;
	}
	return true;
}

/* Rellena un bloque.  Con la pausa puesta no se llama al relleno: silencio. */
static void fillBlock(uint8_t* p, int bytes) {
	EnterCriticalSection(&s_fillLock);
	if (s_paused || s_fill == NULL)
		memset(p, 0, bytes);
	else
		s_fill(s_user, p, bytes);
	LeaveCriticalSection(&s_fillLock);
}

static void outputLoop() {
	const int   bytes  = s_period * BYTES_PER_FRAME;
	/* Solo por si se perdiera un aviso: lo normal es despertar con el evento. */
	const DWORD waitMs = (DWORD)(2 * s_period * 1000 / s_rate + 1);
	int  next          = 0;
	bool primed        = false;
	bool submitFailLog = false;

	while (!s_quit) {
		XAUDIO2_VOICE_STATE st;
		s_voice->GetState(&st);
		int queued = (int)st.BuffersQueued;

		/* Cola vacia sin pausa: XAudio2 se ha quedado sin nada que sonar. */
		if (queued == 0 && primed && !s_paused)
			InterlockedIncrement(&s_starv);

		while (queued < QUEUE_BUFFERS && !s_quit) {
			uint8_t* p = s_blocks + next * bytes;
			fillBlock(p, bytes);

			XAUDIO2_BUFFER b;
			memset(&b, 0, sizeof(b));
			b.AudioBytes = (UINT32)bytes;
			b.pAudioData = p;
			const HRESULT hr = s_voice->SubmitSourceBuffer(&b, NULL);
			if (FAILED(hr)) {
				if (!submitFailLog) {
					LOG_ERROR("AudioOut: SubmitSourceBuffer fallo (0x%08X)\n", (unsigned)hr);
					submitFailLog = true;
				}
				break;
			}
			next = (next + 1) % RING_BUFFERS;
			++queued;
		}

		primed = true;
		InterlockedExchange(&s_queued, queued);
		WaitForSingleObject(s_bufferEvent, waitMs);
	}
}

static DWORD WINAPI outputThread(LPVOID) {
#ifndef _XBOX
	const HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
#endif

	s_openOk = createEngine();
	SetEvent(s_readyEvent);

	if (s_openOk)
		outputLoop();

	destroyEngine();

#ifndef _XBOX
	if (SUCCEEDED(co))
		CoUninitialize();
#endif
	return 0;
}

static void closeEvents() {
	if (s_bufferEvent) { CloseHandle(s_bufferEvent); s_bufferEvent = NULL; }
	if (s_readyEvent)  { CloseHandle(s_readyEvent);  s_readyEvent  = NULL; }
	s_callback.ev = NULL;
}

static void stopThread() {
	if (!s_thread)
		return;
	InterlockedExchange(&s_quit, 1);
	if (s_bufferEvent)
		SetEvent(s_bufferEvent);
	WaitForSingleObject(s_thread, 3000);
	CloseHandle(s_thread);
	s_thread = NULL;
}

/* -------------------------------------------------------------------------- */

namespace AudioOut {

bool open(int wantedRate, FillFn fill, void* user, int* obtainedRate) {
	if (s_open) {
		if (obtainedRate) *obtainedRate = s_rate;
		return true;
	}

	if (!s_lockInit) {
		InitializeCriticalSection(&s_fillLock);
		s_lockInit = true;
	}

	s_fill       = fill;
	s_user       = user;
	s_wantedRate = (wantedRate > 0) ? wantedRate : 48000;
	s_paused     = 1;
	s_quit       = 0;
	s_queued     = 0;
	s_starv      = 0;
	s_openOk     = false;

	s_bufferEvent = CreateEvent(NULL, FALSE, FALSE, NULL);
	s_readyEvent  = CreateEvent(NULL, TRUE,  FALSE, NULL);
	if (!s_bufferEvent || !s_readyEvent) {
		LOG_ERROR("AudioOut: no se pudieron crear los eventos\n");
		closeEvents();
		return false;
	}
	s_callback.ev = s_bufferEvent;

	s_thread = CreateThread(NULL, 128 * 1024, outputThread, NULL, CREATE_SUSPENDED, NULL);
	if (!s_thread) {
		LOG_ERROR("AudioOut: no se pudo crear el hilo de salida\n");
		closeEvents();
		return false;
	}
#ifdef _XBOX
	XSetThreadProcessor(s_thread, AUDIOOUT_HW_THREAD);
	SetThreadPriority(s_thread, THREAD_PRIORITY_HIGHEST);
#endif
	ResumeThread(s_thread);

	WaitForSingleObject(s_readyEvent, 5000);
	if (!s_openOk) {
		stopThread();
		closeEvents();
		return false;
	}

	s_open = true;
	if (obtainedRate) *obtainedRate = s_rate;

	LOG_INFO("AudioOut: XAudio2 a %d Hz, bloques de %d frames (%.1f ms) x %d en cola = %.1f ms de salida\n",
		s_rate, s_period, s_period * 1000.0 / s_rate, QUEUE_BUFFERS,
		QUEUE_BUFFERS * s_period * 1000.0 / s_rate);
	return true;
}

void close() {
	stopThread();
	closeEvents();
	s_open = false;
}

void pause(bool paused) {
	if (!s_lockInit)
		return;
	/* Coger el cerrojo espera al relleno en curso: al volver, nadie esta
	 * dentro de la funcion de relleno ni va a entrar mientras dure la pausa. */
	EnterCriticalSection(&s_fillLock);
	s_paused = paused ? 1 : 0;
	LeaveCriticalSection(&s_fillLock);
}

bool isOpen() {
	return s_open;
}

int periodFrames() {
	return s_period;
}

int queueBuffers() {
	return QUEUE_BUFFERS;
}

double queuedMs() {
	if (s_rate <= 0)
		return 0.0;
	return (double)s_queued * s_period * 1000.0 / s_rate;
}

long starvations() {
	return s_starv;
}

}
