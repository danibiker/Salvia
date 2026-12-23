#pragma once

#include <new>
#include <cstring> // memcpy, memset
#include <cstddef> // Define std::std::size_t y std::size_t

// En VS2010 / XDK puedes usar unsigned int (siempre es 32 bits en Xbox 360)
typedef unsigned int uint32;

class DeltaRewindBuffer {
private:
    uint32* memoryPool;     // Bloque unico. NULL mientras el juego no use el rewind
    std::size_t totalPoolWords;  // Capacidad del bloque en palabras de 32 bits (reservado o no)
    bool prepared;               // InitForGame() ya se ha intentado con el juego actual

    uint32* prevState;      // Sub-puntero dentro de memoryPool (Estado de referencia)
    uint32* currState;      // Sub-puntero dentro de memoryPool (Estado temporal)
    uint32* ringBuffer;     // Sub-puntero dentro de memoryPool (Bufer circular comprimido)
    
    std::size_t stateWords;      // Tamanyo del estado en bloques de 32 bits
    std::size_t stateBytes;      // Tamanyo original en bytes
    std::size_t ringCapacity;    // Capacidad del ringBuffer en palabras de 32 bits
    
    std::size_t head;            // Posicion de escritura en ringBuffer
    std::size_t tail;            // Posicion del parche mas antiguo
    std::size_t usedWords;       // Palabras actualmente ocupadas

    bool rewindButtonPressed;
    int saveInterval;
    int rewindInterval;

    // Evitar copias en VS2010
    DeltaRewindBuffer(const DeltaRewindBuffer&);
    DeltaRewindBuffer& operator=(const DeltaRewindBuffer&);

public:
    // 1. Llamar UNA SOLA VEZ al iniciar el frontend (ej. 32 * 1024 * 1024).  Solo anota
    // el tamanyo: el bloque lo reserva InitForGame() si el juego lo va a usar.  Antes se
    // reservaba aqui y se perdia siempre, aunque el rewind estuviera desactivado: a los
    // juegos que van justos de RAM en la 360 (CV1000 en FBNeo) les faltaba esa memoria.
    DeltaRewindBuffer(std::size_t totalMemoryBytes)
        : memoryPool(NULL), totalPoolWords(totalMemoryBytes / sizeof(uint32)), prepared(false),
          prevState(NULL), currState(NULL), ringBuffer(NULL),
          stateWords(0), stateBytes(0), ringCapacity(0),
          head(0), tail(0), usedWords(0),
          rewindButtonPressed(false), saveInterval(2), rewindInterval(1) {
    }

    // 2. Llamar UNA SOLA VEZ al cerrar el frontend
    ~DeltaRewindBuffer() {
        Release();
    }

    // Devuelve la memoria al sistema.  Llamar al cerrar el juego o al desactivar el rewind;
    // el siguiente InitForGame() vuelve a reservar.
    void Release() {
        Clear();
        delete[] memoryPool;
        memoryPool = NULL;
        prevState = NULL;
        currState = NULL;
        ringBuffer = NULL;
        stateWords = 0;
        stateBytes = 0;
        ringCapacity = 0;
        rewindButtonPressed = false;
        prepared = false;
    }

    // Si ya se ha llamado a InitForGame() con este juego, haya ido bien o no
    bool IsPrepared() const {
        return prepared;
    }

    // 3. Llamar una vez por juego, si tiene el rewind activado: reserva memoryPool y lo
    // reparte.  No reserva nada si el estado del core no cabe.
    bool InitForGame(std::size_t serializeSize) {
        prepared = true;
        Clear();
        prevState = NULL;
        currState = NULL;
        ringBuffer = NULL;
        stateBytes = serializeSize;
        stateWords = 0;
        ringCapacity = 0;
        rewindButtonPressed = false;

        if (serializeSize == 0) return false;

        // Redondear hacia arriba a multiplos de 4 bytes (32 bits)
        stateWords = (serializeSize + 3) / 4;

        // Necesitamos espacio para prevState + currState + al menos un margen para ringBuffer
        if (totalPoolWords <= stateWords * 3) {
            stateWords = 0;
            return false;
        }

        if (memoryPool == NULL) {
            memoryPool = new (std::nothrow) uint32[totalPoolWords];
            if (memoryPool == NULL) {
                stateWords = 0;
                return false;
            }
        }

        // Particionamos el bloque unico mediante aritmetica de punteros (coste 0 ms)
        prevState    = memoryPool;
        currState    = memoryPool + stateWords;
        ringBuffer   = memoryPool + (stateWords * 2);
        ringCapacity = totalPoolWords - (stateWords * 2);

        // Limpiar padding final por si serializeSize no era multiplo de 4
        prevState[stateWords - 1] = 0;
        currState[stateWords - 1] = 0;

        // Configurar intervalos automaticamente segun el tamanyo del savestate
        ConfigureRewindIntervals(serializeSize);

        return true;
    }

    bool isRewindButtonPressed() const {
        return rewindButtonPressed;
    }

    void setRewindButtonPressed(bool pressed) {
        rewindButtonPressed = pressed;
    }

    bool IsValid() const {
        return (memoryPool != NULL && ringBuffer != NULL && ringCapacity > 0);
    }

    void Clear() {
        head = 0;
        tail = 0;
        usedWords = 0;
    }

