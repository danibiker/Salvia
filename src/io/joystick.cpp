#include <SDL.h>
#include <io/joystick.h>
#include <io/hotkeys.h>
#include <io/filelist.h>
#include <io/dirutil.h>
#include <const/constant.h>
#include <io/cfgloader.h>
#include <io/fileio.h>
#include <io/joyprofiles.h>
#include <cmath>
#include <set>
#include <libretro.h>

extern void retro_set_controller_port_device(unsigned port, unsigned device);

#ifdef _XBOX
/* Canal POR RATON del plugin hidmouse (libSDLx360/SDL_xboxhidmouse.cpp). No
 * pasa por SDL a proposito: SDL 1.2 tiene un unico cursor y volveria a
 * fusionar los ratones. Ver Joystick::updateMice. */
extern "C" int  XBOX_HIDMouse_DeviceCount(void);
extern "C" int  XBOX_HIDMouse_DeviceConnected(int idx);
extern "C" void XBOX_HIDMouse_DrainDevice(int idx, int* dx, int* dy, int* dwheel,
                                          unsigned int* buttons);
#endif

// Bridge to the core's libretro keyboard callback (registered via
// RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK in salvia.cpp). DOSBox-Pure
// and similar cores depend on receiving key events through this path.
extern "C" void salvia_dispatch_keyboard_event(bool down, unsigned retro_keycode,
                                               uint32_t character, uint16_t modifiers);

extern retro_keyboard_event_t core_key_callback;

// Estructura temporal para almacenar los perfiles definidos en RETROPAD_LIST
struct PadProfile {
    std::vector<int> btns, hats, axis;
    std::vector<int> anlg;
	int joyTypeIdx;
	/* 'anlg=' es una clave posterior al resto del formato. Sin este flag, un .joy
	 * antiguo (que no la trae) aplicaria el vector vacio y machacaria los defaults
	 * que dejo configMapperRetro, igual que hacen hoy anal= y joytype=. */
	bool hasAnlg;
	/* Idem para 'dz=' (deadzone del mando), tambien posterior al formato. */
	int  dz;
	bool hasDz;
	PadProfile(): joyTypeIdx(0), hasAnlg(false), dz(DEADZONE_DEFAULT_IDX), hasDz(false) {}
};

Joystick::Joystick(){
	ignoreButtonRepeats = false;
	this->w = 0;
    this->h = 0;
    gestorCursor = new CursorGestor();
	setCursor(cursor_hidden);
	hotkeys = new Hotkeys(&this->inputs);
	memset(startHoldFrames, 0, sizeof(startHoldFrames));
	resetHotkeyEnabler();
	/* Sin mando, ejes sin traducir y ninguno disponible (ver init_all_joysticks) */
	for (int p = 0; p < MAX_PLAYERS; p++){
		for (int a = 0; a < MAX_ANALOG_AXIS; a++){
			axisCanon[p][a] = a;
			axisReach[p][a] = false;
		}
		dpadIsAxis[p] = false;
	}
	infoButtonsDirty = true;

	descs = NULL;
	descs_count = 0;
}

/**
* Traduce el eje de un SDL_JOYAXISMOTION a la numeracion de la plataforma (ver
* JoyProfiles::axisMap). Lo tienen que llamar TODOS los que leen esos eventos
* (pollKeys y el menu de asignacion), o un mismo eje tendria dos numeros.
*/
void Joystick::remapAxisEvent(SDL_Event &event){
	if (event.type != SDL_JOYAXISMOTION) return;
	const unsigned int p = (unsigned int)event.jaxis.which;
	const unsigned int a = (unsigned int)event.jaxis.axis;
	if (p >= MAX_PLAYERS || a >= MAX_ANALOG_AXIS) return;
	event.jaxis.axis = (Uint8)axisCanon[p][a];
}

/**
* true si la direccion virtual 'virt' (eje*2 + signo, en la numeracion de la
* plataforma) le llega de algun eje del mando 'joyId'.
*/
bool Joystick::isAxisDirAvailable(int joyId, int virt){
	if (joyId < 0 || joyId >= MAX_PLAYERS || virt < 0) return false;
	const int axis = virt >> 1;
	return axis < MAX_ANALOG_AXIS && axisReach[joyId][axis];
}

/**
* Olvida el estado del habilitador de hotkeys oculto (menus, cambio de juego...)
*/
void Joystick::resetHotkeyEnabler(){
	memset(hotkeyEnablerToCore, 0, sizeof(hotkeyEnablerToCore));
	memset(hkPulsadoDesde, 0, sizeof(hkPulsadoDesde));
	memset(hkEnviarHasta, 0, sizeof(hkEnviarHasta));
	memset(hkUsada, 0, sizeof(hkUsada));
	memset(hkMantenido, 0, sizeof(hkMantenido));
}

Joystick::~Joystick(){
	close_joysticks();
	delete hotkeys;
}

/**
*
*/
bool Joystick::init_all_joysticks() {
    SDL_InitSubSystem(SDL_INIT_JOYSTICK);
    mNumJoysticks = SDL_NumJoysticks();
	
	for (int joyId = 0; joyId < MAX_PLAYERS; joyId++) {
        g_joysticks[joyId] = SDL_JoystickOpen(joyId);
		if (g_joysticks[joyId]) {
			inputs.names[joyId] = Constant::Trim(SDL_JoystickName(joyId));
			/* Copia que no pisa la carga: es la que permite reconocer el mando. */
			inputs.physicalNames[joyId] = inputs.names[joyId];
			/* Cuantos ejes/botones/hats dice SDL que tiene el mando. Sin esto no hay
			 * forma de saber que numero de eje es cada stick, que NO coincide entre
			 * plataformas ni entre drivers, y es de lo primero que hace falta cuando
			 * un remapeo no responde. */
			LOG_INFO("Joystick %d: '%s' -> %d ejes, %d botones, %d hats", joyId,
				inputs.names[joyId].c_str(),
				SDL_JoystickNumAxes(g_joysticks[joyId]),
				SDL_JoystickNumButtons(g_joysticks[joyId]),
				SDL_JoystickNumHats(g_joysticks[joyId]));
			inputs.joyTypeIdx[joyId] = 0;
			//Setting mappers for the frontend
			/* Numeracion de los ejes de este mando: si su perfil dice que un eje es
			 * otra cosa que en el mando de Xbox (el stick derecho en Z, por ejemplo),
			 * se traduce al numero que espera el resto del codigo. Antes de los
			 * configMapper*, que miran que direcciones tiene el mando. */
			{
				const int nAxes = SDL_JoystickNumAxes(g_joysticks[joyId]);
				int canon[MAX_ANALOG_AXIS];
				const bool traducido = JoyProfiles::axisMap(inputs.physicalNames[joyId], nAxes, canon, MAX_ANALOG_AXIS);
				for (int a = 0; a < MAX_ANALOG_AXIS; a++){
					axisCanon[joyId][a] = a;
					axisReach[joyId][a] = false;
				}
				std::string traza;
				for (int a = 0; a < nAxes && a < MAX_ANALOG_AXIS; a++){
					axisCanon[joyId][a] = canon[a];
					axisReach[joyId][canon[a]] = true;
					traza += " " + Constant::intToString(a) + "->" + Constant::intToString(canon[a]);
				}
				if (traducido)
					LOG_INFO("Joystick %d: ejes traducidos segun su perfil:%s", joyId, traza.c_str());
			}
			/* Mando que entrega la cruceta como ejes: lo dice su perfil, o, sin
			 * perfil, que no tenga hat y si dos ejes (los mandos de NES/SNES por USB
			 * baratos). Los defaults del core la convierten en cruceta y los menus
			 * la leen aunque "Analog pad" este apagado. */
			{
				const t_joy_profile *prof = JoyProfiles::find(inputs.physicalNames[joyId]);
				if (prof != NULL) {
					dpadIsAxis[joyId] = !prof->dpadHat && (prof->dpadAxis[0] >= 0 || prof->dpadAxis[1] >= 0
						|| prof->dpadAxis[2] >= 0 || prof->dpadAxis[3] >= 0);
				} else {
					dpadIsAxis[joyId] = SDL_JoystickNumHats(g_joysticks[joyId]) == 0
						&& SDL_JoystickNumAxes(g_joysticks[joyId]) >= 2;
				}
				if (dpadIsAxis[joyId])
					LOG_INFO("Joystick %d: la cruceta llega como ejes", joyId);
			}
			configMapperFrontend(inputs.mapperFrontend, joyId);
			//Setting mappers for the core's emulator
			configMapperRetro(inputs.mapperCore, joyId);
			/* Hotkeys por defecto con los botones de ESTE mando: con perfil en la
			 * base de datos (io/joyprofiles.h), SELECT y compania son los suyos y no
			 * los del mando de Xbox. Luego [HOTKEYS] de retropad.ini manda, si existe. */
			{
				int sdlOfLogical[JOYPROF_LOGICAL];
				for (int l = 0; l < JOYPROF_LOGICAL; l++)
					sdlOfLogical[l] = JoyProfiles::sdlBtnOfLogical(inputs.physicalNames[joyId], l);
				hotkeys->setDefaults(&inputs, joyId, sdlOfLogical);
			}
		}
	}
	std::string ruta = Constant::getAppDir() + Constant::getFileSep() + RETROPAD_INI;
	loadButtonsRetro(ruta);
	return true;
}

void Joystick::updateTypes(){
	for (int i=0; i < MAX_PLAYERS; i++){
		if (inputs.joyTypeIdx[i] < (int)g_ports[i].available_types.size()){
			auto joyType = g_ports[i].available_types[inputs.joyTypeIdx[i]];
			g_ports[i].current_device_id = joyType.first;
			g_ports[i].current_desc = joyType.second;
		} else {
			g_ports[i].current_device_id = RETRO_DEVICE_JOYPAD;
			g_ports[i].current_desc = "Retro pad";
		}
		retro_set_controller_port_device(i, g_ports[i].current_device_id);
	}
}

