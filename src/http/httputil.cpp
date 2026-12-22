#include <http/httputil.h>
#include <stdarg.h>
#include <io/dirutil.h>

static const char* USERAGENT = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36";
volatile long CurlClient::g_abortScrapping;

CurlClient::CurlClient(){
	sslVersion = CURL_SSLVERSION_DEFAULT;
	sessionIdCache = true;
	httpVersion = CURL_HTTP_VERSION_NONE;
	lastHttpCode = 0;
	m_curl = NULL;
	netStat = NET_OK;
}

CurlClient::~CurlClient(){
	if (m_curl) {
		curl_easy_cleanup(m_curl);
		m_curl = NULL;
	}
}

NETWORK_STATUS CurlClient::init(){
	int err = 0;
	netStat = NET_OK;

	#ifdef _XBOX
		XNADDR xnAddr;
		DWORD dwStatus;
		int intentos = 0;
		const int MAX_INTENTOS = 25; // 25 * 200ms = 5 segundos máximo

		LOG_DEBUG("Iniciando comprobacion de red en Xbox 360...\n");

		do {
			dwStatus = XNetGetTitleXnAddr(&xnAddr);
			
			// Si da NONE de inmediato, no hay inicialización o hardware básico
			if (dwStatus == XNET_GET_XNADDR_NONE) {
				LOG_DEBUG("Error: Red no inicializada o sin conexion (NONE).\n");
				netStat = NET_NONE;
				return netStat;
			}

			// Si sigue pendiente (0x00000000), esperamos
			if (dwStatus == XNET_GET_XNADDR_PENDING) {
				LOG_DEBUG("Esperando configuracion de red (PENDING)...\n");
				Sleep(200);
				intentos++;
			}

		} while (dwStatus == XNET_GET_XNADDR_PENDING && intentos < MAX_INTENTOS);

		// VALIDACIÓN REAL DE IP: 
		// Debe tener asignada una IP Estática, por DHCP o por PPPoE.
		// Si no tiene ninguno de estos bits, la IP no es válida para trafico.
		DWORD maskIP = XNET_GET_XNADDR_STATIC | XNET_GET_XNADDR_DHCP | XNET_GET_XNADDR_PPPOE;
		if ((dwStatus & maskIP) == 0) {
			LOG_DEBUG("Timeout o Error: La Xbox no obtuvo una IP valida.\n");
			netStat = NET_ERROR_IP;
			return netStat;
		}
	#endif

		WORD wVersionRequested;
		WSADATA wsaData;
		wVersionRequested = MAKEWORD( 1, 1 );
		err = WSAStartup( wVersionRequested, &wsaData );
		if ( err != 0 ){
			LOG_DEBUG("WSAStartup fallo.\n");
			netStat = NET_ERROR_WSA;
			return netStat;
		}
 
		if (LOBYTE( wsaData.wVersion ) != 1 || HIBYTE( wsaData.wVersion ) != 1 ){
			WSACleanup( );
			LOG_DEBUG("Version de Winsock no soportada.\n");
			netStat = NET_ERROR_WINSOCK;
			return netStat; 
		}

	#ifdef _XBOX
		// Llegar aqui significa que dwStatus == XNET_GET_XNADDR_VALID y la IP es 100% real
		
		// Usamos sprintf_s en VS2010 por seguridad contra desbordamientos
		sprintf_s(ipStr, sizeof(ipStr), "IP de mi Xbox: %d.%d.%d.%d\n", 
				xnAddr.ina.S_un.S_un_b.s_b1, xnAddr.ina.S_un.S_un_b.s_b2, 
				xnAddr.ina.S_un.S_un_b.s_b3, xnAddr.ina.S_un.S_un_b.s_b4);
		LOG_DEBUG(ipStr);
	#endif

	curl_global_init(CURL_GLOBAL_DEFAULT);

	// Diagnostico de capacidades de la libcurl compilada
	{
		curl_version_info_data *vinfo = curl_version_info(CURLVERSION_NOW);
		LOG_DEBUG("cURL: %s\n", curl_version()); // Añadido \n para formateo de log
		if (vinfo) {
			LOG_DEBUG("  HTTP2=%s BROTLI=%s LIBZ=%s\n",
				(vinfo->features & CURL_VERSION_HTTP2)  ? "SI" : "NO",
				(vinfo->features & CURL_VERSION_BROTLI) ? "SI" : "NO",
				(vinfo->features & CURL_VERSION_LIBZ)   ? "SI" : "NO");
		}
	}
	return netStat;
}