    // Llamar cada frame durante el juego normal
    void PushState() {
        if (!IsValid()) return;

        if (!retro_serialize(currState, stateBytes)) return;

        // Si es el primer frame guardado, solo lo tomamos como base
        if (usedWords == 0 && head == 0 && tail == 0) {
            memcpy(prevState, currState, stateWords * sizeof(uint32));
            // Guardamos una marca ficticia de inicio (tamanyo 0)
            WriteWord(0); 
            return;
        }

        std::size_t patchWords = 0;
        std::size_t i = 0;

        // Comprimir: Formato [NumCeros][NumDiferentes][DatoXOR_1]...[DatoXOR_N]
        while (i < stateWords) {
            uint32 zeroCount = 0;
            while (i < stateWords && (currState[i] ^ prevState[i]) == 0) {
                zeroCount++;
                i++;
            }

            std::size_t diffStart = i;
            uint32 diffCount = 0;
            while (i < stateWords && (currState[i] ^ prevState[i]) != 0) {
                diffCount++;
                i++;
            }

            if (zeroCount > 0 || diffCount > 0) {
                // Asegurar espacio libre borrando parches antiguos si es necesario
                std::size_t needed = 2 + diffCount;
                if (!MakeSpace(needed + 1)) { 
                    Clear(); // El parche es mas grande que todo el bufer
                    return;
                }

                WriteWord(zeroCount);
                WriteWord(diffCount);
                patchWords += 2;

                for (uint32 d = 0; d < diffCount; d++) {
                    uint32 xorVal = currState[diffStart + d] ^ prevState[diffStart + d];
                    WriteWord(xorVal);
                }
                patchWords += diffCount;
            }
        }

        // Guardar al final el tamanyo total de este parche para poder leerlo hacia atras
        WriteWord((uint32)patchWords);

        // Actualizar el estado de referencia
        memcpy(prevState, currState, stateWords * sizeof(uint32));
    }

    // Llamar cada frame mientras se pulsa Rewind
    bool PopState() {
        if (!IsValid() || usedWords <= 1) return false;

        // 1. Leer el tamanyo del ultimo parche guardado (esta justo antes de 'head')
        uint32 patchWords = ReadWordBackward();
        if (patchWords == 0) return false; // Llegamos al inicio absoluto del historial

        // 2. Retroceder el puntero al inicio de los datos de este parche
        std::size_t readPos = (head >= patchWords) ? (head - patchWords) : (ringCapacity - (patchWords - head));
        
        // Actualizar head y usedWords para descartar este parche ya consumido
        head = readPos;
        usedWords -= patchWords;

        // 3. Aplicar los bloques XOR sobre prevState para reconstruir el pasado
        std::size_t stateIdx = 0;
        std::size_t wordsRead = 0;

        while (wordsRead < patchWords) {
            uint32 zeroCount = ringBuffer[readPos];
            readPos = (readPos + 1) % ringCapacity;

            uint32 diffCount = ringBuffer[readPos];
            readPos = (readPos + 1) % ringCapacity;

            wordsRead += 2;
            stateIdx += zeroCount;

            for (uint32 d = 0; d < diffCount; d++) {
                prevState[stateIdx] ^= ringBuffer[readPos];
                readPos = (readPos + 1) % ringCapacity;
                stateIdx++;
            }
            wordsRead += diffCount;
        }

        // 4. Restaurar el estado reconstruido en el core
        return retro_unserialize(prevState, stateBytes);
    }

    void ConfigureRewindIntervals(std::size_t serializeSize) {
        if (serializeSize <= 256 * 1024) {
            saveInterval = 2;   // 60 FPS fluidos al rebobinar (30 guardados/seg)
        } 
        else if (serializeSize <= 1536 * 1024) {
            saveInterval = 4;   // 30 FPS fluidos al rebobinar (15 guardados/seg)
        } 
        else {
            saveInterval = 10;  // 12 FPS al rebobinar (6 guardados/seg)
        }

        // Mantiene siempre una velocidad de rebobinado exacta de 2x
        rewindInterval = saveInterval / 2;
    }
    
    int getSaveInterval() const {
        return saveInterval;
    }

    int getRewindInterval() const {
        return rewindInterval;
    }

private:
    void WriteWord(uint32 val) {
        ringBuffer[head] = val;
        head = (head + 1) % ringCapacity;
        usedWords++;
    }

    uint32 ReadWordBackward() {
        head = (head == 0) ? (ringCapacity - 1) : (head - 1);
        usedWords--;
        return ringBuffer[head];
    }

    // Libera parches antiguos desde 'tail' hasta tener 'needed' palabras libres
    bool MakeSpace(std::size_t needed) {
        if (needed >= ringCapacity) return false;

        while (ringCapacity - usedWords < needed) {
            // Saltar el parche mas antiguo en 'tail'
            if (ringBuffer[tail] == 0) {
                tail = (tail + 1) % ringCapacity;
                usedWords--;
                continue;
            }

            std::size_t reconstructedWords = 0;
            while (reconstructedWords < stateWords && usedWords > 1) {
                uint32 z = ringBuffer[tail];
                tail = (tail + 1) % ringCapacity;
                uint32 d = ringBuffer[tail];
                tail = (tail + 1) % ringCapacity;
                usedWords -= 2;

                reconstructedWords += z + d;
                tail = (tail + d) % ringCapacity;
                usedWords -= d;
            }
            // Consumir el footer (patchWords) del parche eliminado
            if (usedWords > 0) {
                tail = (tail + 1) % ringCapacity;
                usedWords--;
            }
        }
        return true;
    }
};
