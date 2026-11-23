#include <io/joyprofiles.h>
#include <const/constant.h>
#include <beans/structures.h>
#include <io/dirutil.h>
#include <io/fileprops.h>
#include <fstream>
#include <cstdlib>

bool JoyProfiles::indexBuilt = false;
std::map<std::string, std::vector<std::string> > JoyProfiles::index;
std::map<std::string, t_joy_profile> JoyProfiles::cache;

t_joy_profile::t_joy_profile() : dpadHat(false) {
	for (int i = 0; i < JOYPROF_LOGICAL; i++) btnOfLogical[i] = -1;
	for (int i = 0; i < 4; i++) dpadAxis[i] = -1;
	for (int i = 0; i < 3; i++) axisRole[i] = JOYPROF_AX_NONE;
}

/* Linea 'clave = "valor"' de un .cfg.  El valor se toma de la primera a la
 * ultima comilla: alguna etiqueta trae una comilla en medio. */
static bool parseCfgLine(const std::string& raw, std::string& key, std::string& value) {
	const std::string line = Constant::Trim(raw);   /* Trim quita tambien el \r */
	if (line.empty() || line[0] == '#') return false;

	const std::size_t eq = line.find('=');
	if (eq == std::string::npos) return false;

	key   = Constant::Trim(line.substr(0, eq));
	value = Constant::Trim(line.substr(eq + 1));
	const std::size_t q1 = value.find('"');
	const std::size_t q2 = value.rfind('"');
	if (q1 != std::string::npos && q2 != std::string::npos && q2 > q1) {
		value = value.substr(q1 + 1, q2 - q1 - 1);
	}
	return !key.empty();
}

/* "7" -> 7.  Cualquier otra cosa (h0up, nul, vacio) -> -1. */
static int cfgButton(const std::string& v) {
	if (v.empty()) return -1;
	for (std::size_t i = 0; i < v.size(); i++) {
		if (v[i] < '0' || v[i] > '9') return -1;
	}
	return atoi(v.c_str());
}

/* "+1" / "-1" -> direccion virtual eje*2 + (positivo ? 1 : 0), la misma
 * numeracion que axis_state y analogSlotAxis.  Otra cosa -> -1. */
static int cfgAxisVirtual(const std::string& v) {
	if (v.size() < 2 || (v[0] != '+' && v[0] != '-')) return -1;
	const int axis = cfgButton(v.substr(1));
	if (axis < 0) return -1;
	return axis * 2 + (v[0] == '+' ? 1 : 0);
}

/* Clave de busqueda: sin espacios en los extremos y en minusculas.  Algunos
 * perfiles traen espacios de mas (" NES PC Game Pad   ") y el nombre de SDL ya
 * llega recortado (init_all_joysticks lo pasa por Trim).  El cast a unsigned
 * char es porque tolower con un byte UTF-8 (negativo como char) es indefinido. */
std::string JoyProfiles::normalize(const std::string& name) {
	std::string s = Constant::Trim(name);
	for (std::size_t i = 0; i < s.size(); i++) {
		s[i] = (char)tolower((unsigned char)s[i]);
	}
	return s;
}

/* Etiquetas largas a lo que cabe en el menu y en el circulo de la barra de
 * ayuda.  "(6) Right Shoulder Button" se queda en "6", que es lo que lleva
 * impreso el boton. */
std::string JoyProfiles::shorten(const std::string& label, std::size_t maxLen) {
	static const char* abbr[][2] = {
		{"left bumper",  "LB"}, {"right bumper",  "RB"},
		{"left trigger", "LT"}, {"right trigger", "RT"},
		{"left shoulder", "L"}, {"right shoulder", "R"},
		{"left thumb",        "L3"}, {"right thumb",        "R3"},
		{"left stick click",  "L3"}, {"right stick click",  "R3"},
		{"left stick button", "L3"}, {"right stick button", "R3"},
		{"left analog button","L3"}, {"right analog button","R3"}
	};
	const std::string low = normalize(label);
	for (std::size_t i = 0; i < sizeof(abbr) / sizeof(abbr[0]); i++) {
		if (low == abbr[i][0]) return abbr[i][1];
	}

	if (label.size() > 2 && label[0] == '(') {
		const std::size_t close = label.find(')');
		if (close != std::string::npos && close > 1 && cfgButton(label.substr(1, close - 1)) >= 0) {
			return label.substr(1, close - 1);
		}
	}

	if (maxLen == 0 || label.size() <= maxLen) return label;
	/* Sin partir un caracter UTF-8 por la mitad */
	std::size_t cut = maxLen;
	while (cut > 0 && ((unsigned char)label[cut] & 0xC0) == 0x80) cut--;
	return label.substr(0, cut);
}

