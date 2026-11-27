#include "hotkeys.h"
#include <const/constant.h>
#include <io/joyprofiles.h>
#include <iostream>

/* Los defaults se declaran por boton LOGICO (JOY_BUTTON_*) y se traducen al
 * indice que entrega SDL con sdlBtnOf() (beans/structures.h, que ya llega por
 * hotkeys.h).
 *
 * Antes se pasaba el JOY_BUTTON_* directamente como indice SDL, que solo es
 * correcto en Windows: en la 360, SELECT es el 9 y no el 6, y START el 8 y no
 * el 7, asi que el MODIFICADOR caia en L3 y la salida del juego en R3. */
Hotkeys::Hotkeys(t_joy_state *inputs){
    for (int p=0; p < MAX_PLAYERS; p++){
		setDefaults(inputs, p, NULL);
    }
}

/* Ata un gatillo (L2/R2) a un hotkey con lo que entrega el mando en esta
 * plataforma.
 *
 * sdlBtn es el indice SDL del gatillo si el mando lo da como BOTON (la 360
 * siempre: 10/11; en Windows solo si el perfil del mando lo declara boton), o
 * -1 si no. En ese caso se usa sdlAxisDir: en Windows los gatillos son las dos
 * mitades del eje combinado 2, positiva = LT (5) y negativa = RT (4).
 *
 * Se limpia la tabla contraria antes de asignar: assignValue() solo limpia la
 * suya, y si quedara la atadura vieja el hotkey responderia a las dos. */
static void setTriggerHotkey(t_joy_state *inputs, int p, int sdlBtn,
                             int sdlAxisDir, HOTKEYS_LIST hk){
	if (sdlBtn > -1){
		inputs->mapperHotkeys.setAxisFromSdl(p, -1, hk);
		inputs->mapperHotkeys.setBtnFromSdl(p, sdlBtn, hk);
	}else{
		inputs->mapperHotkeys.setBtnFromSdl(p, -1, hk);
		inputs->mapperHotkeys.setAxisFromSdl(p, sdlAxisDir, hk);
	}
}

/* Hotkeys por defecto del jugador 'p'. sdlOfLogical da el indice SDL de cada
 * boton logico en el mando de ese puerto, o -1 si no lo tiene; con NULL se usa
 * sdlBtnOf, la tabla de la plataforma. Su orden es el de JoyProfiles:
 * JOY_BUTTON_A..R3 (0..9) y despues L2 y R2 (JOYPROF_LOGICAL_L2/R2, 10 y 11).
 * Joystick la llama al abrir cada mando con los botones de su perfil
 * (io/joyprofiles.h): en un mando que no es de Xbox, SELECT no es el boton 6. */
void Hotkeys::setDefaults(t_joy_state *inputs, int p, const int *sdlOfLogical){
	#ifdef _XBOX
	/* Los .cfg de assets/joypads son de ESCRITORIO: declaran SELECT=6 y los
	 * gatillos como ejes (+2/-2), que no son los indices de la SDL de la
	 * consola (SELECT=9, gatillos botones 10/11). En la 360 manda la tabla de
	 * la plataforma, igual que en loadButtonsRetro. */
	sdlOfLogical = NULL;
	#endif
	#define HK_SDL(b) (sdlOfLogical != NULL ? sdlOfLogical[b] : sdlBtnOf(b))
	/* HK_SDL recibe el indice LOGICO de JoyProfiles, no el enum
	 * joystickButtons*/
	inputs->mapperHotkeys.setBtnFromSdl(p, HK_SDL(JOY_BUTTON_SELECT), HK_MODIFIER);
	inputs->mapperHotkeys.setBtnFromSdl(p, HK_SDL(JOY_BUTTON_A), HK_RATIO);
	inputs->mapperHotkeys.setBtnFromSdl(p, HK_SDL(JOY_BUTTON_B), HK_SHADER);
	inputs->mapperHotkeys.setBtnFromSdl(p, HK_SDL(JOY_BUTTON_X), HK_ONSCREEN_KEYB);
	inputs->mapperHotkeys.setBtnFromSdl(p, HK_SDL(JOY_BUTTON_Y), HK_VIEW_MENU);
	inputs->mapperHotkeys.setBtnFromSdl(p, HK_SDL(JOY_BUTTON_L), HK_SAVESTATE);
	inputs->mapperHotkeys.setBtnFromSdl(p, HK_SDL(JOY_BUTTON_R), HK_LOADSTATE);
	inputs->mapperHotkeys.setBtnFromSdl(p, HK_SDL(JOY_BUTTON_START), HK_EXIT_GAME);
	setTriggerHotkey(inputs, p, HK_SDL(JOYPROF_LOGICAL_R2), 4, HK_FAST_FORWARD);
	setTriggerHotkey(inputs, p, HK_SDL(JOYPROF_LOGICAL_L2), 5, HK_REWIND);
	#undef HK_SDL
	inputs->mapperHotkeys.setHatFromSdl(p, SDL_HAT_UP, HK_SLOT_UP);
	inputs->mapperHotkeys.setHatFromSdl(p, SDL_HAT_DOWN, HK_SLOT_DOWN);
}