void CurlClient::close(){
	// 1. Limpiar cURL
	curl_global_cleanup();

	// 3. Cerrar Winsock
	WSACleanup();

	#ifdef _XBOX
    // 4. Cerrar XNet
		XNetCleanup();
	#endif
}

// Funcion principal de descarga
bool CurlClient::fetchUrl(const std::string& url, std::string& outResponse, float* progressPtr) {
    // Handle reutilizable: mantiene el cookie engine (y la conexion keep-alive) vivos
    // entre peticiones del mismo CurlClient. Clave para el warm-up (home -> search):
    // el __cf_bm que Cloudflare pone en la home debe reenviarse en la busqueda.
    // curl_easy_reset limpia las OPCIONES de la peticion anterior pero CONSERVA las
    // cookies, la conexion y la cache DNS.
    if (!m_curl) m_curl = curl_easy_init();
    CURL *curl = m_curl;
    if (!curl) return false;
    curl_easy_reset(curl);

    ProgressData pData;
    pData.progressVar = progressPtr;
    if (progressPtr) *progressPtr = 0.0f;

    outResponse.clear();

	#ifdef NET_DEBUG
	curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
	curl_easy_setopt(curl, CURLOPT_DEBUGFUNCTION, CurlClient::debug_callback);
	#endif

    // Configuracian basica
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        
    // SSL: Ignorar para evitar problemas con certificados en Xbox
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);

    // Callback para los datos
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &outResponse);

    // Callback para el progreso
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, ProgressCallback);
    curl_easy_setopt(curl, CURLOPT_PROGRESSDATA, &pData);

	// Opciones adicionales
    curl_easy_setopt(curl, CURLOPT_USERAGENT, USERAGENT);
    //curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L); // 10 segundos
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);   // solo conectar
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 200L); // si baja de 200 B/s...
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 10L);   // ...durante 10s -> abortar
	curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L); // Treat HTTP 4xx/5xx as curl error

	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

	// SSL / TLS options
	if(sslVersion != CURL_SSLVERSION_DEFAULT)
		curl_easy_setopt(curl, CURLOPT_SSLVERSION, sslVersion);
	if(!cipherList.empty())
		curl_easy_setopt(curl, CURLOPT_SSL_CIPHER_LIST, cipherList.c_str());
	if(!sessionIdCache)
		curl_easy_setopt(curl, CURLOPT_SSL_SESSIONID_CACHE, 0L);
	if(httpVersion != CURL_HTTP_VERSION_NONE)
		curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, httpVersion);

	// Descompresion automatica: si los headers incluyen Accept-Encoding,
	// curl lo envia pero no descomprime. CURLOPT_ACCEPT_ENCODING fuerza la descompresion.
	curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");

	// Cabeceras HTTP personalizadas (saltamos Accept-Encoding para no duplicar)
	struct curl_slist *req_headers = NULL;
	if (!customHeaders.empty()) {
		for (std::map<std::string, std::string>::const_iterator it = customHeaders.begin();
			 it != customHeaders.end(); ++it) {
			if(it->first == "Accept-Encoding") continue;
			std::string h = it->first + ": " + it->second;
			req_headers = curl_slist_append(req_headers, h.c_str());
		}
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, req_headers);
	}

	if (!cookie.empty()){
		// Inyecta la cadena de cookies directamente (separadas por punto y coma)
		curl_easy_setopt(curl, CURLOPT_COOKIE, this->cookie);
	}
	// Cookie engine EN MEMORIA (COOKIEFILE=""): activa el motor de cookies sin leer/
	// escribir fichero. Las cookies (p.ej. __cf_bm de Cloudflare puesto en la home)
	// viven en el handle reutilizado y se reenvian en la siguiente peticion. Evita el
	// cookie jar en disco, que en Xbox (game: read-only) no se puede escribir.
	curl_easy_setopt(curl, CURLOPT_COOKIEFILE, "");
	

	// callback para llamar fuera a internet
	#ifdef _XBOX
	curl_easy_setopt(curl, CURLOPT_SOCKOPTFUNCTION, curl_sockopt_callback);
	curl_easy_setopt(curl, CURLOPT_SOCKOPTDATA, NULL); // Se podria pasar this
	#endif

    //#ifdef NET_DEBUG
	//LOG_DEBUG("Downloading url: %s", url.c_str());
	//#endif

    CURLcode res = curl_easy_perform(curl);

    // Capturar estado HTTP y version negociada ANTES de cleanup.
    // Un 403/503 de Cloudflare devuelve CURLE_OK: sin esto, un bloqueo parece exito.
    lastHttpCode = 0;
    long negotiatedHttp = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &lastHttpCode);
    curl_easy_getinfo(curl, CURLINFO_HTTP_VERSION, &negotiatedHttp);
    LOG_DEBUG("HTTP status=%ld http_ver=%ld bytes=%u (%s)",
        lastHttpCode, negotiatedHttp, (unsigned int)outResponse.size(),
        curl_easy_strerror(res));

    // NO se hace curl_easy_cleanup(curl): el handle se reutiliza para conservar las
    // cookies (warm-up). Se libera en el destructor de CurlClient.
	if (req_headers) curl_slist_free_all(req_headers);

	#ifdef NET_DEBUG
	if(res != CURLE_OK) {
		LOG_DEBUG("get_KO: %s\n", curl_easy_strerror(res));
	} else {
		LOG_DEBUG("get_ok curl: %s\n", url.c_str());
	}
	#endif

    return (res == CURLE_OK);
}