/**
*
*/
void Joystick::configMapperFrontend(t_joy_mapper& mapper, int joyId){
	int hatsDirections = sizeof(configurableSdlHats) / sizeof(configurableSdlHats[0]);
	int arrNButtons = sizeof(configurableFrontButtons) / sizeof(configurableFrontButtons[0]);
	int arrNAxis = sizeof(configurableSdlFrontAxis) / sizeof(configurableSdlFrontAxis[0]);

	int nhats = SDL_JoystickNumHats(g_joysticks[joyId]);
	int nbuttons = SDL_JoystickNumButtons(g_joysticks[joyId]);

	/* Mismo caso que configMapperRetro: configurableFrontButtons va en orden
	 * LOGICO (A, B, X, Y, L, R, SELECT, START, L3, R3) y el indice que entrega
	 * SDL para cada uno lo da sdlIndexOfLogicalBtn.
	 *
	 * Sin esta traduccion, en la 360 el menu de asignacion del frontend mostraba
	 * START en la opcion que esta atada a JOY_BUTTON_L3 (el filtro del listado):
	 * L3 es el 8 del enum, el default lo ataba al SDL 8, y el SDL 8 de la 360 es
	 * fisicamente START. */
	/* Si el mando tiene perfil en la base de datos (io/joyprofiles.h), el indice
	 * sale del perfil y -1 es que el mando no tiene ese boton. Sin perfil,
	 * sdlBtnOf, como siempre. */
	const std::string &joyName = inputs.physicalNames[joyId];
	for (int logical=0; logical < arrNButtons; logical++){
		const int sdlBtn = JoyProfiles::sdlBtnOfLogical(joyName, logical);
		if (sdlBtn < 0 || sdlBtn >= nbuttons) continue;      /* el mando no llega a ese boton */
		mapper.setBtnFromSdl(joyId, sdlBtn, configurableFrontButtons[logical]);
	}

	if (nhats >= 1){
		for (int hatDir = 0; hatDir < hatsDirections; hatDir++){
			mapper.setHatFromSdl(joyId, (int)pow((double)2, hatDir), configurableSdlFrontHats[hatDir]);
		}
	}

	/* El eje 2 de Windows solo son los gatillos en el mando de Xbox. Si el perfil
	 * dice que L2/R2 son botones, ese eje es otra cosa (en muchos mandos, la X del
	 * stick derecho) y no puede disparar las acciones de los gatillos. */
	const bool trigBtns = JoyProfiles::triggersAreButtons(joyName);
	for (int axis=0; axis < arrNAxis; axis++){
		if (!isAxisDirAvailable(joyId, axis)) continue;   /* el mando no da esa direccion */
		const int dst = configurableSdlFrontAxis[axis];
		if (trigBtns && (dst == JOY_AXIS_L2 || dst == JOY_AXIS_R2)) continue;
		mapper.setAxisFromSdl(joyId, axis, dst);
	}
}

/**
*
*/
void Joystick::configMapperRetro(t_joy_mapper& mapper, int joyId){
	int hatsDirections = sizeof(configurableSdlHats) / sizeof(configurableSdlHats[0]);
	int arrNButtons = sizeof(configurablePortButtons) / sizeof(configurablePortButtons[0]);
	int arrNAxis = sizeof(configurableSdlAxis) / sizeof(configurableSdlAxis[0]);

	int nhats = SDL_JoystickNumHats(g_joysticks[joyId]);
	int nbuttons = SDL_JoystickNumButtons(g_joysticks[joyId]);

	/* configurablePortButtons va en orden LOGICO (A, B, X, Y, L, R, SELECT,
	 * START, L3, R3, L2, R2), no en orden de indice SDL: el numero que entrega
	 * SDL para cada uno lo da sdlIndexOfLogicalBtn, que no es la identidad en la
	 * 360. Antes se usaba la posicion del array como indice SDL y en la 360
	 * salian START, SELECT, L3 y R3 cruzados. */
	/* Con perfil en la base de datos (io/joyprofiles.h), el indice de cada boton
	 * sale del perfil (-1: el mando no lo tiene). Sin perfil, sdlBtnOf. */
	const std::string &joyName = inputs.physicalNames[joyId];
	const t_joy_profile *prof = JoyProfiles::find(joyName);
	for (int logical=0; logical < arrNButtons; logical++){
		const int sdlBtn = JoyProfiles::sdlBtnOfLogical(joyName, logical);
		if (sdlBtn < 0 || sdlBtn >= nbuttons) continue;      /* el mando no llega a ese boton */
		mapper.setBtnFromSdl(joyId, sdlBtn, configurablePortButtons[logical]);
	}

	/* Mando que entrega la cruceta como ejes (dpadIsAxis, ver init_all_joysticks):
	 * no tiene hat, pero la cruceta del core se ata igual a las posiciones de hat,
	 * que encienden sus direcciones de eje (ver el final de la funcion). */
	const bool dpadPorEjes = dpadIsAxis[joyId];

	if (nhats >= 1 || dpadPorEjes){
		for (int hatDir = 0; hatDir < hatsDirections; hatDir++){
			mapper.setHatFromSdl(joyId, (int)pow((double)2, hatDir), configurableSdlHats[hatDir]);
		}
	}

	/* Como en configMapperFrontend: si L2/R2 son botones, el eje 2 de Windows no
	 * son los gatillos combinados del mando de Xbox. */
	const bool trigBtns = JoyProfiles::triggersAreButtons(joyName);
	for (int axis=0; axis < arrNAxis; axis++){
		if (!isAxisDirAvailable(joyId, axis)) continue;   /* el mando no da esa direccion */
		const int dst = configurableSdlAxis[axis];
		if (trigBtns && (dst == RETRO_DEVICE_ID_JOYPAD_L2 || dst == RETRO_DEVICE_ID_JOYPAD_R2)) continue;
		mapper.setAxisFromSdl(joyId, axis, dst);
	}

	/* Direcciones analogicas: por defecto IDENTIDAD, o sea cada direccion del stick
	 * se comporta como ella misma y el core recibe el analogico de siempre. El que
	 * quiera el stick como cruceta asigna sus cuatro direcciones a posiciones de
	 * hat; ya no hay interruptor global (el antiguo axisAsPad).
	 * Solo se asignan las direcciones que el mando puede dar, en la numeracion de
	 * la plataforma (isAxisDirAvailable). Las que no lleguen quedan a -1. */
	for (int slot = 0; slot < ANALOG_TARGETS; slot++){
		const int virt = analogSlotAxis[slot];
		mapper.setAnalogDst(joyId, slot, isAxisDirAvailable(joyId, virt) ? virt : -1);
	}

	/* La cruceta por ejes: cada direccion del eje se convierte en su posicion de
	 * hat, igual que si el usuario asignara el stick a la cruceta en el menu.
	 * Solo los ejes 0 y 1 (virtuales 0..3), los unicos que DirectInput, de donde
	 * sale el perfil, y WinMM, que es lo que lee SDL, numeran igual. */
	if (dpadPorEjes){
		static const int hatOfDir[4] = { SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT };
		for (int d = 0; d < 4; d++){
			/* Sin perfil, la de un mando sin hat va en los ejes 0 y 1:
			 * arriba -1, abajo +1, izquierda -0, derecha +0 */
			static const int dpadSinPerfil[4] = { 2, 3, 0, 1 };
			const int virt = prof != NULL ? prof->dpadAxis[d] : dpadSinPerfil[d];
			if (virt < 0 || virt > 3) continue;
			/* virt va en la numeracion del mando; la del resto del codigo es la
			 * de la plataforma (ver remapAxisEvent) */
			const int canonVirt = axisCanon[joyId][virt >> 1] * 2 + (virt & 1);
			if (!isAxisDirAvailable(joyId, canonVirt)) continue;
			const int slot = t_joy_mapper::analogSlotOfVirtual(canonVirt);
			if (slot < 0) continue;
			mapper.setAnalogDst(joyId, slot, ANALOG_DST_HAT_BASE + hatOfDir[d]);
		}
	}
}

/**
*
*/
std::string Joystick::saveButtonsRetroGame() {
	if (!romPaths.rompath.empty()){
		dirutil dir;
		std::string rutaGuardado = dir.getFolder(romPaths.rompath) + Constant::getFileSep() + dir.getFileNameNoExt(romPaths.rompath) + CFG_JOY_EXT;
		saveButtonsConfig(rutaGuardado, false);
		return rutaGuardado;
	} else {
		return "";
	}
}

std::string Joystick::saveButtonsRetroCore() {
	std::string coreDefaultsPath = Constant::getAppDir() + std::string(Constant::tempFileSep) + "config"
		+ std::string(Constant::tempFileSep) + PREFIX_DEFAULTS + CfgLoader::configMain[cfg::libretro_core].valueStr + CFG_JOY_EXT;

	saveButtonsConfig(coreDefaultsPath, false);
	return coreDefaultsPath;
}
/**
*
*/
std::string Joystick::saveButtonsRetroDefault() {
	std::string rutaGuardado = Constant::getAppDir() + Constant::getFileSep() + RETROPAD_INI;
	setInfoButtons();
	return saveButtonsConfig(rutaGuardado);
}

