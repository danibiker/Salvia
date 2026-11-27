#pragma once

#include <const/constant.h>
#include <beans/structures.h>

typedef enum{ 
	HK_MODIFIER = 0,
    HK_SAVESTATE, 
	HK_LOADSTATE, 
	HK_RATIO, 
	HK_SHADER,
	HK_SLOT_UP,
    HK_SLOT_DOWN,
	HK_EXIT_GAME,
	HK_VIEW_MENU,
	HK_ONSCREEN_KEYB,
	HK_FAST_FORWARD,
	HK_REWIND,
	//HK_DISC_NEXT,
	//HK_DISC_PREV,
	//HK_DISC_EJECT,
	HK_MAX 
} HOTKEYS_LIST;

const static int MAX_COMBINATIONS = 3;

struct HotkeyConfig {
    HOTKEYS_LIST action;
    int triggerButton; // ID del botón de SDL (ej: A, B, X, Y)
};


class Hotkeys{
	public:
		Hotkeys(t_joy_state *inputs);
		~Hotkeys();
		HOTKEYS_LIST procesarHotkeys(t_joy_state *inputs);
		HOTKEYS_LIST isHotkeyPressed(t_joy_state *inputs, HOTKEYS_LIST i);
		/* Igual que isHotkeyPressed pero sin el log: para consultar cada frame
		 * una hotkey MANTENIDA (rewind), que si no llenaria el log. */
		bool isHotkeyHeld(t_joy_state *inputs, HOTKEYS_LIST i);
		void setDefaults(t_joy_state *inputs, int p, const int *sdlOfLogical);
	private:
};