/* Lee solo la linea input_device de cada .cfg.  Los perfiles enteros se leen
 * despues, uno a uno, cuando se conecta un mando que los necesita. */
void JoyProfiles::buildIndex() {
	indexBuilt = true;
#ifndef _XBOX
	const std::string sep = Constant::getFileSep();
	const std::string dirPath = Constant::getAppDir() + sep + "assets" + sep + "joypads";
	dirutil dir;
	std::vector<std::unique_ptr<FileProps> > files;
	dir.listFiles(dirPath.c_str(), files, ".cfg", true, false);

	for (std::size_t i = 0; i < files.size(); i++) {
		const std::string path = dirPath + sep + files[i]->filename;
		std::ifstream f(path.c_str());
		std::string line, key, value;
		while (std::getline(f, line)) {
			if (parseCfgLine(line, key, value) && key == "input_device") {
				const std::string n = normalize(value);
				if (!n.empty()) index[n].push_back(path);
				break;
			}
		}
	}
	LOG_INFO("Perfiles de mandos: %d ficheros, %d nombres distintos en %s",
		(int)files.size(), (int)index.size(), dirPath.c_str());
#endif
}

bool JoyProfiles::parse(const std::string& path, t_joy_profile& out) {
	/* En el orden de los botones logicos, ver la cabecera para el cambio de
	 * letras de los cuatro primeros. */
	static const char* logicalKeys[JOYPROF_LOGICAL] = {
		"input_b_btn",        /* A      (abajo)     */
		"input_a_btn",        /* B      (derecha)   */
		"input_y_btn",        /* X      (izquierda) */
		"input_x_btn",        /* Y      (arriba)    */
		"input_l_btn",        /* L                  */
		"input_r_btn",        /* R                  */
		"input_select_btn",   /* SELECT             */
		"input_start_btn",    /* START              */
		"input_l3_btn",       /* L3                 */
		"input_r3_btn",       /* R3                 */
		"input_l2_btn",       /* L2                 */
		"input_r2_btn"        /* R2                 */
	};
	static const char* dpadNames[4] = { "up", "down", "left", "right" };
	static const std::string LABEL_SUFFIX = "_label";

	std::ifstream f(path.c_str());
	if (!f.is_open()) return false;

	std::map<std::string, std::string> kv;
	std::string line, key, value;
	while (std::getline(f, line)) {
		if (parseCfgLine(line, key, value)) kv[key] = value;
	}

	std::map<std::string, std::string>::const_iterator it = kv.find("input_device");
	if (it == kv.end()) return false;

	out = t_joy_profile();
	out.device = it->second;
	out.file = dirutil::getFileName(path);
	it = kv.find("input_vendor_id");
	if (it != kv.end()) out.vendorId = it->second;

	for (int i = 0; i < JOYPROF_LOGICAL; i++) {
		it = kv.find(logicalKeys[i]);
		if (it != kv.end()) out.btnOfLogical[i] = cfgButton(it->second);
	}

	/* Etiquetas: la de input_X_btn_label va al boton que diga input_X_btn.
	 * Primero las de los botones logicos y despues el resto (menu_toggle...),
	 * para que si dos claves apuntan al mismo boton gane la de la RetroPad. */
	for (int pass = 0; pass < 2; pass++) {
		for (it = kv.begin(); it != kv.end(); ++it) {
			const std::string& k = it->first;
			if (k.size() <= LABEL_SUFFIX.size() + 4
				|| k.compare(k.size() - LABEL_SUFFIX.size(), LABEL_SUFFIX.size(), LABEL_SUFFIX) != 0)
				continue;

			const std::string btnKey = k.substr(0, k.size() - LABEL_SUFFIX.size());
			if (btnKey.size() < 4 || btnKey.compare(btnKey.size() - 4, 4, "_btn") != 0) continue;

			bool isLogical = false;
			for (int l = 0; l < JOYPROF_LOGICAL; l++) {
				if (btnKey == logicalKeys[l]) { isLogical = true; break; }
			}
			if (isLogical != (pass == 0)) continue;

			std::map<std::string, std::string>::const_iterator itBtn = kv.find(btnKey);
			if (itBtn == kv.end()) continue;
			const int b = cfgButton(itBtn->second);
			if (b >= 0 && !it->second.empty() && out.label.find(b) == out.label.end()) {
				out.label[b] = it->second;
			}
		}
	}

	for (int d = 0; d < 4; d++) {
		it = kv.find(std::string("input_") + dpadNames[d] + "_btn");
		if (it != kv.end() && !it->second.empty() && (it->second[0] == 'h' || it->second[0] == 'H')) {
			out.dpadHat = true;
		}
		it = kv.find(std::string("input_") + dpadNames[d] + "_axis");
		if (it != kv.end()) out.dpadAxis[d] = cfgAxisVirtual(it->second);
	}

	/* Uso de los ejes 0..2.  Si dos claves dicen cosas distintas del mismo eje,
	 * gana la primera de la lista. */
	{
		static const struct { const char* key; int role; } axisKeys[] = {
			{"input_l_x_plus_axis", JOYPROF_AX_LX}, {"input_l_x_minus_axis", JOYPROF_AX_LX},
			{"input_l_y_plus_axis", JOYPROF_AX_LY}, {"input_l_y_minus_axis", JOYPROF_AX_LY},
			{"input_r_x_plus_axis", JOYPROF_AX_RX}, {"input_r_x_minus_axis", JOYPROF_AX_RX},
			{"input_r_y_plus_axis", JOYPROF_AX_RY}, {"input_r_y_minus_axis", JOYPROF_AX_RY},
			{"input_l2_axis", JOYPROF_AX_TRIG},     {"input_r2_axis", JOYPROF_AX_TRIG}
		};
		for (std::size_t k = 0; k < sizeof(axisKeys) / sizeof(axisKeys[0]); k++) {
			it = kv.find(axisKeys[k].key);
			if (it == kv.end()) continue;
			const int virt = cfgAxisVirtual(it->second);
			const int axis = virt >= 0 ? (virt >> 1) : -1;
			if (axis >= 0 && axis < 3 && out.axisRole[axis] == JOYPROF_AX_NONE) {
				out.axisRole[axis] = axisKeys[k].role;
			}
		}
	}
	return true;
}