/**
* Lee los perfiles que YA hay en el fichero que vamos a sobrescribir.
*
* Hace falta porque saveButtonsConfig reescribe el fichero entero a partir de los
* mandos CONECTADOS en ese momento: sin esto, guardar con un mando de Xbox borraba
* el perfil que se hubiera guardado antes con, por ejemplo, uno de SNES. El formato
* siempre admitio varios bloques 'name=' en [RETROPAD_LIST] -- lo que faltaba era
* conservarlos.
*
* Los bloques se guardan como TEXTO CRUDO a proposito: de un perfil de un mando que
* no esta conectado no queremos reinterpretar nada, solo devolverlo intacto (incluidas
* claves que esta version no conozca).
*
* 'orden' preserva el orden de aparicion para que el fichero no se baraje en cada
* guardado y los diffs sigan siendo legibles.
*/
static void readExistingProfiles(const std::string &ruta,
                                 std::vector<std::string> &orden,
                                 std::map<std::string, std::vector<std::string> > &bloques,
                                 std::map<int, std::string> &asignaciones) {
    std::vector<std::string> lineas;
    std::string currentSection = "";
    std::string currentProfile = "";

    FileList::cargarVector(ruta, lineas);

    for (std::size_t i = 0; i < lineas.size(); ++i) {
        std::string line = Constant::Trim(lineas[i]);
        if (line.empty()) continue;

        if (line[0] == '[' && line[line.size() - 1] == ']') {
            currentSection = line;
            currentProfile = "";
            continue;
        }

        if (currentSection == "[RETROPAD_LIST]") {
            if (line.find("name=") == 0) {
                currentProfile = line.substr(5);
                if (!bloques.count(currentProfile)) orden.push_back(currentProfile);
                bloques[currentProfile].clear();
            } else if (!currentProfile.empty()) {
                bloques[currentProfile].push_back(line);
            }
        } else if (currentSection == "[RETROPAD]") {
            std::size_t eqPos = line.find('=');
            if (eqPos == std::string::npos) continue;
            std::string key = line.substr(0, eqPos);
            int p = -1;
            for (std::size_t c = 0; c < key.size(); c++) {
                if (key[c] >= '0' && key[c] <= '9') { p = key[c] - '0'; break; }
            }
            if (p >= 0 && p < MAX_PLAYERS) asignaciones[p] = line.substr(eqPos + 1);
        }
    }
}

/**
*
*/
std::string Joystick::saveButtonsConfig(std::string ruta, bool hotkeysAndFrontend) {
    std::vector<std::string> fileConfigJoystick;

    /* Lo que ya hubiera en el fichero, para fusionarlo en vez de machacarlo. */
    std::vector<std::string> prevOrden;
    std::map<std::string, std::vector<std::string> > prevBloques;
    std::map<int, std::string> prevAsignacion;
    readExistingProfiles(ruta, prevOrden, prevBloques, prevAsignacion);

    /* Perfiles que escribe ESTA pasada. Un perfil previo con el mismo nombre queda
     * sustituido por el nuevo, que es justo lo que se espera al reguardar el mismo
     * mando; los demas se copian tal cual mas abajo. */
    std::set<std::string> perfilesEscritos;

    fileConfigJoystick.push_back("[RETROPAD_LIST]");

    // Vector para guardar el nombre del perfil asignado a cada jugador
    std::vector<std::string> playerProfileNames(MAX_PLAYERS, "");
    /* Firma de mapeo -> nombre del perfil que ya la escribio. Era un vector que solo
     * guardaba la firma, asi que al encontrar una repetida no habia forma de saber DE
     * QUE JUGADOR era, y el codigo de abajo copiaba el nombre del jugador 0 sin
     * comprobar nada. */
    std::map<std::string, std::string> savedSignatures;

    /* Un perfil pertenece a un MANDO, asi que tanto la condicion de "hay algo que
     * guardar" como el nombre del bloque salen de physicalNames, no de names.
     *
     * Con names[] el resultado era erroneo en cuanto habia mas de un perfil en el
     * fichero: la carga deja en names[p] el nombre del perfil aplicado, que puede ser
     * el de OTRO mando (cuando se resuelve por el respaldo player<N>_name), y al
     * guardar se habria sobrescrito el perfil de ese otro mando con este mapeo. */
    for (int p = 0; p < MAX_PLAYERS; p++) {
        if (inputs.physicalNames[p].empty()) {
            playerProfileNames[p] = "None";
            continue;
        }

        // 1. Generar una "firma" única del mapeo de este jugador
        std::string signature = "";
        for (int i = 0; i < MAX_SDL_BUTTONS; i++)    signature += Constant::intToString(inputs.mapperCore.sdlToBtn[p][i]) + ",";
        signature += "|";
        for (int i = 0; i < MAX_SDL_HAT_VALUES; i++) signature += Constant::intToString(inputs.mapperCore.sdlToHat[p][i]) + ",";
        signature += "|";
        for (int i = 0; i < MAX_SDL_AXIS_DIRS; i++)  signature += Constant::intToString(inputs.mapperCore.sdlToAxis[p][i]) + ",";
        signature += "|";
        for (int i = 0; i < ANALOG_TARGETS; i++) signature += Constant::intToString(inputs.mapperCore.analogDst[p][i]) + ",";
        /* La deadzone entra en la firma: dos mandos con el mismo mapeo pero
         * distinto umbral NO pueden compartir perfil, o al reusar el bloque uno
         * de los dos se quedaria con el umbral del otro. */
        signature += "|dz" + Constant::intToString(inputs.mapperCore.deadzoneIdx[p]);

		if (!hotkeysAndFrontend)
			/* Era 'signature += inputs.joyTypeIdx[p]', o sea operator+=(char): metia
			 * el CARACTER con ese codigo, no los digitos. Con joyTypeIdx==0 colaba un
			 * '\0' en medio de la firma y la deduplicacion no distinguia tipos. */
			signature += Constant::intToString(inputs.joyTypeIdx[p]);

        /* 2. Si esta configuracion exacta ya se escribio, reusar SU nombre de perfil.
         * El bucle anterior recorria los jugadores previos pero asignaba y hacia break
         * en la primera iteracion, sin comparar: siempre copiaba el nombre del jugador
         * 0. Con el jugador 0 en "None" y los jugadores 1 y 2 compartiendo mapeo, el 2
         * acababa con "player2_name=None". */
        bool yaEscrito = false;
        std::map<std::string, std::string>::iterator itSig = savedSignatures.find(signature);
        if (itSig != savedSignatures.end()) {
            playerProfileNames[p] = itSig->second;
            yaEscrito = true;
        }

        // 3. Si es una configuracion nueva o el nombre base ya existe, generar perfil
        if (!yaEscrito) {
            std::string baseName = Constant::Trim(inputs.physicalNames[p]);
            std::string finalMapperName = baseName;
            
            // Evitar colision de nombres de perfiles en el INI
            int count = 0;
            for (int i = 0; i < p; i++) {
                if (playerProfileNames[i] == finalMapperName) {
                    count++;
                    finalMapperName = baseName + "(" + Constant::intToString(count) + ")";
                    i = -1; // Reiniciar check para el nuevo nombre
                }
            }

            playerProfileNames[p] = finalMapperName;
            savedSignatures[signature] = finalMapperName;
            perfilesEscritos.insert(finalMapperName);

            // Escribir bloque de configuracion
            fileConfigJoystick.push_back("name=" + finalMapperName);
            
            std::string btns = "btns=";
            for (int i = 0; i < MAX_SDL_BUTTONS; i++)
                btns += Constant::intToString(inputs.mapperCore.sdlToBtn[p][i]) + (i < MAX_SDL_BUTTONS - 1 ? "," : "");
            fileConfigJoystick.push_back(btns);

            std::string hats = "hats=";
            for (int i = 0; i < MAX_SDL_HAT_VALUES; i++)
                hats += Constant::intToString(inputs.mapperCore.sdlToHat[p][i]) + (i < MAX_SDL_HAT_VALUES - 1 ? "," : "");
            fileConfigJoystick.push_back(hats);

            std::string axis = "axis=";
            for (int i = 0; i < MAX_SDL_AXIS_DIRS; i++)
                axis += Constant::intToString(inputs.mapperCore.sdlToAxis[p][i]) + (i < MAX_SDL_AXIS_DIRS - 1 ? "," : "");
            fileConfigJoystick.push_back(axis);

            /* Fuente fisica de cada una de las 8 direcciones analogicas. Va aqui y no
             * con anal=/joytype= porque, al contrario que esos dos, no depende del
             * core: es una preferencia del mando, como btns= o axis=. Clave nueva;
             * los ficheros antiguos no la traen y al cargarlos se respetan los
             * defaults (ver 'hasAnlg' en loadButtonsRetro). */
            std::string anlg = "anlg=";
            for (int i = 0; i < ANALOG_TARGETS; i++)
                anlg += Constant::intToString(inputs.mapperCore.analogDst[p][i]) + (i < ANALOG_TARGETS - 1 ? "," : "");
            fileConfigJoystick.push_back(anlg);

            /* Umbral del stick para pasar a boton/cruceta, como INDICE en
             * deadzoneValues[]. Igual que anlg=, es preferencia del mando y no
             * del core, y los ficheros antiguos no la traen: al cargarlos se
             * queda el default (ver 'hasDz' en loadButtonsRetro). */
            fileConfigJoystick.push_back("dz=" + Constant::intToString(inputs.mapperCore.deadzoneIdx[p]));

			//El tipo de dispositivo si depende del core, asi que solo va en los .joy.
			//"anal=" (el viejo axisAsPad) ya no se escribe: ahora cada direccion de
			//stick lleva su destino en anlg=. Se sigue leyendo por compatibilidad.
			if (!hotkeysAndFrontend){
				int joyType = inputs.joyTypeIdx[p];
				fileConfigJoystick.push_back("joytype=" + Constant::TipoToStr(joyType));
			}
            fileConfigJoystick.push_back(""); // Linea en blanco
        }
    }

    /* 4. Perfiles de mandos que ahora NO estan conectados: se copian tal cual.
     * Es lo que permite tener a la vez el perfil del mando de SNES y el de Xbox en
     * el mismo fichero aunque solo se pueda guardar con uno enchufado cada vez. */
    for (std::size_t i = 0; i < prevOrden.size(); i++) {
        const std::string &nombre = prevOrden[i];
        if (perfilesEscritos.count(nombre)) continue;   /* sustituido por el de arriba */
        if (nombre.empty() || nombre == "None") continue;

        fileConfigJoystick.push_back("name=" + nombre);
        std::vector<std::string> &bloque = prevBloques[nombre];
        for (std::size_t l = 0; l < bloque.size(); l++) {
            fileConfigJoystick.push_back(bloque[l]);
        }
        fileConfigJoystick.push_back(""); // Linea en blanco
    }

    // 5. Seccion de asignacion por jugador
    fileConfigJoystick.push_back("[RETROPAD]");
    for (int p = 0; p < MAX_PLAYERS; p++) {
        std::string nombre = playerProfileNames[p];
        /* Puerto sin mando conectado: conservamos lo que dijera el fichero en vez de
         * machacarlo con "None". Su bloque de perfil sigue estando (bucle de arriba),
         * asi que la asignacion sigue siendo valida cuando se vuelva a enchufar. */
        if (inputs.physicalNames[p].empty()) {
            std::map<int, std::string>::iterator itPrev = prevAsignacion.find(p);
            if (itPrev != prevAsignacion.end() && !itPrev->second.empty()) {
                nombre = itPrev->second;
            }
        }
        fileConfigJoystick.push_back("player" + Constant::intToString(p) + "_name=" + nombre);
    }

	if (hotkeysAndFrontend){
		fileConfigJoystick.push_back(""); // Linea en blanco
		fileConfigJoystick.push_back("[HOTKEYS]");
		/* Estas dos secciones son del mando del puerto 0 y no llevaban su nombre: al
		 * cargarlas con otro mando enchufado se aplicaban sus numeros de boton tal
		 * cual (ver el name= de [HOTKEYS] en loadButtonsRetro). */
		if (!inputs.physicalNames[0].empty())
			fileConfigJoystick.push_back("name=" + inputs.physicalNames[0]);
		std::string btns = "btns=";
		for (int i = 0; i < MAX_SDL_BUTTONS; i++)
			btns += Constant::intToString(inputs.mapperHotkeys.sdlToBtn[0][i]) + (i < MAX_SDL_BUTTONS - 1 ? "," : "");
		fileConfigJoystick.push_back(btns);

		std::string hats = "hats=";
		for (int i = 0; i < MAX_SDL_HAT_VALUES; i++)
			hats += Constant::intToString(inputs.mapperHotkeys.sdlToHat[0][i]) + (i < MAX_SDL_HAT_VALUES - 1 ? "," : "");
		fileConfigJoystick.push_back(hats);

		std::string axis = "axis=";
		for (int i = 0; i < MAX_SDL_AXIS_DIRS; i++)
			axis += Constant::intToString(inputs.mapperHotkeys.sdlToAxis[0][i]) + (i < MAX_SDL_AXIS_DIRS - 1 ? "," : "");
		fileConfigJoystick.push_back(axis);

		fileConfigJoystick.push_back(""); // Linea en blanco
		fileConfigJoystick.push_back("[FRONTEND]");
		if (!inputs.physicalNames[0].empty())
			fileConfigJoystick.push_back("name=" + inputs.physicalNames[0]);
		btns = "btns=";
		for (int i = 0; i < MAX_SDL_BUTTONS; i++)
			btns += Constant::intToString(inputs.mapperFrontend.sdlToBtn[0][i]) + (i < MAX_SDL_BUTTONS - 1 ? "," : "");
		fileConfigJoystick.push_back(btns);

		hats = "hats=";
		for (int i = 0; i < MAX_SDL_HAT_VALUES; i++)
			hats += Constant::intToString(inputs.mapperFrontend.sdlToHat[0][i]) + (i < MAX_SDL_HAT_VALUES - 1 ? "," : "");
		fileConfigJoystick.push_back(hats);

		axis = "axis=";
		for (int i = 0; i < MAX_SDL_AXIS_DIRS; i++)
			axis += Constant::intToString(inputs.mapperFrontend.sdlToAxis[0][i]) + (i < MAX_SDL_AXIS_DIRS - 1 ? "," : "");
		fileConfigJoystick.push_back(axis);

		std::string anal = "anal=";
		anal += Constant::intToString(inputs.frontAxisAsPad);
		fileConfigJoystick.push_back(anal);
	}
	
    FileList::guardarVector(ruta, fileConfigJoystick);
	Fileio::commit(ruta.c_str());
	
	//Reload the proper configuration
	loadRetroJoyIni();
    return ruta;
}

