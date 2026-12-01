#pragma once

#include <stdint.h>
#include <string.h> // memcpy, memset
#include <utils/logger.h>

#ifdef _XBOX
#define BUFF_SIZE 16384
#include <xtl.h>
#else
#define BUFF_SIZE 8192
#include <windows.h>
#endif

// Ring buffer de audio, un productor (callback de audio del core) y un
// consumidor (hilo de salida de AudioOut).  head/tail son volatile long: el ring es
// lock-free (un solo productor, un solo consumidor).
//
// Gestion de underrun (buffer sin datos suficientes) por RAMPA DE GANANCIA:
// en vez de conmutar entre "audio" y "silencio" (lo que produce clicks o
// pausas), la salida se multiplica por una ganancia que se mueve como mucho
// GAIN_STEP por frame.  Al haber datos la ganancia sube hacia pleno; al
// faltar, baja hacia cero manteniendo la ultima muestra.  Como la ganancia
// nunca salta, la senal es SIEMPRE continua -> es imposible que suene un
// click, se llene el buffer como se llene.  Un bajon breve de framerate solo
// baja un pelin el volumen (inaudible), no genera un silencio; un underrun
// largo se desvanece limpio a silencio y vuelve con un fundido de entrada.
class AudioBuffer {
private:
    int16_t buffer[BUFF_SIZE];
    volatile long head;
    volatile long tail;
    HANDLE hSpaceEvent;  // Señalizado cuando Read() libera espacio

    // Telemetria (volatile long, incrementada via Interlocked desde el
    // productor y leida desde el hilo principal sin race).
    //   dropsTotal:     muestras descartadas por overflow en Write() no
    //                   bloqueante (productor mas rapido que consumidor).
    //   underrunsTotal: callbacks que no tenian datos suficientes (productor
    //                   mas lento: CPU stall, CD slow read, core lento...).
    volatile long dropsTotal;
    volatile long underrunsTotal;

    // Recorte de latencia pedido por el DRC, en FRAMES (pares L/R).  El
    // consumidor lo aplica avanzando `tail` y hace un crossfade corto en el
    // empalme.  Se escribe con InterlockedExchange (no acumula: el DRC repite
    // la peticion cada frame hasta que el consumidor la aplica).
    volatile long pendingDropFrames;

    // Ultima muestra real entregada (L/R).  Durante un hueco se mantiene esta
    // muestra y la ganancia la desvanece, para que la transicion sea continua.
    int16_t lastOutL;
    int16_t lastOutR;

    // Ganancia de reproduccion en punto fijo [0 .. GAIN_ONE].  Attack/release
    // simetricos de GAIN_STEP por frame -> rampa de ~5 ms de extremo a extremo.
    int gain;
    static const int GAIN_SHIFT = 12;
    static const int GAIN_ONE   = 1 << GAIN_SHIFT;   // 4096 = volumen pleno
    static const int GAIN_STEP  = 16;                // 4096/16 = 256 frames ~ 5.3 ms @48k

    // Duracion del crossfade al descartar audio: 64 frames ~ 1.3 ms @48k.
    static const int XFADE_FRAMES = 64;

    static const size_t capacity = BUFF_SIZE;

    size_t used(long h, long t) const {
        return (h >= t) ? (size_t)(h - t) : capacity - (size_t)(t - h);
    }

    size_t copyIn(size_t pos, const int16_t* src, size_t count) {
        size_t first = capacity - pos;
        if (first >= count) {
            memcpy(buffer + pos, src, count * sizeof(int16_t));
        } else {
            memcpy(buffer + pos, src, first * sizeof(int16_t));
            memcpy(buffer, src + first, (count - first) * sizeof(int16_t));
        }
        return (pos + count) % capacity;
    }