Hotkeys::~Hotkeys(){
}

/*int Hotkeys::getTriggerForAction(HOTKEYS_LIST hk){
	for (int i=0; i < g_hotkeys.size(); i++){
		if (g_hotkeys[i].action == hk)
			return g_hotkeys[i].triggerButton;
	}
	return -1;
}*/

HOTKEYS_LIST Hotkeys::procesarHotkeys(t_joy_state *inputs) {
    const Uint32 now = SDL_GetTicks();
    static Uint32 lastHotKey = 0;

	int sdlBtnModif = inputs->mapperHotkeys.getSdlBtn(0, HK_MODIFIER);
    // 1. "Early Exit": Si no hay modificador o estamos en cooldown, salimos rapido.
    if (sdlBtnModif == -1 || !inputs->getSdlBtn(0, sdlBtnModif) || (now - lastHotKey < 300)) {
        return HK_MAX;
    }

    // 2. Buscamos el Hotkey
    for (size_t i = 1; i < HK_MAX; i++) {
        /* HK_REWIND es una hotkey MANTENIDA: se consulta cada frame desde
         * Hotkeys::isHotkeyHeld() y su boton NO debe consumirse aqui. Si se
         * consumiera, btn_state quedaria a false mientras el boton sigue
         * fisicamente pulsado (no llega otro SDL_JOYBUTTONDOWN) y la deteccion
         * solo funcionaria durante un frame. */
        if (i == HK_REWIND) continue;

        // Obtenemos indices una sola vez
        int sdlBtn = inputs->mapperHotkeys.getSdlBtn(0, i);
        int sdlHat = inputs->mapperHotkeys.getSdlHat(0, i);

        // Comprobamos Boton
        if (sdlBtn > -1 && inputs->getSdlBtn(0, sdlBtn)) {
            inputs->btn_state[0][sdlBtn] = false; // Consumir evento
            lastHotKey = now;
            return static_cast<HOTKEYS_LIST>(i);
        }

        // Comprobamos Hat
        if (sdlHat > -1 && inputs->getSdlHat(0, sdlHat)) {
            inputs->hats_state[0][sdlHat] = false; // Consumir evento (Corregido indice sdlHat)
            lastHotKey = now;
            return static_cast<HOTKEYS_LIST>(i);
        }
    }

    return HK_MAX;
}

/* Devuelve true si esta pulsada la entrada asignada al hotkey 'dst' de
 * mapperHotkeys. Se consultan las tres tablas, porque el mapper guarda indices
 * SDL de boton, de cruceta o de eje segun lo que entregue el mando: en la 360
 * los gatillos son botones (10/11) y en Windows son las mitades del eje 2. */
static bool hotkeyInputHeld(t_joy_state *inputs, HOTKEYS_LIST dst){
	/* Boton (incluye direcciones de stick convertidas en boton). */
	if (inputs->getSdlBtnAny(0, inputs->mapperHotkeys.getSdlBtn(0, dst))) return true;

	/* Cruceta (incluye direcciones de stick convertidas en cruceta). */
	if (inputs->getSdlHatAny(0, inputs->mapperHotkeys.getSdlHat(0, dst))) return true;

	/* Direccion de eje (gatillos de Windows). */
	if (inputs->getSdlAxis(0, inputs->mapperHotkeys.getSdlAxis(0, dst))) return true;

	return false;
}

bool Hotkeys::isHotkeyHeld(t_joy_state *inputs, HOTKEYS_LIST i){
	if (i == HK_MAX) return false;
	return hotkeyInputHeld(inputs, HK_MODIFIER) && hotkeyInputHeld(inputs, i);
}

HOTKEYS_LIST Hotkeys::isHotkeyPressed(t_joy_state *inputs, HOTKEYS_LIST i) {
	/* El habilitador y la tecla se obtienen de mapperHotkeys, es decir, de lo
	 * que se asigno a HK_MODIFIER y a 'i' (por defecto SELECT y L3, pero
	 * reasignables desde el menu de hotkeys). mapperCore no sirve aqui: sus
	 * ids RETRO_DEVICE_ID_JOYPAD_* describen botones del CORE, no la tecla
	 * que dispara el hotkey. */
	static HOTKEYS_LIST ultima = HK_MAX;
	if (!isHotkeyHeld(inputs, i)) {
		if (ultima == i) ultima = HK_MAX;   /* suelta: el proximo pulsado vuelve a registrar */
		return HK_MAX;
	}

	/* Una hotkey mantenida se consulta en cada frame (rewind), asi que el log
	 * va solo en el flanco de subida para no escribir una linea por frame. */
	if (i != ultima) LOG_DEBUG("Pulsada hotkey");
	ultima = i;
	return i;
}