bool CurlClient::postUrl(const std::string& url, const std::string& postData,const std::string& user_agent, std::string& outResponse, float* progressPtr) {
	 CURL *curl = curl_easy_init();
    if (!curl) return false;

    ProgressData pData;
    pData.progressVar = progressPtr;
    if (progressPtr) *progressPtr = 0.0f;

    outResponse.clear();

	struct curl_slist *headers = NULL;
	headers = curl_slist_append(headers, "Content-Type: application/x-www-form-urlencoded");
	headers = curl_slist_append(headers, "Accept: */*");
	headers = curl_slist_append(headers, "Accept-Language: en-US,en;q=0.5");
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

	#ifdef NET_DEBUG
	curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
	curl_easy_setopt(curl, CURLOPT_DEBUGFUNCTION, CurlClient::debug_callback);
	#endif

    // Configuracion basica
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());

	curl_easy_setopt(curl, CURLOPT_POST, 1);
	if (!postData.empty()) {
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, postData.c_str());
    }

    // SSL: Ignorar para evitar problemas con certificados en Xbox
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);

    // Callback para los datos
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &outResponse);

    // Callback para el progreso
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, ProgressCallback);
    curl_easy_setopt(curl, CURLOPT_PROGRESSDATA, &pData);

    // Opciones adicionales
    curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent.c_str());
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L); // 15 segundos

	// callback para llamar fuera a internet
	#ifdef _XBOX
	curl_easy_setopt(curl, CURLOPT_SOCKOPTFUNCTION, curl_sockopt_callback);
	curl_easy_setopt(curl, CURLOPT_SOCKOPTDATA, NULL); // Se podria pasar this
	#endif

    CURLcode res = curl_easy_perform(curl);
    curl_easy_cleanup(curl);

	#ifdef NET_DEBUG
	if(res != CURLE_OK) {
		LOG_DEBUG("post_KO curl: %s\n", curl_easy_strerror(res));
	} else {
		LOG_DEBUG("post_ok curl: %s\n", url.c_str());
	}
	#endif
	
	if (headers) curl_slist_free_all(headers);

    return (res == CURLE_OK);
}