    size_t copyOut(size_t pos, int16_t* dst, size_t count) {
        size_t first = capacity - pos;
        if (first >= count) {
            memcpy(dst, buffer + pos, count * sizeof(int16_t));
        } else {
            memcpy(dst, buffer + pos, first * sizeof(int16_t));
            memcpy(dst + first, buffer, (count - first) * sizeof(int16_t));
        }
        return (pos + count) % capacity;
    }

public:
    AudioBuffer() : head(0), tail(0), dropsTotal(0), underrunsTotal(0),
                    pendingDropFrames(0), lastOutL(0), lastOutR(0), gain(0) {
        memset(buffer, 0, sizeof(buffer));
        // Auto-reset: vuelve a no-señalizado tras despertar un hilo
        hSpaceEvent = CreateEvent(NULL, FALSE, FALSE, NULL);
    }

    ~AudioBuffer() {
        if (hSpaceEvent) CloseHandle(hSpaceEvent);
    }

    // Escritura no bloqueante: descarta si no hay espacio suficiente.
    // Devuelve el numero de muestras escritas realmente (puede ser < count
    // si hubo overflow).  Las descartadas se contabilizan en dropsTotal.
    size_t Write(const int16_t* samples, size_t count) {
        long h = head;
        size_t free_space = capacity - used(h, tail) - 1;
        size_t to_write = (count > free_space) ? free_space : count;

        if (to_write < count) {
#ifdef AUDIO_LOG
            LOG_DEBUG("[ABUF] DROP: requested=%lu written=%lu dropped=%lu fill=%lu/%lu",
                (unsigned long)count, (unsigned long)to_write,
                (unsigned long)(count - to_write),
                (unsigned long)used(h, tail), (unsigned long)capacity);
#endif
            InterlockedExchangeAdd(&dropsTotal, (LONG)(count - to_write));
        }
        if (to_write == 0) return 0;

        head = (long)copyIn((size_t)h, samples, to_write);
        return to_write;
    }

    // Escritura bloqueante con CONSIGNA de ocupacion: duerme hasta que el
    // anillo tenga hueco para `count` muestras por debajo de `targetSamples`.
    //
    // No es lo mismo que esperar a que este lleno.  En el modo Audio la
    // escritura es el reloj, y esperar solo al lleno dejaba el anillo al 100%
    // de capacidad (170 ms en Xbox) aunque el dispositivo este listo para
    // consumir mucho antes.  Con la consigna, el productor se para cuando ya
    // hay latencia suficiente acumulada y el anillo vive en el target.
    //
    // Robusta a count > capacity-1: el ring solo admite capacity-1 muestras
    // (1 slot sentinel para distinguir vacio/lleno), asi que esperar por
    // count > capacity-1 seria un deadlock matematico.  Para soportar rafagas
    // grandes (p.ej. la primera tras boot del PSX, ~93 ms) troceamos el write
    // en chunks de hasta capacity-1 y esperamos espacio entre chunks.  El
    // consumidor drena y SetEvent(hSpaceEvent) en cada Read despierta la espera.
    // Si el propio chunk es mayor que la consigna, se espera a que el anillo
    // este vacio y se escribe entero: no hay forma de meterlo sin pasarse.
    void WriteBlockingTo(const int16_t* samples, size_t count, size_t targetSamples) {
        const size_t max_chunk = capacity - 1;

        if (targetSamples == 0 || targetSamples >= capacity)
            targetSamples = max_chunk;

        while (count > 0) {
            size_t want = (count > max_chunk) ? max_chunk : count;
            /* Si `want` cabe en la consigna, el limite es la consigna; si no,
             * el propio chunk: esperar a que quepa en un target menor que el
             * nunca podria cumplirse. */
            const size_t limit = (want < targetSamples) ? targetSamples : want;

            while (capacity - used(head, tail) - 1 < want ||
                   used(head, tail) + want > limit) {
                WaitForSingleObject(hSpaceEvent, 2);
            }

            head = (long)copyIn((size_t)head, samples, want);
            samples += want;
            count   -= want;
        }
    }