const t_joy_profile* JoyProfiles::find(const std::string& joyName) {
#ifdef _XBOX
	(void)joyName;
	return NULL;
#else
	const std::string key = normalize(joyName);
	if (key.empty()) return NULL;

	std::map<std::string, t_joy_profile>::iterator itCache = cache.find(key);
	if (itCache != cache.end()) {
		return itCache->second.device.empty() ? NULL : &itCache->second;
	}

	if (!indexBuilt) buildIndex();
	/* Se guarda tambien el "no hay perfil", para no repetir la busqueda en cada
	 * frame (drawKeys la pide por cada opcion visible). */
	t_joy_profile& slot = cache[key];

	std::map<std::string, std::vector<std::string> >::const_iterator itIdx = index.find(key);
	if (itIdx == index.end()) {
		LOG_INFO("Perfiles de mandos: no hay perfil para '%s'", joyName.c_str());
		return NULL;
	}

	/* Varios .cfg con el mismo nombre: mandos clonicos que se presentan igual
	 * (hay dos "Controller (XBOX 360 For Windows)", el de Microsoft y un GameSir).
	 * SDL 1.2 no da fabricante ni modelo para distinguirlos, asi que se queda el
	 * primero en orden alfabetico, salvo que otro tenga etiquetas y el no, o que
	 * a igualdad de etiquetas otro sea de Microsoft (input_vendor_id 1118): un
	 * nombre de Xbox es antes el mando original que un clonico. */
	const std::vector<std::string>& paths = itIdx->second;
	for (std::size_t i = 0; i < paths.size(); i++) {
		t_joy_profile p;
		if (!parse(paths[i], p)) continue;
		const bool masEtiquetas = slot.label.empty() && !p.label.empty();
		const bool deMicrosoft  = slot.label.empty() == p.label.empty()
		                          && slot.vendorId != "1118" && p.vendorId == "1118";
		if (slot.device.empty() || masEtiquetas || deMicrosoft) {
			slot = p;
		}
	}

	if (slot.device.empty()) return NULL;
	LOG_INFO("Perfiles de mandos: '%s' -> %s (%d etiquetas, cruceta por %s)",
		joyName.c_str(), slot.file.c_str(), (int)slot.label.size(), slot.dpadHat ? "hat" : "ejes");
	return &slot;
#endif
}

int JoyProfiles::sdlBtnOfLogical(const std::string& joyName, int logical) {
	const t_joy_profile* p = find(joyName);
	if (p != NULL && logical >= 0 && logical < JOYPROF_LOGICAL) {
		return p->btnOfLogical[logical];
	}
#ifndef _XBOX
	/* Sin perfil, en Windows los gatillos no son botones: en un mando XInput son
	 * el eje 2, los gatillos combinados (configurableSdlAxis). sdlBtnOf daria los
	 * botones 10 y 11, que son los gatillos en la 360 pero en Windows son otra
	 * cosa: un mando de Xbox Series por Bluetooth dice tener 16 botones, y L2/R2
	 * salian atados a los botones 10 y 11 en vez de al eje. */
	if (logical == JOYPROF_LOGICAL_L2 || logical == JOYPROF_LOGICAL_R2) return -1;
#endif
	return sdlBtnOf(logical);
}