// Funcion principal de descarga
bool CurlClient::postUrl(const std::string& url, const std::string& postData, std::string& outResponse, float* progressPtr) {
	return postUrl(url, postData, USERAGENT, outResponse, progressPtr);
}

// Buffer de la libreria de C para el fichero de fetchFile: agrupa los trozos que
// entrega curl (hasta 16 KB, CURL_MAX_WRITE_SIZE) en escrituras de 512 KB, en vez
// de una escritura a disco por cada trozo recibido.
#define FETCH_FILE_BUFFER (512 * 1024)

bool CurlClient::fetchFile(const std::string& url, const std::string& localPath, float* progressPtr, float* kbPtr) {
	return fetchFileInternal(url, localPath, progressPtr, kbPtr, NULL);
}

bool CurlClient::fetchFile(const std::string& url, const std::string& localPath, t_lockingStr *progressStrPtr) {
	return fetchFileInternal(url, localPath, NULL, NULL, progressStrPtr);
}

// Anyade esto a los metodos publicos de tu clase
bool CurlClient::fetchFileInternal(const std::string& url, const std::string& localPath, float* progressPtr, float* kbPtr, 
									t_lockingStr *progressStrPtr) {
	CURL *curl = curl_easy_init();
	if (!curl) return false;
	dirutil dir;

	//Comprobar si existe el directorio
	const std::string folder = dir.getFolder(localPath);
	if (!dirutil::dirExists(folder.c_str())){
		LOG_DEBUG("Creating parent dir %s", folder.c_str());
		dir.createDirRecursive(folder.c_str());
	}

	// Abrimos el archivo en modo binario para escritura
	FILE* fp = fopen(localPath.c_str(), "wb");
	if (!fp) {
		curl_easy_cleanup(curl);
		LOG_DEBUG("File can't be openned for writing");
		return false;
	}

	// Buffer grande: no escribir en disco con cada trozo que llega de la red
	setvbuf(fp, NULL, _IOFBF, FETCH_FILE_BUFFER);

	ProgressData pData;
	pData.progressVar = progressPtr;
	if (progressPtr) *progressPtr = 0.0f;
	pData.kbVar = kbPtr;
	if (kbPtr) *kbPtr = 0.0f;
	pData.progressStrVar = progressStrPtr;
	if (progressStrPtr) progressStrPtr->setStr("0%");

	#ifdef NET_DEBUG
	curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
	curl_easy_setopt(curl, CURLOPT_DEBUGFUNCTION, CurlClient::debug_callback);
	#endif

	// Configuracion de la URL y SSL
	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);

	// Escritura al archivo con fwrite (bufferizada por setvbuf)
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, NULL); // NULL usa fwrite por defecto
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);

	// Configuracion de progreso
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, ProgressCallback);
	curl_easy_setopt(curl, CURLOPT_PROGRESSDATA, &pData);

	curl_easy_setopt(curl, CURLOPT_USERAGENT, USERAGENT);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L); // Importante: seguir redirecciones de imagenes
	// En Xbox 360 la conexion es lenta: un fichero grande (p.ej. un .rdb de ~8MB) no
	// cabe en 15s de tope absoluto y se cortaba a medias. En vez de un CURLOPT_TIMEOUT
	// corto, abortamos por ESTANCAMIENTO: si el ritmo baja de 200 B/s durante 20s se
	// cancela, pero una descarga lenta que PROGRESA llega a completarse. Dejamos un tope
	// absoluto amplio de seguridad y un limite para la fase de conexion.
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);   // solo conectar
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 200L); // si baja de 200 B/s...
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 10L);   // ...durante 10s -> abortar
	curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L); // Treat HTTP 4xx/5xx as curl error
	//No queremos que la descarga se aborte a los 180 segundos. Confiamos en el limite de velocidad
	//y por eso comentamos la línea
	//curl_easy_setopt(curl, CURLOPT_TIMEOUT, 180L);         // tope absoluto de seguridad

	// callback para llamar fuera a internet
	#ifdef _XBOX
	curl_easy_setopt(curl, CURLOPT_SOCKOPTFUNCTION, curl_sockopt_callback);
	curl_easy_setopt(curl, CURLOPT_SOCKOPTDATA, NULL); // Podrias pasar 'this' si es una clase
	#endif

	CURLcode res = curl_easy_perform(curl);

	fclose(fp);
	curl_easy_cleanup(curl);

	// Si la descarga falla, borramos el archivo parcial para no dejar basura
	if (res != CURLE_OK) {
		remove(localPath.c_str());
		return false;
	}
	return true;
}

