#pragma once

#include <string>
#include <vector>
#include <map>

/* ==========================================================================
 * PERFILES DE MANDOS (base de datos de autoconfiguracion de RetroArch)
 *
 * La carpeta dinput/ del repositorio libretro/retroarch-joypad-autoconfig,
 * copiada tal cual en assets\joypads (licencia MIT, ver COPYING alli).  Un .cfg
 * por mando, que se busca por el nombre que da SDL (clave input_device).
 *
 * Sirve para dos cosas:
 *   - El nombre de cada boton fisico (input_*_btn_label), para el menu de
 *     asignacion y la barra de ayuda.  Un mando de Logitech no tiene letras
 *     sino numeros, y la tabla fija del mando de Xbox ponia "Select" en el
 *     gatillo izquierdo.
 *   - La asignacion por defecto de un mando que no tenga perfil guardado
 *     (input_*_btn), en vez de suponer la disposicion del mando de Xbox.
 *
 * Los botones del perfil van en terminos de RetroPad, que es POSICIONAL: b es
 * el de abajo, a el de la derecha, y el de la izquierda y x el de arriba.  Los
 * botones logicos de Salvia (JOY_BUTTON_A...) van por la letra del mando de
 * Xbox: A abajo, B derecha, X izquierda, Y arriba.  Por eso A sale de
 * input_b_btn, B de input_a_btn, X de input_y_btn e Y de input_x_btn: asi
 * cualquier mando se comporta como el de Xbox, boton a boton por su posicion.
 * Con el perfil del propio mando de Xbox sale exactamente la tabla de siempre.
 *
 * Solo se usan botones y cruceta.  Los numeros de eje no: el perfil es de
 * DirectInput (X, Y, Z, Rx, Ry, Rz) y SDL 1.2 en Windows lee los mandos con
 * WinMM (X, Y, Z, R, U, V), que no los numera igual a partir del tercero.  Los
 * dos primeros (X e Y del stick izquierdo) si coinciden, y solo esos se usan,
 * para un mando que entregue la cruceta como ejes.
 *
 * En la 360 no hay base de datos: todos los mandos van por XInput con la
 * numeracion fija del SDL de la consola, find() devuelve siempre NULL y todo
 * sigue saliendo de las tablas de siempre (sdlBtnOf, SDL_BTN_TO_XBOX).
 * ========================================================================== */

/* Botones logicos con perfil: JOY_BUTTON_A..JOY_BUTTON_R3 (0..9) y despues L2 y
 * R2, el mismo orden que configurablePortButtons y configurableFrontButtons. */
#define JOYPROF_LOGICAL     12
#define JOYPROF_LOGICAL_L2  10
#define JOYPROF_LOGICAL_R2  11

struct t_joy_profile {
	std::string device;                 /* input_device */
	std::string file;                   /* .cfg del que sale, para el log */
	std::string vendorId;               /* input_vendor_id, para desempatar */
	int  btnOfLogical[JOYPROF_LOGICAL]; /* indice SDL de cada boton logico, o -1 */
	std::map<int, std::string> label;   /* indice SDL -> nombre del boton */
	/* Cruceta: true si va por el hat (h0up, h0down...).  Si no, dpadAxis es la
	 * direccion virtual (eje*2 + signo) de arriba, abajo, izquierda y derecha,
	 * o -1 si el perfil no la trae. */
	bool dpadHat;
	int  dpadAxis[4];
	/* Para que sirve cada uno de los tres primeros ejes (JOYPROF_AX_*), los unicos
	 * que DirectInput y WinMM numeran igual.  En muchos mandos el eje 2 (Z) es la
	 * X del stick derecho, y no los gatillos combinados del mando de Xbox. */
	int  axisRole[3];
	t_joy_profile();
};

/* Uso de un eje segun el perfil */
enum { JOYPROF_AX_NONE = -1, JOYPROF_AX_LX, JOYPROF_AX_LY, JOYPROF_AX_RX, JOYPROF_AX_RY, JOYPROF_AX_TRIG };

class JoyProfiles {
public:
	/* Perfil del mando con ese nombre (el de SDL), o NULL si no hay.  La primera
	 * llamada indexa la carpeta; cada perfil se lee una sola vez. */
	static const t_joy_profile* find(const std::string& joyName);

	/* Indice SDL del boton logico 'logical' en ese mando: el del perfil si lo hay
	 * (-1 si el mando no tiene ese boton), y si no, el de siempre (sdlBtnOf),
	 * salvo L2/R2 en Windows, que sin perfil son el eje de los gatillos (-1). */
	static int sdlBtnOfLogical(const std::string& joyName, int logical);

	/* true si el perfil dice que L2 o R2 son botones.  Entonces el eje 2 de
	 * Windows no son los gatillos combinados del mando de Xbox, sino otra cosa
	 * (en muchos mandos, la X del stick derecho). */
	static bool triggersAreButtons(const std::string& joyName);

	/* Texto del boton SDL 'sdlBtn' de ese mando, de 'maxLen' caracteres como
	 * mucho (0 = sin limite): la etiqueta del perfil; sin perfil, la tabla del
	 * mando de Xbox (SDL_BTN_TO_XBOX) si el mando es XInput (su nombre lleva
	 * "Xbox" o "XINPUT"); si no, el numero. */
	static std::string buttonText(const std::string& joyName, int sdlBtn, std::size_t maxLen);

	/* Numeracion de ejes del mando -> numeracion de la plataforma.
	 *
	 * Todo Salvia da por hecho la disposicion de ejes del mando de Xbox: en
	 * Windows, 0/1 el stick izquierdo, 2 los gatillos, 3 la Y y 4 la X del stick
	 * derecho (analogSlotAxis, XBOX_COMBINED_TRIGGER_AXIS, SDL_JOY_TO_XBOX).  Un
	 * mando con el stick derecho en Z y Rz, como el Logitech RumblePad 2, lo
	 * entrega en los ejes 2 y 3: la X llegaba como si fueran los gatillos y no
	 * alimentaba al core.  Con el perfil se sabe que es cada eje y se traduce el
	 * evento al numero que espera el resto del codigo.
	 *
	 * Rellena canonOfPhys[0..nAxes-1] (eje SDL del mando -> eje de la
	 * plataforma), sin repetir destinos.  Devuelve false si no hay nada que
	 * traducir (sin perfil, o la disposicion ya es la de la plataforma). */
	static bool axisMap(const std::string& joyName, int nAxes, int* canonOfPhys, int maxAxes);

private:
	static void buildIndex();
	static bool parse(const std::string& path, t_joy_profile& out);
	static std::string normalize(const std::string& name);
	static std::string shorten(const std::string& label, std::size_t maxLen);

	static bool indexBuilt;
	/* nombre normalizado -> ficheros con ese input_device */
	static std::map<std::string, std::vector<std::string> > index;
	/* nombre normalizado -> perfil; con device vacio = buscado y no encontrado */
	static std::map<std::string, t_joy_profile> cache;
};