/**
* OJO: esta carga PISA las asignaciones que haya en memoria, incluidas las que
* el usuario acabe de hacer en el menu y no haya guardado.
*
* No es que haga un clear() al principio -- es mas sutil: los bucles de abajo
* recorren TODOS los valores de btns=/hats=/axis=, y para cada hueco vacio llaman a
* setBtnFromSdl/setHatFromSdl/setAxisFromSdl con -1. assignValue() con coreIdx=-1
* borra la entrada directa Y la inversa (su clearPrevious del paso 3), asi que
* cualquier mapeo que este en memoria y NO en el fichero desaparece.
*
* Y esto se llama al lanzar cada juego (GameMenu::setRomPaths -> <rom>.joy, o
* config/defaults_<core>.joy, o retropad.ini). Consecuencia practica: si
* reasignas algo en el menu y entras al juego sin usar "Guardar asignaciones",
* el cambio se pierde y parece que el remapeo no funciona. Costo dos sesiones de
* diagnostico averiguarlo; el volcado del final de esta funcion esta para que no
* vuelva a pasar.
*
* La excepcion es 'anlg=' (direcciones analogicas), que solo se aplica si la
* clave aparece de verdad en el fichero: ver el flag hasAnlg de PadProfile.
*
* Que perfil recibe cada puerto se decide DESPUES de parsear el fichero entero, en el
* bucle del final: primero por nombre del mando conectado, y si no hay coincidencia,
* por el player<N>_name del fichero.
*/
bool Joystick::loadButtonsRetro(std::string ruta) {

    std::vector<std::string> lineas;
    std::map<std::string, PadProfile> profiles;
    /* Las lineas de [RETROPAD] ya no se aplican segun se leen: se acumulan aqui y se
     * resuelven al final, cuando ya se conocen todos los perfiles del fichero. */
    std::map<int, std::string> asignaciones;
    std::string currentSection = "";
    /* [HOTKEYS]/[FRONTEND] guardadas con otro mando (ver su name=) */
    bool seccionDeOtroMando = false;
    std::string currentProfileName = "";

	FileList::cargarVector(ruta, lineas);
    if (lineas.empty()) return false;

	CfgLoader::appliedFileJoystick = dirutil::getFileName(ruta);

    for (std::size_t i = 0; i < lineas.size(); ++i) {
        std::string line = Constant::Trim(lineas[i]);
        if (line.empty()) continue;

        // Cambio de seccion
        if (line[0] == '[' && line[line.size() - 1] == ']') {
            currentSection = line;
            seccionDeOtroMando = false;
            continue;
        }
	
		// --- PARSEO DE SECCIONES ---
		if (currentSection == "[RETROPAD_LIST]") { 
            if (line.find("name=") == 0) {
                currentProfileName = line.substr(5);
            } else if (!currentProfileName.empty()) {
                if (line.find("btns=") == 0) 
                    profiles[currentProfileName].btns = Constant::splitInt(line.substr(5), ',');
                else if (line.find("hats=") == 0)
                    profiles[currentProfileName].hats = Constant::splitInt(line.substr(5), ',');
                else if (line.find("axis=") == 0)
                    profiles[currentProfileName].axis = Constant::splitInt(line.substr(5), ',');
                /* 'anal=' de [RETROPAD_LIST] era el viejo axisAsPad, que ya no existe:
                 * se ignora en silencio (el parser descarta las claves desconocidas).
                 * OJO: el 'anal=' de [FRONTEND] es OTRA cosa -- alimenta frontAxisAsPad,
                 * que es navegar los menus con el stick -- y ese SI se sigue leyendo. */
				else if (line.find("joytype=") == 0)
					profiles[currentProfileName].joyTypeIdx = Constant::strToTipo<int>(line.substr(8));
				else if (line.find("anlg=") == 0) {
					profiles[currentProfileName].anlg = Constant::splitInt(line.substr(5), ',');
					profiles[currentProfileName].hasAnlg = true;
				}
				else if (line.find("dz=") == 0) {
					profiles[currentProfileName].dz = Constant::strToTipo<int>(line.substr(3));
					profiles[currentProfileName].hasDz = true;
				}
            }
        } else if (currentSection == "[RETROPAD]") {
            // Formato: player0_name=Xbox Controller
            std::size_t eqPos = line.find('=');
            if (eqPos != std::string::npos) {
                std::string key = line.substr(0, eqPos);

                /* El numero de jugador sale de la propia clave: "player2_name" -> 2.
                 *
                 * Antes salia de un contador y 'key' se extraia sin llegar a usarse, con
                 * dos consecuencias: (a) un fichero con las lineas desordenadas o con
                 * algun jugador ausente se cargaba desplazado, porque las lineas "=None"
                 * tambien consumian posicion; y (b) 'int p = contador' iba DESPUES del
                 * incremento, asi que el jugador 0 solo se cargaba si el nombre del
                 * perfil casaba con el del mando conectado al puerto 0 -- con un .joy
                 * hecho con otro mando, el jugador 0 se quedaba sin cargar y el resto
                 * subia una posicion. */
                int p = -1;
                for (std::size_t c = 0; c < key.size(); c++) {
                    if (key[c] >= '0' && key[c] <= '9') {
                        p = key[c] - '0';
                        break;
                    }
                }
                if (p < 0 || p >= MAX_PLAYERS) continue;   /* clave sin numero util */

                asignaciones[p] = line.substr(eqPos + 1);
            }
        } else if (currentSection == "[HOTKEYS]" || currentSection == "[FRONTEND]") {
            /* name= dice con que mando se guardo la seccion (va antes que el resto).
             * En Windows, con otro mando en el puerto 0, sus numeros de boton no
             * significan lo mismo y se quedan los defaults de este (los de su perfil,
             * o los del mando de Xbox). Sin name= (ficheros anteriores) se aplica
             * como siempre. En la 360 todos los mandos son el mismo. */
            if (line.find("name=") == 0) {
                #ifndef _XBOX
                const std::string nombre = line.substr(5);
                seccionDeOtroMando = !inputs.physicalNames[0].empty() && nombre != inputs.physicalNames[0];
                if (seccionDeOtroMando)
                    LOG_DEBUG("loadButtonsRetro: %s es de '%s' y en el puerto 0 hay '%s': se quedan los defaults",
                        currentSection.c_str(), nombre.c_str(), inputs.physicalNames[0].c_str());
                #endif
                continue;
            }
            if (seccionDeOtroMando) continue;
            auto& targetMapper = (currentSection == "[HOTKEYS]") ? inputs.mapperHotkeys : inputs.mapperFrontend;
            if (line.find("btns=") == 0) {
                std::vector<int> v = Constant::splitInt(line.substr(5), ',');
                for (std::size_t j = 0; j < MAX_SDL_BUTTONS && j < v.size(); j++) targetMapper.setBtnFromSdl(0, j, v[j]);
            } else if (line.find("hats=") == 0) {
                std::vector<int> v = Constant::splitInt(line.substr(5), ',');
                for (std::size_t j = 0; j < MAX_SDL_HAT_VALUES && j < v.size(); j++) targetMapper.setHatFromSdl(0, j, v[j]);
            } else if (line.find("axis=") == 0) {
                std::vector<int> v = Constant::splitInt(line.substr(5), ',');
                for (std::size_t j = 0; j < MAX_SDL_AXIS_DIRS && j < v.size(); j++) targetMapper.setAxisFromSdl(0, j, v[j]);
            } else if (line.find("anal=") == 0){
				//Set a proper option for the frontend and don't rely only with the option assigned to the core
				inputs.frontAxisAsPad = (line.substr(5) == "1");
			} 
        } 
    }

	/* Relleno de hueco para los gatillos del frontend (JOY_AXIS_L2/R2). Son destinos
	 * posteriores al formato del fichero, asi que un retropad.ini ya guardado no los
	 * trae y las dos filas nuevas del menu saldrian sin asignar. Mismo espiritu que el
	 * flag hasAnlg de los perfiles: solo se rellena el hueco; si el fichero SI trae una
	 * atadura, se respeta.
	 *
	 * El default depende de la plataforma: en la 360 los gatillos son los botones SDL
	 * 10 (LT) y 11 (RT); en Windows son las dos mitades del eje 2, o sea las direcciones
	 * virtuales 5 (positivo = LT) y 4 (negativo = RT). */
	{
		const int triggerTarget[2] = { JOY_AXIS_L2, JOY_AXIS_R2 };
		#ifdef _XBOX
		const int triggerSdl[2] = { 10, 11 };
		#else
		const int triggerSdl[2] = { 5, 4 };
		#endif
		for (int t = 0; t < 2; t++){
			const int target = triggerTarget[t];
			if (inputs.mapperFrontend.getSdlBtn(0, target) > -1) continue;
			if (inputs.mapperFrontend.getSdlAxis(0, target) > -1) continue;
			#ifdef _XBOX
			inputs.mapperFrontend.setBtnFromSdl(0, triggerSdl[t], target);
			#else
			inputs.mapperFrontend.setAxisFromSdl(0, triggerSdl[t], target);
			#endif
			LOG_DEBUG("loadButtonsRetro: gatillo (destino %d) sin asignar, se pone el default (SDL %d)", target, triggerSdl[t]);
		}
	}

	/* --- Que perfil recibe cada puerto -------------------------------------------
	 * 1) Si hay un perfil cuyo name= es EXACTAMENTE el nombre del mando conectado,
	 *    ese. Asi conviven en el mismo fichero el perfil del mando de SNES y el del
	 *    de Xbox: se recupera el que toque segun lo que haya enchufado.
	 * 2) Si no, lo que diga player<N>_name.
	 *
	 * El original comparaba con find() -- subcadena -- y solo para el puerto 0. Aqui
	 * la comparacion es exacta, para que "Mando" no case con "Mando inalambrico".
	 *
	 * Con DOS MANDOS DEL MISMO MODELO el nombre no distingue cual es cual, asi que en
	 * ese caso se salta el paso 1 y manda el fichero: si no, los dos puertos cargarian
	 * el mismo perfil. */
	for (int p = 0; p < MAX_PLAYERS; p++) {
		std::string elegido = "";
		const std::string &fisico = inputs.physicalNames[p];

		if (!fisico.empty() && profiles.count(fisico)) {
			bool nombreUnico = true;
			for (int q = 0; q < MAX_PLAYERS; q++) {
				if (q != p && inputs.physicalNames[q] == fisico) { nombreUnico = false; break; }
			}
			if (nombreUnico) elegido = fisico;
		}

		if (elegido.empty()) {
			std::map<int, std::string>::iterator itAsig = asignaciones.find(p);
			if (itAsig != asignaciones.end() && profiles.count(itAsig->second)) {
				/* El perfil asignado puede ser de OTRO mando: el fichero se guardo con
				 * otro enchufado. En Windows los numeros de boton y de eje no significan
				 * lo mismo en dos mandos distintos, asi que el mapeo de otro no sirve:
				 * mejor los defaults de este (su perfil de io/joyprofiles.h, o los del
				 * mando de Xbox, que es lo que da cualquier mando XInput). Antes solo se
				 * hacia si el mando tenia perfil, y un mando de Xbox Series por
				 * Bluetooth, que no lo tiene, cargaba el mapeo del Logitech.
				 * "Nombre(1)" si es de este mando (dos iguales con mapeos distintos, ver
				 * saveButtonsConfig) y se aplica. En la 360 todos los mandos son el
				 * mismo (XInput con la numeracion fija de la consola) y siempre vale. */
				const std::string &asignado = itAsig->second;
				#ifdef _XBOX
				const bool deOtroMando = false;
				#else
				const bool deOtroMando = !fisico.empty() && asignado.compare(0, fisico.size(), fisico) != 0;
				#endif
				if (deOtroMando) {
					LOG_DEBUG("loadButtonsRetro: puerto %d ('%s'): el perfil '%s' es de otro mando, se quedan los defaults del suyo",
						p, fisico.c_str(), asignado.c_str());
				} else {
					elegido = asignado;
				}
			}
		}

		if (elegido.empty()) continue;   /* nada que aplicar a este puerto */

		{
			PadProfile& pf = profiles[elegido];
			/* El bucle esta acotado por el minimo entre el tamano del array y lo que
			 * traiga el fichero, asi que un .joy del formato anterior (31/31/31) se
			 * carga igual: los indices que sobran (boton >= 24, mascara de hat >= 16)
			 * no los usa nadie. */
			for (std::size_t j = 0; j < MAX_SDL_BUTTONS && j < pf.btns.size(); j++)    inputs.mapperCore.setBtnFromSdl(p, j, pf.btns[j]);
			for (std::size_t j = 0; j < MAX_SDL_HAT_VALUES && j < pf.hats.size(); j++) inputs.mapperCore.setHatFromSdl(p, j, pf.hats[j]);
			for (std::size_t j = 0; j < MAX_SDL_AXIS_DIRS && j < pf.axis.size(); j++)  inputs.mapperCore.setAxisFromSdl(p, j, pf.axis[j]);
			/* Solo si el fichero traia la clave: si no, se respetan los defaults de
			 * configMapperRetro en vez de dejarlo todo a -1. */
			if (pf.hasAnlg) {
				for (std::size_t j = 0; j < ANALOG_TARGETS && j < pf.anlg.size(); j++)
					inputs.mapperCore.setAnalogDst(p, j, pf.anlg[j]);
			}
			/* Idem con dz=: sin la clave se queda el default (10000), que es el
			 * valor que tenia la constante global. */
			if (pf.hasDz) {
				inputs.mapperCore.setDeadzoneIdx(p, pf.dz);
			}
			inputs.names[p] = elegido;
			//First assign the joystick type...
			inputs.joyTypeIdx[p] = pf.joyTypeIdx;
			//... and afterwards, make sure is not RETRO_DEVICE_NONE if there are more options
			//this is needed for dosbox-pure, to assign the default option to a joystick controller
			getCkeckedJoyTypeIndex(p);

			LOG_DEBUG("loadButtonsRetro: puerto %d ('%s') -> perfil '%s'", p,
				fisico.empty() ? "sin mando" : fisico.c_str(), elegido.c_str());
		}
	}

	/* Volcado del mapeo del core que queda tras cargar: solo jugador 0 y solo lo
	 * asignado. Es lo que hace falta para distinguir "el .joy no traia esa
	 * asignacion" de "la trae y el core no la usa" cuando un remapeo no responde. */
	LOG_DEBUG("loadButtonsRetro: '%s' -> mapeo del core (jugador 0)", ruta.c_str());
	for (int t = 0; t < MAX_TARGETS; t++){
		const int b = inputs.mapperCore.getSdlBtn(0, t);
		const int h = inputs.mapperCore.getSdlHat(0, t);
		const int a = inputs.mapperCore.getSdlAxis(0, t);
		if (b > -1 || h > -1 || a > -1)
			LOG_DEBUG("   destino %d: sdlBtn %d, sdlHat %d, sdlAxis %d", t, b, h, a);
	}
	for (int s = 0; s < ANALOG_TARGETS; s++){
		LOG_DEBUG("   analogico slot %d: fuente %d", s, inputs.mapperCore.getAnalogDst(0, s));
	}
    return true;
}