bool JoyProfiles::triggersAreButtons(const std::string& joyName) {
	const t_joy_profile* p = find(joyName);
	return p != NULL && (p->btnOfLogical[JOYPROF_LOGICAL_L2] >= 0 || p->btnOfLogical[JOYPROF_LOGICAL_R2] >= 0);
}

bool JoyProfiles::axisMap(const std::string& joyName, int nAxes, int* canonOfPhys, int maxAxes) {
	if (nAxes > maxAxes) nAxes = maxAxes;
	for (int a = 0; a < nAxes; a++) canonOfPhys[a] = a;

	const t_joy_profile* p = find(joyName);
	if (p == NULL || nAxes <= 0) return false;

	/* Eje de la plataforma de cada uso, sacado de las mismas tablas que lo usan:
	 * el de cada stick de analogSlotAxis, el de los gatillos de
	 * XBOX_COMBINED_TRIGGER_AXIS. */
	int canonOfRole[5];
	canonOfRole[JOYPROF_AX_LX]   = analogSlotAxis[t_joy_mapper::analogSlot(JOY_AXIS1_RIGHT)] >> 1;
	canonOfRole[JOYPROF_AX_LY]   = analogSlotAxis[t_joy_mapper::analogSlot(JOY_AXIS1_UP)] >> 1;
	canonOfRole[JOYPROF_AX_RX]   = analogSlotAxis[t_joy_mapper::analogSlot(JOY_AXIS2_RIGHT)] >> 1;
	canonOfRole[JOYPROF_AX_RY]   = analogSlotAxis[t_joy_mapper::analogSlot(JOY_AXIS2_UP)] >> 1;
	canonOfRole[JOYPROF_AX_TRIG] = XBOX_COMBINED_TRIGGER_AXIS;

	std::vector<int>  canon(nAxes, -1);
	std::vector<bool> used(maxAxes, false);

	/* 1) Los ejes con uso conocido, a su sitio */
	for (int a = 0; a < 3 && a < nAxes; a++) {
		const int role = p->axisRole[a];
		if (role == JOYPROF_AX_NONE) continue;
		const int c = canonOfRole[role];
		if (c < 0 || c >= maxAxes || used[c]) continue;
		canon[a] = c;
		used[c] = true;
	}
	/* 2) El resto se queda en su numero si esta libre, o en el primero libre */
	for (int a = 0; a < nAxes; a++) {
		if (canon[a] >= 0) continue;
		int c = a;
		if (used[c]) {
			for (c = 0; c < maxAxes && used[c]; c++) {}
		}
		if (c >= maxAxes) continue;   /* imposible con nAxes <= maxAxes */
		canon[a] = c;
		used[c] = true;
	}

	bool changed = false;
	for (int a = 0; a < nAxes; a++) {
		canonOfPhys[a] = canon[a];
		if (canon[a] != a) changed = true;
	}
	return changed;
}

std::string JoyProfiles::buttonText(const std::string& joyName, int sdlBtn, std::size_t maxLen) {
	if (sdlBtn < 0) return "";

	const t_joy_profile* p = find(joyName);
	if (p != NULL) {
		std::map<int, std::string>::const_iterator it = p->label.find(sdlBtn);
		if (it != p->label.end()) return shorten(it->second, maxLen);
		return Constant::intToString(sdlBtn);
	}

#ifndef _XBOX
	/* Sin perfil, la tabla de nombres solo vale para un mando XInput: es su
	 * numeracion tal como llega por WinMM. Se reconoce por el nombre, que lleva
	 * "Xbox" o, por Bluetooth, "XINPUT" (en Windows en castellano, un mando de
	 * Xbox Series se llama "Dispositivo de entrada Bluetooth de bajo consumo
	 * compatible con XINPUT"). */
	const std::string n = normalize(joyName);
	if (n.find("xbox") == std::string::npos && n.find("xinput") == std::string::npos) {
		return Constant::intToString(sdlBtn);
	}
#endif
	if (sdlBtn < SDL_BTN_TO_XBOX_SIZE && SDL_BTN_TO_XBOX[sdlBtn][0] != '\0') {
		return std::string(SDL_BTN_TO_XBOX[sdlBtn]);
	}
	return Constant::intToString(sdlBtn);
}