    // Compatibilidad: escritura bloqueante clasica, sin consigna (espera solo
    // a que haya hueco fisico).  Se conserva por si algun consumidor la usa.
    void WriteBlocking(const int16_t* samples, size_t count) {
        WriteBlockingTo(samples, count, capacity - 1);
    }

    // Lectura desde el hilo de salida (AudioOut).  `count` es numero de int16_t
    // totales (stereo intercalado), no frames; siempre llega par.
    //
    // `countUnderruns` = false cuando el anillo vacio es lo esperado (juego en
    // pausa, avance rapido): la lectura y la rampa de ganancia son las mismas,
    // pero no se suma al contador, que asi solo refleja cortes que se oyen.
    void Read(int16_t* stream, size_t count, bool countUnderruns = true) {
        if (count == 0) return;

        size_t t     = (size_t)tail;
        size_t avail = used(head, (long)t);

        /* Recorte de latencia pedido por el DRC (ver RequestDrop).  El
         * consumidor es el dueno de `tail`, asi que se puede avanzar aqui sin
         * tocar la carrera productor/consumidor.  Solo se salta si despues del
         * salto siguen quedando datos para este callback; si no, ya hay
         * underrun y saltar lo empeoraria. */
        const size_t framesTotal = count / 2;
        size_t skipFrames = (size_t)InterlockedExchange(&pendingDropFrames, 0);

        if (skipFrames > 0) {
            const size_t availFrames = avail / 2;
            if (availFrames > framesTotal) {
                const size_t maxSkip = availFrames - framesTotal;
                if (skipFrames > maxSkip) skipFrames = maxSkip;
            } else {
                skipFrames = 0;
            }
            if (skipFrames > 0) {
                t = (t + skipFrames * 2) % capacity;
                tail = (long)t;
                avail = used(head, (long)t);
            }
        }

        size_t to_copy = (avail < count) ? avail : count;   // muestras reales disponibles

#ifdef AUDIO_LOG
        {   // Traza periodica del nivel de llenado
            static DWORD lastTrace = 0;
            DWORD now = GetTickCount();
            if (now - lastTrace >= 2000) {
                lastTrace = now;
                LOG_DEBUG("[ABUF] fill=%lu/%lu drops=%ld underruns=%ld skip=%lu",
                    (unsigned long)avail, (unsigned long)capacity,
                    dropsTotal, underrunsTotal, (unsigned long)skipFrames);
            }
        }
#endif

        if (to_copy > 0) {
            t = copyOut(t, stream, to_copy);
            tail = (long)t;
        }
        if (to_copy < count && countUnderruns)
            InterlockedIncrement(&underrunsTotal);

        // Camino rapido: buffer sano y volumen ya pleno -> los datos ya estan
        // en su sitio, sin coste por muestra.  Con salto pendiente no vale:
        // hay que pasar por el crossfade.
        if (to_copy == count && gain == GAIN_ONE && skipFrames == 0) {
            lastOutL = stream[count - 2];
            lastOutR = stream[count - 1];
            SetEvent(hSpaceEvent);
            return;
        }

        // Rampa de ganancia. Los frames con datos suben la ganancia hacia
        // pleno; los que faltan mantienen la ultima muestra real y la bajan
        // hacia cero.  Continuo por construccion -> nunca hay click.
        size_t frames = count / 2;
        size_t haveFr = to_copy / 2;
        int gL = lastOutL, gR = lastOutR;
        int g  = gain;

        /* Crossfade del salto: los primeros XFADE_FRAMES arrancan en la ultima
         * muestra entregada y se mezclan hacia el material nuevo.  Sin esto el
         * empalme dejaria un escalon (click); con ~1,3 ms se oye un pequeno
         * corte, no un chasquido. */
        const size_t fadeN = (skipFrames > 0)
                             ? ((frames < (size_t)XFADE_FRAMES) ? frames : (size_t)XFADE_FRAMES)
                             : 0;
        const int fadeL0 = lastOutL;
        const int fadeR0 = lastOutR;

        for (size_t i = 0; i < frames; i++) {
            int sL, sR;
            if (i < haveFr) {
                sL = stream[i * 2]; sR = stream[i * 2 + 1];
                gL = sL; gR = sR;                       // recuerda la ultima muestra real
                g += GAIN_STEP; if (g > GAIN_ONE) g = GAIN_ONE;
            } else {
                sL = gL; sR = gR;                       // mantiene la ultima durante el hueco
                g -= GAIN_STEP; if (g < 0) g = 0;
            }
            if (i < fadeN) {
                const int a = (int)((i * 256) / fadeN);  /* 0..255 */
                sL = (fadeL0 * (256 - a) + sL * a) >> 8;
                sR = (fadeR0 * (256 - a) + sR * a) >> 8;
            }
            stream[i * 2]     = (int16_t)((sL * g) >> GAIN_SHIFT);
            stream[i * 2 + 1] = (int16_t)((sR * g) >> GAIN_SHIFT);
        }
        gain     = g;
        lastOutL = (int16_t)gL;
        lastOutR = (int16_t)gR;

        SetEvent(hSpaceEvent);
    }