/**
* get the joytype index and make sure that the one we select is not RETRO_DEVICE_NONE if we
* have other options. Choose always RETRO_DEVICE_JOYPAD, if there was no device set
*/
int Joystick::getCkeckedJoyTypeIndex(int jPos){
	if (jPos < 0 || jPos >= MAX_PLAYERS)
		return 0;

	t_controller_port *port = &g_ports[jPos];

	if (port->available_types.size() > 0){
		// [XBOX360] Default sensato: NO quedarnos en "Disabled"
		// (RETRO_DEVICE_NONE). joyTypeIdx (indice en available_types) es lo
		// que updateTypes() aplica al core via retro_set_controller_port_device.
		// Solo lo ajustamos si apunta a NONE o esta fuera de rango (no pisamos
		// una eleccion valida ya hecha por el usuario/perfil). Preferimos
		// RETRO_DEVICE_JOYPAD: en dosbox-pure es "Use Gamepad Mapper" (el Pad
		// Mapper); en pcsxr-360 es "standard". Si no hay JOYPAD, el primer tipo
		// que no sea Disabled.
		int curIdx = inputs.joyTypeIdx[jPos];
		// [XBOX360] Un "Disabled" solo se corrige si esta en el INDICE 0, que
		// es el que se queda cuando nadie ha elegido nada (joyTypeIdx empieza
		// a 0): el caso de dosbox-pure. En otra posicion es una eleccion del
		// usuario y se respeta: xbox64 anuncia [0]="Mando de Nintendo 64" y
		// [1]="Desconectado", y antes este forzado lo devolvia a mando al
		// recargar el perfil.
		bool needDefault = (curIdx < 0
			|| curIdx >= (int)port->available_types.size()
			|| (curIdx == 0 && port->available_types[curIdx].first == RETRO_DEVICE_NONE));

		LOG_DEBUG("needDefault %u...", needDefault ? 1 : 0);

		if (needDefault) {
			int chosen = -1, firstNonNone = -1;
			for (std::size_t k = 0; k < port->available_types.size(); ++k) {
				unsigned tid = port->available_types[k].first;
				if (tid == RETRO_DEVICE_JOYPAD) { chosen = (int)k; break; }
				if (firstNonNone < 0 && tid != RETRO_DEVICE_NONE) 
					firstNonNone = (int)k;
			}
			if (chosen < 0) chosen = (firstNonNone >= 0) ? firstNonNone : 0;
			LOG_DEBUG("chosen %d...", chosen);
			inputs.joyTypeIdx[jPos] = chosen;
		}
		port->current_device_id = port->available_types[inputs.joyTypeIdx[jPos]].first;
		LOG_DEBUG("port->current_device_id %d...", port->current_device_id);
	}
	return 1; 
}