std::string CurlClient::escape(const std::string& text) {
	CURL *curl = curl_easy_init();
	std::string escapedStr = "";
	if (curl) {
		// curl_easy_escape devuelve un char* que debe ser liberado con curl_free
		char *output = curl_easy_escape(curl, text.c_str(), (int)text.length());
		if (output) {
			escapedStr = output;
			curl_free(output);
		}
		curl_easy_cleanup(curl);
	}
	return escapedStr;
}

std::string CurlClient::escapeFullUrl(const std::string& text) {
    CURLU *h = curl_url();
    if (!h) {
        return text; // Fallo al asignar memoria para CURLU
    }

    // 1. Comprobamos si curl_url_set acepta la URL
    CURLUcode rc = curl_url_set(h, CURLUPART_URL, text.c_str(), CURLU_URLENCODE | CURLU_ALLOW_SPACE);
    if (rc != CURLUE_OK) {
        curl_url_cleanup(h); // Liberamos h antes de salir
        return "";           // O devuelve text, evita devolver NULL
    }

    char *encoded_url = NULL;
    // 2. Comprobamos si curl_url_get extrajo la cadena correctamente
    rc = curl_url_get(h, CURLUPART_URL, &encoded_url, 0);
    
    std::string result;
    if (rc == CURLUE_OK && encoded_url != NULL) {
        result = encoded_url;     // Copiamos a std::string
        curl_free(encoded_url);   // Liberamos la memoria reservada por libcurl
    }

    // 3. Limpiamos el manejador CURLU siempre
    curl_url_cleanup(h);
    
    return result;
}
// Callback estatico para recibir datos
std::size_t CurlClient::WriteCallback(void *contents, std::size_t size, std::size_t nmemb, void *userp) {
    /* NULL check defensivo: si por alguna razon userp llega NULL,
     * derreferenciarlo causaria access violation reading 0x00000010
     * (el offset de los miembros internos de std::string en MSVC2010).
     * Hemos visto crashes con esta firma; aqui devolvemos 0 para que
     * curl marque la transferencia como fallida en vez de crashear. */
    if (!userp) {
        LOG_ERROR("WriteCallback: userp is NULL, aborting transfer");
        return 0;
    }
    if (!contents || size == 0 || nmemb == 0) {
        return 0;
    }
    std::size_t totalSize = size * nmemb;
    ((std::string*)userp)->append((char*)contents, totalSize);
    return totalSize;
}