    // === Telemetria === (contadores acumulados, no reseteables salvo Clear())
    long getDropsTotal()     const { return dropsTotal; }
    long getUnderrunsTotal() const { return underrunsTotal; }
    size_t getUsed()     const { return used(head, tail); }
    size_t getCapacity() const { return capacity; }

    /* Pide al consumidor que descarte las proximas `frames` parejas L/R.
     * El DRC lo usa cuando el anillo supera de largo la consigna: bajar el
     * ratio un 2% tardaria segundos en quemar 100 ms de exceso, y mientras
     * tanto la latencia sigue alta.  Descartar no cambia el tono; el crossfade
     * de Read() evita el click del empalme.  InterlockedExchange, no Add: las
     * peticiones repetidas del DRC no deben acumularse. */
    void RequestDrop(size_t frames) {
        if (frames == 0) return;
        InterlockedExchange(&pendingDropFrames, (LONG)frames);
    }

    /* Arranca el anillo en la consigna llenandolo de silencio.  Solo actua si
     * esta vacio, asi que es seguro llamarlo en cada carga de juego.  Sin esto
     * el DRC tarda segundos en subir del 0% al target (su autoridad es un
     * porcentaje pequeno) y durante ese rato hay underruns. */
    void Prefill(size_t samples) {
        if (samples < 2) return;
        if (used(head, tail) != 0) return;

        static const int16_t zeros[256] = {0};

        samples &= ~(size_t)1;                  // parejas L/R completas
        if (samples > capacity - 2) samples = capacity - 2;

        while (samples > 0) {
            const size_t freeSpace = capacity - used(head, tail) - 1;
            size_t n = (samples > sizeof(zeros) / sizeof(zeros[0]))
                       ? sizeof(zeros) / sizeof(zeros[0]) : samples;
            if (n > freeSpace) n = freeSpace;
            if (n < 2) break;

            head = (long)copyIn((size_t)head, zeros, n);
            samples -= n;
        }
    }

    // Vacia el buffer entre cargas de juego (solo seguro con la salida en
    // pausa, AudioOut::pause(true), sino tail se modifica concurrentemente).
    // Resetea telemetria y ganancia para que el juego nuevo empiece limpio y
    // con un fundido de entrada desde silencio.
    void Clear() {
        head = 0;
        tail = 0;
        dropsTotal = 0;
        underrunsTotal = 0;
        pendingDropFrames = 0;
        lastOutL = 0;
        lastOutR = 0;
        gain = 0;
        memset(buffer, 0, sizeof(buffer));
    }
};