/**
*
*/
void Joystick::close_joysticks() {
	for (int i = 0; i < MAX_PLAYERS; i++) {
		if (g_joysticks[i]) {
			SDL_JoystickClose(g_joysticks[i]);
		}
		g_joysticks[i] = NULL;
	}
}

/* Mantiene la posicion de cada raton FISICO y reparte los ratones entre los
 * puertos que usan raton o pistola.
 *
 * Por que no basta con SDL: SDL 1.2 tiene un unico cursor. En Xbox el plugin
 * hidmouse publica los deltas de cada raton por separado, pero lo que le pasa a
 * SDL es la SUMA de todos -- que es justo lo que se quiere en el menu, donde
 * cualquier raton debe mover el puntero. Para el juego no sirve: con dos
 * pistolas, moverse el jugador 2 le movería la mira al 1.
 *
 * Mientras haya un solo raton no se hace nada especial (el slot 0 ES el raton de
 * SDL, copiado tal cual), asi que el comportamiento de siempre no cambia. Solo al
 * conectar un segundo raton se pasa a integrar cada posicion a mano.
 *
 * spanW/spanH son las dimensiones de la superficie contra la que SDL acota su
 * raton: hay que acotar contra la MISMA o la mira y el punto de disparo dejarian
 * de coincidir (ver GameMenu::getMouseSurface). */
void Joystick::updateMice(int spanW, int spanH){
	t_joy_state &in = inputs;
	int n = 0;

#ifdef _XBOX
	int slots[t_joy_state::MAX_MICE];
	const int slotCount = XBOX_HIDMouse_DeviceCount();
	/* Los slots del plugin NO son contiguos (se asignan por primer hueco libre y
	 * un replug los reordena), asi que se compactan aqui. */
	for (int s = 0; s < slotCount && n < t_joy_state::MAX_MICE; s++){
		if (XBOX_HIDMouse_DeviceConnected(s)) slots[n++] = s;
	}
#else
	(void)spanW; (void)spanH;
#endif

	if (n < 2){
		/* Cero o un raton: el slot 0 es el raton de SDL. Camino de siempre, y el
		 * unico que se recorre en Windows o sin el plugin cargado. */
		in.miceCount = 1;
		in.mice_x[0] = in.mouse_x;
		in.mice_y[0] = in.mouse_y;
		in.mice_rel_x[0] = in.mouse_rel_x;
		in.mice_rel_y[0] = in.mouse_rel_y;
		in.mice_buttons[0][0] = in.mouse_buttons[0];
		in.mice_buttons[0][1] = in.mouse_buttons[1];
		in.mice_buttons[0][2] = in.mouse_buttons[2];
		for (int p = 0; p < MAX_PLAYERS; p++) in.mouseOfPort[p] = 0;
		return;
	}

#ifdef _XBOX
	const int maxX = (spanW > 1) ? (spanW - 1) : 0;
	const int maxY = (spanH > 1) ? (spanH - 1) : 0;

	if (in.miceCount < 2){
		/* Acaba de aparecer el segundo raton: todos arrancan donde esta el cursor,
		 * para que ninguna mira aparezca de golpe en una esquina. */
		for (int i = 0; i < n; i++){
			in.mice_x[i] = in.mouse_x;
			in.mice_y[i] = in.mouse_y;
		}
	}

	for (int i = 0; i < n; i++){
		int dx = 0, dy = 0, dw = 0;
		unsigned int btn = 0;
		XBOX_HIDMouse_DrainDevice(slots[i], &dx, &dy, &dw, &btn);

		int x = (int)in.mice_x[i] + dx;
		int y = (int)in.mice_y[i] + dy;
		if (x < 0) x = 0; else if (x > maxX) x = maxX;
		if (y < 0) y = 0; else if (y > maxY) y = maxY;

		in.mice_x[i] = (uint16_t)x;
		in.mice_y[i] = (uint16_t)y;
		in.mice_rel_x[i] = (int16_t)dx;
		in.mice_rel_y[i] = (int16_t)dy;
		/* Convencion del boot-mouse HID: bit0=izq, bit1=der, bit2=medio. Aqui se
		 * guarda [izq, medio, der], que es el orden que deja SDL en mouse_buttons
		 * (SDL_BUTTON_LEFT/MIDDLE/RIGHT) y el que espera retro_input_state. */
		in.mice_buttons[i][0] = (btn & 0x01) != 0;
		in.mice_buttons[i][1] = (btn & 0x04) != 0;
		in.mice_buttons[i][2] = (btn & 0x02) != 0;
	}
	in.miceCount = n;

	/* Reparto por ORDEN de puerto, no puerto->indice directo: un core puede poner
	 * la pistola en el puerto 1 con el 0 en pad, y el mapeo directo la dejaria sin
	 * raton. Al que se queda sin (dos pistolas y un raton) se le pone -1: mejor
	 * ninguna mira que dos pegadas moviendose a la vez. */
	int next = 0;
	for (int p = 0; p < MAX_PLAYERS; p++){
		const int dev  = g_ports[p].current_device_id;
		const int base = dev & 0xFF;
		if (dev > 0 && (base == RETRO_DEVICE_LIGHTGUN || base == RETRO_DEVICE_MOUSE)){
			in.mouseOfPort[p] = (next < n) ? next : -1;
			next++;
		} else {
			in.mouseOfPort[p] = -1;
		}
	}
#endif
}