// Callback estatico para el progreso
int CurlClient::ProgressCallback(void* clientp, double dltotal, double dlnow, double ultotal, double ulnow) {
	// En VS2010 leemos el flag con Interlocked
    if (InterlockedExchangeAdd(&g_abortScrapping, 0) == 1) {
        return 1; // Esto fuerza a CURLcode a ser CURLE_ABORTED_BY_CALLBACK
    }
	
	ProgressData* p = (ProgressData*)clientp;
	if (p) {
		/* dltotal solo se conoce si el servidor manda Content-Length. Las descargas
		 * troceadas (chunked; p.ej. ficheros sacados de un .rar/.zip de archive.org
		 * con view_archive.php) lo dejan siempre a 0: entonces solo hay KB recibidos.
		 * progressVar es una fraccion 0..1 (el menu de BIOS la pinta x100). */
		if (p->progressVar && dltotal > 0)
			*(p->progressVar) = (float)(dlnow / dltotal);
		if (p->kbVar)
			*(p->kbVar) = (float)(dlnow / 1024.0);
		
		if (p->progressStrVar) {
			static char buf[50]; // Buffer temporal local (no hace falta en el struct)
			if (dltotal > 0.0) {
				int pct = static_cast<int>((dlnow / dltotal) * 100.0);
				_snprintf(buf, 50, "%d%%", pct);
			} else {
				_snprintf(buf, 50, "%.0f KB", dlnow / 1024.0);
			}
        
			// Al asignar al puntero desreferenciado, actualizamos el string original:
			// Bloqueamos -> Escribimos -> Desbloqueamos
			p->progressStrVar->setStr(buf);
		}
	}
    return 0;
}

// Esta funcion se ejecuta despues de socket() pero antes de connect()
int CurlClient::curl_sockopt_callback(void *clientp, curl_socket_t curlfd, curlsocktype purpose) {
	DWORD bypass = 1;
	// Aplicamos el parche magico de Xbox 360
	if (setsockopt(curlfd, SOL_SOCKET, 0x5801, (char*)&bypass, sizeof(bypass)) != 0) {
		LOG_DEBUG("Error aplicando bypass en socket de cURL\n");
	}

	/* Buffer de recepcion TCP. Sin XNetStartup propio, la 360 da a cada socket
	 * 16 KB (cfgSockDefaultRecvBufsizeInK, winsockx.h): como la ventana TCP no
	 * puede ser mayor que el buffer, la velocidad maxima queda en 16 KB / RTT
	 * (~100 KB/s contra servidores de EE.UU. como archive.org). Se amplia aqui,
	 * antes de connect(), que es cuando se anuncia la ventana. */
	int rcvbuf = 256 * 1024;
	if (setsockopt(curlfd, SOL_SOCKET, SO_RCVBUF, (char*)&rcvbuf, sizeof(rcvbuf)) != 0) {
		LOG_DEBUG("Error ampliando SO_RCVBUF del socket de cURL (%d)\n", WSAGetLastError());
	}
	{
		static bool informado = false;   /* solo la primera vez: valor que acepta el sistema */
		if (!informado) {
			int efectivo = 0;
			int len = sizeof(efectivo);
			if (getsockopt(curlfd, SOL_SOCKET, SO_RCVBUF, (char*)&efectivo, &len) == 0)
				LOG_DEBUG("cURL: SO_RCVBUF pedido %d, efectivo %d\n", rcvbuf, efectivo);
			informado = true;
		}
	}
	return CURL_SOCKOPT_OK;
}

int CurlClient::debug_callback(CURL *handle, curl_infotype type,
                          char *data, size_t size, void *userptr) {
    (void)handle; (void)userptr;
    
    if(type == CURLINFO_TEXT || type == CURLINFO_HEADER_IN || type == CURLINFO_HEADER_OUT) {
        // En Xbox 360, mejor imprimir trozos pequenyos para no saturar el bus de debug
        char buffer[128]; 
        size_t copySize = (size > 128) ? 128 : size;
        
        memcpy(buffer, data, copySize);
        buffer[copySize - 1] = '\0';
        
        // Solo imprimir si hay contenido real para no saturar el canal de comunicacion XDK
        if (copySize > 0) {
			LOG_DEBUG("CURL: %s", buffer);
        }
    }
    return 0;
}

std::string CurlClient::getHrefContent(const std::string &data, std::size_t startPos, std::size_t aTagEnd, std::string base, std::string prop){
	std::string url;
	size_t propContentIni = std::string(prop + "=\"").length();
	// href del enlace (viene con backslashes: \snes\588436-...) -> URL completa
	size_t propPos = data.find(prop + "=\"", startPos);
	if (propPos != std::string::npos && propPos < aTagEnd) {
		size_t hrefStart = propPos + propContentIni; // strlen("href=\"")
		size_t hrefEnd = data.find('"', hrefStart);
		if (hrefEnd != std::string::npos) {
			std::string href = data.substr(hrefStart, hrefEnd - hrefStart);
			for (size_t i = 0; i < href.size(); ++i)
				if (href[i] == '\\') href[i] = '/';
			if (!href.empty())
				url = base + (base.back() != '/' && href.front() != '/' ? "/" : "") + href;
		}
	}
	return url;
}

#ifdef _XBOX
#include <winsockx.h>
#ifdef __cplusplus
extern "C" {
#endif

	struct hostent* gethostbyaddr(const char* addr, int len, int type) {
		static struct hostent h;
		static char host_name[256];
		static unsigned long address_list;
		static char* h_addr_ptrs[2];
		static char* host_aliases[1] = { NULL };

		if (type != AF_INET || len != sizeof(struct in_addr)) {
			return NULL;
		}

		struct in_addr* in = (struct in_addr*)addr;
		char ip_str[32];

		// Reemplazo nativo a inet_ntoa usando la estructura de sockets de Windows/Xbox
		sprintf_s(ip_str, sizeof(ip_str), "%d.%d.%d.%d",
				  in->S_un.S_un_b.s_b1,
				  in->S_un.S_un_b.s_b2,
				  in->S_un.S_un_b.s_b3,
				  in->S_un.S_un_b.s_b4);
    
		// Por defecto, usamos la IP como respaldo si cURL no resuelve nada
		strcpy_s(host_name, sizeof(host_name), ip_str);

		// Consulta de DNS mediante cURL
		CURL* curl = curl_easy_init();
		if (curl) {
			curl_easy_setopt(curl, CURLOPT_URL, ip_str);
			curl_easy_setopt(curl, CURLOPT_NOBODY, 1L); 
			curl_easy_setopt(curl, CURLOPT_TIMEOUT, 3L); 

			if (curl_easy_perform(curl) == CURLE_OK) {
				char* resolved_url = NULL;
				if (curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &resolved_url) == CURLE_OK && resolved_url) {
					char* clean_host = resolved_url;
					if (strncmp(clean_host, "http://", 7) == 0) clean_host += 7;
					if (strncmp(clean_host, "https://", 8) == 0) clean_host += 8;
                
					strcpy_s(host_name, sizeof(host_name), clean_host);
				}
			}
			curl_easy_cleanup(curl);
		}

		// Estructurar la respuesta para el motor de TyrQuake
		address_list = in->s_addr;
		h_addr_ptrs[0] = (char*)&address_list;
		h_addr_ptrs[1] = NULL;

		h.h_name = host_name;
		h.h_aliases = host_aliases;
		h.h_addrtype = AF_INET;
		h.h_length = sizeof(struct in_addr);
		h.h_addr_list = h_addr_ptrs;

		return &h;
	}

	// 1. Solución para inet_aton
    // Convierte una cadena "X.X.X.X" en una estructura de dirección de red (in_addr)
    int inet_aton(const char *cp, struct in_addr *inp) {
        unsigned int b1, b2, b3, b4;
        
        // Escaneamos los 4 segmentos de la IP de forma segura
        if (sscanf_s(cp, "%u.%u.%u.%u", &b1, &b2, &b3, &b4) != 4) {
            return 0; // Error de parseo
        }
        
        // Validamos que ningún byte exceda el límite de 255
        if (b1 > 255 || b2 > 255 || b3 > 255 || b4 > 255) {
            return 0;
        }

        // Reconstruimos los bytes en la estructura de destino
        inp->S_un.S_un_b.s_b1 = (unsigned char)b1;
        inp->S_un.S_un_b.s_b2 = (unsigned char)b2;
        inp->S_un.S_un_b.s_b3 = (unsigned char)b3;
        inp->S_un.S_un_b.s_b4 = (unsigned char)b4;
        
        return 1; // Éxito
    }

    // 2. Solución para inet_ntoa
    // Convierte una estructura in_addr en texto legible "X.X.X.X"
    char* inet_ntoa(struct in_addr in) {
        // Usamos una variable estática local compartiendo el comportamiento del original thread-unsafe
        static char buffer[32]; 
        
        sprintf_s(buffer, sizeof(buffer), "%d.%d.%d.%d",
                  in.S_un.S_un_b.s_b1,
                  in.S_un.S_un_b.s_b2,
                  in.S_un.S_un_b.s_b3,
                  in.S_un.S_un_b.s_b4);
                  
        return buffer;
    }

    // 3. Solución para inet_pton
    // Equivalente seguro multiespecificación, TyrQuake solo la usa para AF_INET (IPv4)
    int inet_pton(int af, const char *src, void *dst) {
        if (af != AF_INET) {
            return -1; // Xbox 360 no da soporte nativo a IPv6 (AF_INET6) en este entorno
        }
        
        if (src == NULL || dst == NULL) {
            return 0;
        }

        // Delegamos de forma limpia en nuestra función inet_aton ya definida arriba
        return inet_aton(src, (struct in_addr*)dst);
    }

    // ========================================================================
    // Stubs de CRT / WinSock / curl que el XDK (Xbox 360) no provee, requeridos
    // al enlazar libcurl (PPC) y wolfssl (PPC). Implementaciones minimas: las
    // rutas que los usan (keylog, session cache persistente, multi async,
    // cookies con nombres UTF-8) no son criticas para el scraping via curl_easy.
    // ========================================================================

    // curl: CRT no disponible en el XDK
    char *getenv(const char *name) { (void)name; return NULL; } // Xbox no tiene variables de entorno
    char *_fullpath(char *absPath, const char *relPath, size_t maxLength) {
        if (!absPath || !relPath || maxLength == 0) return NULL;
        strncpy(absPath, relPath, maxLength);
        absPath[maxLength - 1] = '\0';
        return absPath;
    }

    // curl: wrappers WinAPI/curlx (ASCII; el XDK no tiene _wfopen ni estas curlx_*)
    FILE *curlx_win32_fopen(const char *filename, const char *mode) { return fopen(filename, mode); }
    int curlx_win32_rename(const char *oldpath, const char *newpath) { return rename(oldpath, newpath); }
    int curlx_win32_open(const char *filename, int oflag, ...) { (void)filename; (void)oflag; return -1; }
    int curlx_win32_stat(const char *path, void *buffer) { (void)path; (void)buffer; return -1; }
    const char *curlx_get_winapi_error(unsigned long err, char *buf, size_t buflen) {
        if (buf && buflen) { _snprintf(buf, buflen, "winapi error %lu", err); buf[buflen - 1] = '\0'; }
        return buf;
    }

    // curl multi: eventos WinSock async (no usados en la ruta curl_easy de Xbox)
    int WSAEnumNetworkEvents(SOCKET s, void *hEvent, void *lpNetworkEvents) {
        (void)s; (void)hEvent; (void)lpNetworkEvents; return -1;
    }
#ifdef __cplusplus
}
#endif
#endif