/**
*
*/
bool Joystick::pollKeys(int gameStatus){
    SDL_Event event;
	t_key_input* keyInput = inputs.keyboard_state;

	inputs.mouse_rel_x = 0;
	inputs.mouse_rel_y = 0;

	/* Habilitador de hotkeys oculto: solo en el juego y para el jugador 0. En
	 * los menus se olvida, para no arrastrar un toque pendiente al volver. */
	const Uint32 ahora = SDL_GetTicks();
	const bool enJuego = gameStatus == EMU_STARTED;
	if (!enJuego && (hkPulsadoDesde[0] != 0 || hotkeyEnablerToCore[0]))
		resetHotkeyEnabler();

	#ifdef _XBOX
    // Optimización: Solo iterar si hay algún frame pendiente de liberar
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (startHoldFrames[i] > 0) {
            if (--startHoldFrames[i] == 0) {
                int sdlBtn = inputs.mapperCore.getSdlBtn(i, RETRO_DEVICE_ID_JOYPAD_START);
                if ((unsigned int)sdlBtn < MAX_SDL_BUTTONS) {
                    inputs.btn_state[i][sdlBtn] = false;
                }
            }
        }
    }
    #endif

    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_QUIT:
                evento.quit = true;
                break;

            case SDL_JOYBUTTONUP:
            case SDL_JOYBUTTONDOWN: {
				const unsigned int p = (unsigned int)event.jbutton.which;
				if (p >= MAX_PLAYERS) break;
                const unsigned int btn = (unsigned int)event.jbutton.button;
                if (btn < MAX_SDL_BUTTONS) {
                    const bool isDown = (event.type == SDL_JOYBUTTONDOWN);
					inputs.btn_state[p][btn] = isDown;
                    
                    #ifdef _XBOX
                    // Solo entramos si el botón pulsado es el mapeado como START. Esto lo hacemos
					//porque en xbox 360 no hay evento keydown para el boton de start
                    if (isDown && btn == (unsigned int)inputs.mapperCore.getSdlBtn(p, RETRO_DEVICE_ID_JOYPAD_START)) {
                        startHoldFrames[p] = NUM_HOLD_FRAMES;
                    }
                    #endif

					//Habilitador de hotkeys oculto (ver hotkeyEnablerToCore en joystick.h)
					if (enJuego && p == 0 && (int)btn == inputs.mapperHotkeys.getSdlBtn(0, HK_MODIFIER)) {
						if (isDown) {
							hkPulsadoDesde[0] = ahora | 1;   //nunca 0, que es "suelto"
							hkUsada[0] = false;
							hkMantenido[0] = false;
						} else {
							//Toque sin hotkey y sin haber llegado a mantenido: el core lo
							//ve pulsado HK_PULSO_MS a partir de ahora
							if (hkPulsadoDesde[0] != 0 && !hkUsada[0] && !hkMantenido[0]) {
								hkEnviarHasta[0] = ahora + HK_PULSO_MS;
								LOG_DEBUG("Habilitador de hotkeys soltado sin hotkey: se envia al core");
							}
							hkPulsadoDesde[0] = 0;
							hkMantenido[0] = false;
						}
					}
                }
                break;
            }

            case SDL_JOYHATMOTION: {
	            const unsigned int p = (unsigned int)event.jhat.which;
				if (p >= MAX_PLAYERS) break;
                const Uint8 val = event.jhat.value;
                // Branchless: convertimos los bits del hat directamente a bool
                bool* hState = inputs.hats_state[p];
                hState[SDL_HAT_UP]    = (val & SDL_HAT_UP) != 0;
                hState[SDL_HAT_DOWN]  = (val & SDL_HAT_DOWN) != 0;
                hState[SDL_HAT_LEFT]  = (val & SDL_HAT_LEFT) != 0;
                hState[SDL_HAT_RIGHT] = (val & SDL_HAT_RIGHT) != 0;
                break;
            }

            case SDL_JOYAXISMOTION: {
				/* Primero el eje a la numeracion de la plataforma (perfil del mando) */
				remapAxisEvent(event);
				// Usamos unsigned para evitar chequeos de < 0 y optimizar comparaciones
				const unsigned int p = (unsigned int)event.jaxis.which;
				if (p >= MAX_PLAYERS) break;

                const unsigned int axis = (unsigned int)event.jaxis.axis;
                /* Una sola cota: MAX_ANALOG_AXIS acota a la vez g_analog_state[p][axis]
                 * y axis_state[p][axis*2+signo], porque axis_state mide justo el doble
                 * (MAX_SDL_AXIS_DIRS). Antes hacia falta ademas "axis >= MAX_AXIS/2"
                 * porque axis_state median 31, un numero impar sin relacion con los ejes. */
                if (axis >= MAX_ANALOG_AXIS) break;
				bool combinedAxis = false;
				#ifndef _XBOX
				//En xbox los gatillos L2 y R2 no son ejes. Se comportan como botones, al menos en la 
				//libreria de xbox 360 de Lantus, por lo que no hace falta hacer esto para forzar a 
				//que los gatillos se comporten como botones siempre
				combinedAxis = (axis == XBOX_COMBINED_TRIGGER_AXIS); 
				#endif

				/* En los menus manda frontAxisAsPad (navegar con el stick). Dentro del
				 * juego ya no hay interruptor global: cada direccion con nombre lleva
				 * su propio destino en mapperCore.analogDst, y se resuelve mas abajo.
				 * El eje 2 de Windows (gatillos combinados) no es de ningun stick con
				 * nombre, asi que sigue digitalizandose por la via de siempre.
				 *
				 * Ese eje se digitaliza TAMBIEN en los menus, y no solo dentro del juego:
				 * los gatillos son acciones del frontend (JOY_AXIS_L2/R2 en
				 * FRONTEND_BTN_VAL) y sin esto no llegaban a axis_state con "Analog pad"
				 * apagado, que es el caso normal. En la 360 combinedAxis es siempre false
				 * (alli los gatillos son botones), asi que no cambia nada. */
				/* Un eje atado a L2/R2 del core tambien se digitaliza en el juego: son
				 * los gatillos analogicos asignados a un eje en el menu del mando
				 * (updateAxis), y getCoreAxis los lee de axis_state. Solo L2/R2: los
				 * 'axis=' que traen los .joy antiguos para las direcciones del stick
				 * (el viejo stick como cruceta) siguen sin hacer nada. */
				const int axDstNeg = inputs.mapperCore.sdlToAxis[p][axis << 1];
				const int axDstPos = inputs.mapperCore.sdlToAxis[p][(axis << 1) | 1];
				const bool gatilloCore = axDstNeg == RETRO_DEVICE_ID_JOYPAD_L2 || axDstNeg == RETRO_DEVICE_ID_JOYPAD_R2
				                      || axDstPos == RETRO_DEVICE_ID_JOYPAD_L2 || axDstPos == RETRO_DEVICE_ID_JOYPAD_R2;
				/* Mando con la cruceta en los ejes 0 y 1 (dpadIsAxis): en los menus esos
				 * dos ejes son la cruceta aunque "Analog pad" este apagado, o no habria
				 * forma de moverse por ellos. */
				const bool crucetaEnMenu = dpadIsAxis[p] && axis < 2;
				const bool isPadInput = combinedAxis || gatilloCore
					|| (gameStatus != EMU_STARTED && (inputs.frontAxisAsPad || crucetaEnMenu));

                {
					int32_t raw = event.jaxis.value;
                    // [XBOX360] Clamp SIMETRICO a +-32767 (estandar libretro/RetroArch). El unico
                    // valor problematico es INT16_MIN (-32768): al golpear el stick a fondo
                    // (izquierda rapida) SDL entrega -32768, y los cores que NIEGAN el eje
                    // para mapeos invertidos (dosbox-pure, meta=-1) calculan -(-32768), que
                    // NO cabe en int16 -> se queda -32768 y el input "se desactiva" en esa
                    // direccion. El positivo ya llega como maximo a +32767. Rango completo
                    // simetrico (lo que espera pcsxr-360; su "andar vs correr" era del core).
					if (raw < -32767) raw = -32767;

                    // El valor crudo se guarda SIEMPRE. Antes esto era el 'else' de
                    // isPadInput, asi que con "Analog pad" activado g_analog_state dejaba de
                    // actualizarse y se quedaba CONGELADO en el ultimo valor: mover el stick a
                    // fondo y activarlo dejaba al core viendo deflexion maxima para siempre.
                    // Ademas, teniendolo siempre al dia, el remapeo analogico puede
                    // convivir con las direcciones convertidas en boton o cruceta.
                    inputs.g_analog_state[p][axis] = (int16_t)raw;

                    /* Umbral de ESTE mando (menu de asignacion -> clave dz= del
                     * .joy). Se lee una vez por evento: getDeadzone acota el
                     * indice y no queremos repetirlo en cada direccion. */
                    const int deadzone = inputs.mapperCore.getDeadzone(p);

                    if (isPadInput) {
                        // Pre-calculamos los índices para evitar multiplicar por 2 varias veces
                        const int idxNeg = axis << 1;      // axis * 2
                        const int idxPos = idxNeg | 1;     // axis * 2 + 1
                        const Sint16 val = event.jaxis.value;
                        bool* axisState = inputs.axis_state[p];
                        const bool wasPos = axisState[idxPos];
                        const bool wasNeg = axisState[idxNeg];

                        // Usamos una lógica más plana para el compilador
                        axisState[idxPos] = (val >  deadzone);
                        axisState[idxNeg] = (val < -deadzone);

                        /* Solo en las TRANSICIONES, para no inundar el log. */
                        if (axisState[idxPos] != wasPos || axisState[idxNeg] != wasNeg) {
                            LOG_DEBUG("axis_state: mando %u eje %u valor %d -> virtual %d=%d, %d=%d",
                                p, axis, (int)val, idxNeg, axisState[idxNeg] ? 1 : 0,
                                idxPos, axisState[idxPos] ? 1 : 0);
                        }
                    }

                    /* Destino de cada una de las dos direcciones de este eje. Si es un
                     * boton o una posicion de cruceta, se enciende su bit simulado y a
                     * partir de ahi getCoreBtn/getCoreHat no lo distinguen de una
                     * pulsacion real. Si es otra direccion de eje no hay nada que hacer
                     * aqui: lo resuelve la lectura (getAnalogTowards). */
                    for (int sign = 0; sign < 2; sign++) {
                        const int virt = (int)(axis << 1) | sign;
                        const int slot = t_joy_mapper::analogSlotOfVirtual(virt);
                        int dst;
                        bool active;
                        if (slot < 0) continue;   /* eje que no es de un stick con nombre */

                        dst = inputs.mapperCore.getAnalogDst(p, slot);
                        if (dst < 0) continue;

                        active = sign ? (raw > deadzone) : (raw < -deadzone);

                        if (dst >= ANALOG_DST_HAT_BASE) {
                            const int h = dst - ANALOG_DST_HAT_BASE;
                            if (h >= 0 && h < MAX_SDL_HAT_VALUES && inputs.axisSimHat[p][h] != active) {
                                inputs.axisSimHat[p][h] = active;
                                LOG_DEBUG("analogDst: mando %u virtual %d -> hat %d = %d", p, virt, h, active ? 1 : 0);
                            }
                        } else if (dst >= ANALOG_DST_BTN_BASE) {
                            const int b = dst - ANALOG_DST_BTN_BASE;
                            if (b >= 0 && b < MAX_SDL_BUTTONS && inputs.axisSimBtn[p][b] != active) {
                                inputs.axisSimBtn[p][b] = active;
                                LOG_DEBUG("analogDst: mando %u virtual %d -> boton %d = %d", p, virt, b, active ? 1 : 0);
                            }
                        }
                    }
                }
                break;
            }

			case SDL_MOUSEMOTION: {
			// Coordenadas absolutas
				inputs.mouse_x = event.motion.x;
				inputs.mouse_y = event.motion.y;
				// Movimiento relativo (útil para shooters o juegos que capturan el cursor)
				inputs.mouse_rel_x += event.motion.xrel;
				inputs.mouse_rel_y += event.motion.yrel;
				break;
			}

			case SDL_MOUSEBUTTONDOWN:
			case SDL_MOUSEBUTTONUP: {
				bool isDown = (event.type == SDL_MOUSEBUTTONDOWN);
				switch (event.button.button) {
				case SDL_BUTTON_LEFT:   inputs.mouse_buttons[0] = isDown; break;
				case SDL_BUTTON_MIDDLE: inputs.mouse_buttons[1] = isDown; break;
				case SDL_BUTTON_RIGHT:  inputs.mouse_buttons[2] = isDown; break;
				}
				break;
			} 

			/*case SDL_MOUSEWHEEL: {
				// event.wheel.y es positivo para arriba, negativo para abajo
				inputs.mouse_wheel = event.wheel.y; 
				break;
			}*/

			case SDL_KEYDOWN: {
				// MapSDLKeyToLibRetro hace bounds-check; sym >= SDLK_LAST → RETROK_UNKNOWN.
				uint16_t retro_key = MapSDLKeyToLibRetro(event.key.keysym.sym);
				uint16_t retro_mod = MapSDLModToLibRetro(event.key.keysym.mod);
				// `character` para el callback: SDL ya traduce Shift/CapsLock al
				// campo `unicode` cuando SDL_EnableUNICODE(1) funciona. En ports
				// donde no funciona (Xbox 360 SDL) llega 0 — usamos fallback
				// manual para letras y dígitos US-QWERTY.
				uint32_t character = event.key.keysym.unicode;
				if (character == 0) {
					character = SDLKeyToASCIIFallback(event.key.keysym.sym,
					                                   event.key.keysym.mod);
				}

				if (core_key_callback) {
					// Despachar SIEMPRE al callback del core, incluso si la tecla no
					// está en nuestra tabla — algunos cores hacen su propio mapeo.
					salvia_dispatch_keyboard_event(true, retro_key, character, retro_mod);
				} else if (retro_key < t_joy_state::MAX_RETRO_KEYS && retro_key != RETROK_UNKNOWN) {
					keyInput[retro_key].keyjoydown = true;
					keyInput[retro_key].key        = retro_key;
					keyInput[retro_key].keyMod     = retro_mod;
					keyInput[retro_key].unicode    = character;

					if (keyInput[RETROK_F4].keyjoydown && keyInput[RETROK_F4].keyMod & RETROKMOD_ALT){
						evento.quit = true;
					}
				}
				break;
			}

			case SDL_KEYUP: {
				uint16_t retro_key = MapSDLKeyToLibRetro(event.key.keysym.sym);
				uint16_t retro_mod = MapSDLModToLibRetro(event.key.keysym.mod);
				uint32_t character = event.key.keysym.unicode;
				if (character == 0) {
					character = SDLKeyToASCIIFallback(event.key.keysym.sym,
					                                   event.key.keysym.mod);
				}
				if (core_key_callback) {
					salvia_dispatch_keyboard_event(false, retro_key, character, retro_mod);
				} else if (retro_key < t_joy_state::MAX_RETRO_KEYS && retro_key != RETROK_UNKNOWN) {
					inputs.keyboard_state[retro_key].keyjoydown = false;
				}

				inputs.last_key_processed.key = retro_key;
				inputs.last_key_processed.keyMod = retro_mod;
				inputs.last_key_processed.unicode = character;
				inputs.last_key_processed.keyjoydown = false;

				break;
			}
        }
    }

	/* Lo que vera el core del habilitador de hotkeys en este frame */
	if (enJuego) {
		if (hkPulsadoDesde[0] != 0) {
			//Pulsado: pasa al core solo si se mantiene sin hotkey HK_MANTENIDO_MS
			if (!hkUsada[0] && (int32_t)(ahora - hkPulsadoDesde[0]) >= (int32_t)HK_MANTENIDO_MS)
				hkMantenido[0] = true;
			hotkeyEnablerToCore[0] = hkMantenido[0] && !hkUsada[0];
		} else {
			//Suelto: toque sintetico pendiente (resta con signo, a prueba de vuelta)
			hotkeyEnablerToCore[0] = (int32_t)(hkEnviarHasta[0] - ahora) > 0;
		}
	}

    return true;
}


/**
*
*/
HOTKEYS_LIST Joystick::findHotkey(){
	HOTKEYS_LIST hk = hotkeys->procesarHotkeys(&inputs);
	/* Las hotkeys MANTENIDAS (rewind) no pasan por procesarHotkeys, porque su
	 * boton no debe consumirse, pero cuentan igual como "hotkey usada": asi el
	 * habilitador no se filtra al core tras HK_MANTENIDO_MS mientras el combo
	 * sigue pulsado. */
	if (hk == HK_MAX && hkPulsadoDesde[0] != 0
	    && hotkeys->isHotkeyHeld(&inputs, HK_REWIND))
		hkUsada[0] = true;
	//Hotkey disparada con el habilitador pulsado: el core no debe verlo
	if (hk != HK_MAX && hkPulsadoDesde[0] != 0)
		hkUsada[0] = true;
	return hk;
}

/**
* Mostramos un cursor vacio para poder ocultar el cursor y evitar el problema de
* llamar a SDL_ShowCursor(SDL_DISABLE); para ocultarlo. Resultaba que se movia el cursor
* a una posicion no deseada
*/
void Joystick::setCursor(int cursor){
    SDL_SetCursor(gestorCursor->getCursor(cursor));
    actualCursor = cursor;
}

void Joystick::setInfoButtons(){
	//Dando valor a la ayuda de los botones que se muestra en el menu
	const int num_port_buttons = sizeof(FRONTEND_BTN_VAL) / sizeof(FRONTEND_BTN_VAL[0]);
	//Son las posiciones de los botones que nos interesan en FRONTEND_BTN_VAL y FRONTEND_BTN_TXT
	const t_frontend_info_btn buttonsToShowInfo[] = {{4, false}, {5, false}, {7, true}, 
										{8, false}, {9, false}, {6, false}, {10, false}};
	const int num_port_buttons_info = sizeof(buttonsToShowInfo) / sizeof(buttonsToShowInfo[0]);

	infoButtons.clear();	
	for (int i=0; i < num_port_buttons_info; i++){
		t_info_btn btn;
		btn.description = FRONTEND_BTN_TXT[buttonsToShowInfo[i].front_btn];
		const int sdlIdBtn = inputs.mapperFrontend.getSdlBtn(0, FRONTEND_BTN_VAL[buttonsToShowInfo[i].front_btn]);

		if (sdlIdBtn < 0)
			continue;

		/* Nombre del boton en el mando del puerto 0 (io/joyprofiles.h). Va dentro
		 * de un circulo, asi que como mucho 6 caracteres. */
		const std::string &joyName = inputs.physicalNames[0];
		btn.text = JoyProfiles::buttonText(joyName, sdlIdBtn, 6);
		btn.mergeNext = buttonsToShowInfo[i].mergeNext;

		/* Doble circulo si el boton FISICO es un stick pulsado. Antes se miraba si
		 * el texto era "L3" o "R3", y con las etiquetas del perfil ya no tiene por
		 * que serlo. */
		if (sdlIdBtn == JoyProfiles::sdlBtnOfLogical(joyName, JOY_BUTTON_L3)
			|| sdlIdBtn == JoyProfiles::sdlBtnOfLogical(joyName, JOY_BUTTON_R3))
			btn.shape = BS_DOUBLE_CIRCLE;
		else
			btn.shape = BS_CIRCLE;

		if (buttonsToShowInfo[i].front_btn > 0 && buttonsToShowInfo[i].front_btn < num_port_buttons){
			btn.joyBtn = FRONTEND_BTN_VAL[buttonsToShowInfo[i].front_btn];
		} else {
			btn.joyBtn = -1;
		}

		infoButtons.push_back(btn);
		LOG_DEBUG("Added  key info: %s -> %s", btn.description.c_str(), btn.text.c_str());
	}
	infoButtonsDirty = true;
}

void Joystick::clearRetroJoyIni(){
	dirutil dir;
	//Main default configuration configuration
	const std::string rutaIni = Constant::getAppDir() + Constant::getFileSep() + RETROPAD_INI;
	//Core configuration file	
	const std::string coreDefaultsPath = Constant::getAppDir() + std::string(Constant::tempFileSep) + "config"
		+ std::string(Constant::tempFileSep) + PREFIX_DEFAULTS + CfgLoader::configMain[cfg::libretro_core].valueStr + CFG_JOY_EXT;
	//Game configuration file
	const std::string gameCfgJoyPath = dir.getFolder(romPaths.rompath) + Constant::getFileSep() + dir.getFileNameNoExt(romPaths.rompath) + CFG_JOY_EXT;
	
	if (!romPaths.rompath.empty() && dir.fileExists(gameCfgJoyPath.c_str()))
		dir.borrarArchivo(gameCfgJoyPath);

	if (dir.fileExists(coreDefaultsPath.c_str()))
		dir.borrarArchivo(coreDefaultsPath);

	loadButtonsRetro(rutaIni);
}

void Joystick::loadRetroJoyIni(){
	const std::string coreName = CfgLoader::configMain[cfg::libretro_core].valueStr;
	dirutil dir;
	std::string rutaGameJoyCfg = dir.getFolder(romPaths.rompath) + Constant::getFileSep() + dir.getFileNameNoExt(romPaths.rompath) + CFG_JOY_EXT;

	std::string coreDefaultsPath = Constant::getAppDir() + std::string(Constant::tempFileSep) + "config"
		+ std::string(Constant::tempFileSep) + PREFIX_DEFAULTS + coreName + CFG_JOY_EXT;

	if (!rutaGameJoyCfg.empty() && dirutil::fileExists(rutaGameJoyCfg.c_str())){
		//Primero comprobamos si existe el fichero de configuracion del joystick en la ruta del juego
		loadButtonsRetro(rutaGameJoyCfg);
	} else if (dirutil::fileExists(coreDefaultsPath.c_str())){
		//Comprobamos si existe en la ruta de configuracion del core
		loadButtonsRetro(coreDefaultsPath);
	} else {
		//Finalmente y en ultima instancia, comprobamos si existe en la ruta del .ini y lo cargamos
		std::string rutaIni = Constant::getAppDir() + Constant::getFileSep() + RETROPAD_INI;
		loadButtonsRetro(rutaIni);
	}
}

void Joystick::limpiar_descriptores(void) {
    if (descs) {
        for (size_t i = 0; i < descs_count; i++) {
            free(descs[i].nombre); // Liberamos cada strdup
        }
        free(descs);
        descs = NULL;
        descs_count = 0;
    }
}

std::string Joystick::find_descriptor(int port, int device, int index, int id) {
	if (descs) {
        for (size_t i = 0; i < descs_count; i++) {
            if (descs[i].port == port && descs[i].device == device && descs[i].index == index && descs[i].id == id){
				return descs[i].nombre;
			}
        }
	}
	return "";
}
