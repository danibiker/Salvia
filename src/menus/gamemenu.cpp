#include "gamemenu.h"
#include <new>

#include <gfx/SDL_gfxPrimitives.h>
#include <gfx/SDL_rotozoom.h>
#include <gfx/gfx_utils.h>
#include <SDL_Image.h>
#include <io/dirutil.h>
#include <beans/structures.h>
#include <so/launcher.h>
#include <libretro/libretro.h>
#include <libretro/libretro_dynamic.h>
#include <utils/langmanager.h>
#include <menus/mameparser.h>
#include <io/keyboard.h>
#include "unzip/unziptool.h"
#include <video/shaderpreset.h>
#include <io/progress_bar.h>

/* Definida en salvia.cpp devuelve los descriptores de memoria que el core
 * envio via RETRO_ENVIRONMENT_SET_MEMORY_MAPS (ej. HRAM en Game Boy). */
extern const struct retro_memory_descriptor* get_core_memory_descriptors(unsigned* out_count);

GameMenu::GameMenu(CfgLoader *cfgLoader) : m_csInited(false)
{
    status = EMU_MENU;
	lastStatus = EMU_MENU;
	onscreenKeyboard = false;

	/* Reticula del lightgun: sin dibujar todavia, asi que no hay rect que borrar. */
	for (int i = 0; i < MAX_PLAYERS; i++){
		crosshairDrawn[i] = false;
		crosshairRect[i].x = crosshairRect[i].y = 0;
		crosshairRect[i].w = crosshairRect[i].h = 0;
	}
	romLoaded = false;
	gameTicks.ticks = 0;

	this->cfgLoader = cfgLoader;
	if (this->initEngine(cfgLoader) != 0){
		/* Sin video no se puede seguir: overlay y las fuentes no existen. Se avisa
		 * y se sale, en vez de reventar mas abajo al usarlos. */
		LOG_ERROR("No se ha podido iniciar el video. Saliendo...");
		#ifdef WIN
			MessageBoxA(NULL, "Salvia could not start the video output.\n\n"
				"A graphics card with Direct3D 9 and Shader Model 3.0 support is required.", 
				"Salvia", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
		#endif
		exit(1);
	}

	if (!cfgLoader->firstStart){
		showMessageBox(LanguageManager::instance()->get("msg.loading"), Constant::getAppExecutable());
	}

	selectedFsImage = 0;
	fsImage.setX(0);
	fsImage.setY(0);
	fsImage.setW(overlay->w);
	fsImage.setH(overlay->h);

	/* Lock + worker para la carga asincrona del panel de assets del menu. */
	InitializeCriticalSection(&m_csSnap);
	InitializeCriticalSection(&m_csBox2d);
	InitializeCriticalSection(&m_csSnaptit);
	InitializeCriticalSection(&m_csSynopsis);
	InitializeCriticalSection(&m_csSnapFs);
	m_csInited = true;
	m_menuAssetLoader.start(this);

	face_h_big = Fonts::getLineSkip(Fonts::FONTBIG);
	face_h_small = Fonts::getLineSkip(Fonts::FONTSMALL);

	int pixelDato = Fonts::getSize(Fonts::FONTSMALL, "FPS: 888.8");

	rectFps.x = this->overlay->w - pixelDato - 3;
	rectFps.y = 2 * face_h_small;
	rectFps.w = this->overlay->w - rectFps.x;
	rectFps.h = face_h_small;
	bkgTextFps = Constant::colors[clBlack].color;
	uBkgColor = Constant::colors[clBackground].color;

	bg_image.setW(this->overlay->w);
	bg_image.setH(this->overlay->h);
	bg_image.fillGaps = true;
	bg_image.darkShift = 150;
	bg_image.bestFit = true;

	if (!joystick->init_all_joysticks()){
		configButtonsJOY();
	}
	joystick->loadRetroJoyIni();

	configMenus = new GestorMenus(overlay->w, overlay->h);
	configMenus->inicializar(cfgLoader, joystick);
	// En la clase Config o GameMenu
	selectScalerMode(FULLSCREEN);

	this->current_scaler_mode = &getCfgLoader()->configMain[cfg::scaleMode].getIntRef();
	this->current_ratio = &getCfgLoader()->configMain[cfg::aspectRatio].getIntRef();
	this->current_sync = &getCfgLoader()->configMain[cfg::syncMode].getIntRef();
	this->current_integer_scale = &getCfgLoader()->configMain[cfg::integerScale].getBoolRef();
	this->current_integer_scale_type = &getCfgLoader()->configMain[cfg::scaleIntMode].getIntRef();
	this->current_shader = &getCfgLoader()->configMain[cfg::shaderMode].getIntRef();
	this->mustUpdateFps = &getCfgLoader()->configMain[cfg::showFps].getBoolRef();
	processConfigChanges();

	if (cfgLoader->appliedFileParmsCore.empty()){
		//Solo indicamos el mensaje de que tenemos las opciones por defecto cargadas si efectivamente, 
		//no hay ningun fichero de configuracion aplicado
		cfgLoader->appliedFileParmsCore = LanguageManager::instance()->get("menu.core.options.msg.default");
	}

	fpsSurface = NULL; 
	memset(fpsLineRects, 0, sizeof(fpsLineRects));
	cpuSurface = NULL;
	memSurface = NULL;
	bg_screenshot = NULL;
	filterAlphaRec = NULL;
	infoBtnSrf = NULL;
	lastFpsUpdate = 0;
	lastMemUpdate = 0;
	cargarSystemAchievementTranslation(Constant::getAppDir() + ROUTE_ACHIEVEMENT_TRANSLATIONS);
	CurlClient curlClient;
	curlClient.init();
	initAchievements();
	Launcher::initDrives();
	joystick->setInfoButtons();

	if (curlClient.getNetInitStat() == NET_NONE){
		showLangSystemMessage("msg.network.none", 3000);
	} else if (curlClient.getNetInitStat() == NET_ERROR_IP){
		showLangSystemMessage("msg.network.noip", 3000);
	} else if (curlClient.getNetInitStat() == NET_ERROR_WSA){
		showLangSystemMessage("msg.network.wsa", 3000);
	} else if (curlClient.getNetInitStat() == NET_ERROR_WINSOCK){
		showLangSystemMessage("msg.network.winsock", 3000);
	}
};

GameMenu::~GameMenu(){
	LOG_DEBUG("Deleting GameMenu...");

	/* Parar el worker ANTES de liberar nada que el pueda tocar
	 * (menuImages/menuTextAreas se destruyen al final). */
	m_menuAssetLoader.stop();
	if (m_csInited) {
		DeleteCriticalSection(&m_csSnap);
		DeleteCriticalSection(&m_csBox2d);
		DeleteCriticalSection(&m_csSnaptit);
		DeleteCriticalSection(&m_csSynopsis);
		DeleteCriticalSection(&m_csSnapFs);
		m_csInited = false;
	}

	delete configMenus;

	if (fpsSurface) SDL_FreeSurface(fpsSurface);
	if (cpuSurface) SDL_FreeSurface(cpuSurface);
	if (memSurface) SDL_FreeSurface(memSurface);
	if (filterAlphaRec) SDL_FreeSurface(filterAlphaRec);
	if (infoBtnSrf) SDL_FreeSurface(infoBtnSrf);

	for (int i=0; i < (int)messages.size(); i++) {
		SDL_FreeSurface(messages[i].cache);
	}
		
	if (bg_screenshot) SDL_FreeSurface(bg_screenshot);
	clearLastAchievementArea();

	#if !defined(_XBOX) && !defined(SALVIA_GPU_VIDEO)
		hqxClose();
	#endif

	Achievements::instance()->shutdown();
}

void GameMenu::clearMenuImages(){
	for (auto it = menuImages.begin(); it != menuImages.end(); ++it) {
		std::string clave = it->first;
		LOG_DEBUG("Erasing: %s", clave.c_str());
		Image& image = it->second;
		EnterCriticalSection(image.m_objCS);
		image.closeImage();
		LeaveCriticalSection(image.m_objCS);
	}
	this->title_image.closeImage();
	this->bg_image.closeImage();
	this->fsImage.closeImage();
}

/**
 * 
 */
void GameMenu::createMenuImages(ListMenu &listMenu){
    /* Bloquea el worker mientras reconstruimos los maps: createMenuImages
     * se llama al cambiar de emulador, y el worker podria tener una
     * peticion en vuelo del emulador anterior accediendo a menuImages[X]
     * justo cuando hacemos clear()/insert(). */
    if (m_csInited) {
        EnterCriticalSection(&m_csSnap);
        EnterCriticalSection(&m_csBox2d);
        EnterCriticalSection(&m_csSnaptit);
        EnterCriticalSection(&m_csSynopsis);
		EnterCriticalSection(&m_csSnapFs);
    }

	title_image.setY(5);
	title_image.setH(listMenu.marginY - 10);
	title_image.setW(overlay->w);
	title_image.keepAlpha = true;

	LOG_DEBUG("El title tiene una altura de %d", title_image.getH());

    /** snap */
    Image imageSnap;
    const int snapW = overlay->w / 2;
    const int snapH = listMenu.getH() / 2;
    //const int snapOffset = overlay->w / 10;
    const int snapOffset = 5;
	const int box2dH = (int)(listMenu.getH() / 3.5f);
    const int box2dW = overlay->w / 8;
    const int snapTitH = listMenu.getH() / 4;
    const int snapTitW = overlay->w / 6;

    menuImages.clear();
    menuTextAreas.clear();

	/** snap */
    imageSnap.setX(overlay->w / 2 + box2dW);
    imageSnap.setY(listMenu.getY());
    imageSnap.setW(snapW - box2dW);
    imageSnap.setH(snapH);
    imageSnap.vAlign = ALIGN_TOP;
	imageSnap.drawShadow = true;
    menuImages.insert(make_pair(SNAP, imageSnap));
    menuImages[SNAP].m_objCS = &m_csSnap;

    /** Box2d */
    Image imageBox2d;
    
	imageBox2d.setX(overlay->w / 2 + (snapTitW-box2dW) / 2);
    imageBox2d.setY(overlay->h / 2 - box2dH);
    imageBox2d.setW(box2dW);
    imageBox2d.setH(box2dH);
	imageBox2d.drawShadow = true;
    menuImages.insert(make_pair(BOX2D, imageBox2d));
    menuImages[BOX2D].m_objCS = &m_csBox2d;

    /** snaptit*/
    Image imageSnaptit;
    imageSnaptit.setX(overlay->w / 2);
    imageSnaptit.setY(listMenu.getY());
    imageSnaptit.setW(snapTitW);
    imageSnaptit.setH(snapTitH);
	imageSnaptit.drawShadow = true;
    menuImages.insert(make_pair(SNAPTIT, imageSnaptit));
    menuImages[SNAPTIT].m_objCS = &m_csSnaptit;

    Image imageSnapFs(0, 0, overlay->w, overlay->h);
    menuImages.insert(make_pair(SNAPFS, imageSnapFs));
	menuImages[SNAPFS].m_objCS = &m_csSnapFs;
	
	
	const int sectionGap = 0;
	int posTextSectionY = listMenu.getH() / 2 + listMenu.getY() + sectionGap;

	TextArea textareaYear(overlay->w / 2, posTextSectionY, overlay->w / 2, face_h_big);
	textareaYear.setFontType(Fonts::FONTBIG);
    textareaYear.marginX = (int)floor((double)overlay->w / 100);
	textareaYear.color = Constant::colors[clLightGray].sdlColor;
    menuTextAreas.insert(make_pair(YEAR, textareaYear));

	//La posicion x de playtime se calcula dinamicamente
	TextArea textareaPlaytime(0, posTextSectionY, overlay->w / 2, face_h_big);
	textareaPlaytime.setFontType(Fonts::FONTBIG);
	textareaPlaytime.color = Constant::colors[clLightGray].sdlColor;
    textareaPlaytime.marginX = (int)floor((double)overlay->w / 100);
    menuTextAreas.insert(make_pair(PLAYTIME, textareaPlaytime));

	posTextSectionY += face_h_big;
	TextArea textareaManufacturer(overlay->w / 2, posTextSectionY, overlay->w / 2, face_h_big);
	textareaManufacturer.setFontType(Fonts::FONTBIG);
	textareaManufacturer.color = Constant::colors[clLightGray].sdlColor;
	textareaManufacturer.marginX = textareaYear.marginX;
    menuTextAreas.insert(make_pair(MANUFACTURER, textareaManufacturer));

	posTextSectionY += face_h_big;
	TextArea textareaSystem(overlay->w / 2, posTextSectionY, overlay->w / 2, face_h_big);
	textareaSystem.setFontType(Fonts::FONTBIG);
	textareaSystem.color = Constant::colors[clLightGray].sdlColor;
    textareaSystem.marginX = textareaYear.marginX;
    menuTextAreas.insert(make_pair(SYSTEM, textareaSystem));

    posTextSectionY += face_h_big;
    TextArea textareaSyn(overlay->w / 2, posTextSectionY, overlay->w / 2, overlay->h - posTextSectionY);
	textareaSyn.setFontType(Fonts::FONTBIG);
    textareaSyn.marginX = (int)floor((double)overlay->w / 100);
    menuTextAreas.insert(make_pair(SYNOPSIS, textareaSyn));
    menuTextAreas[SYNOPSIS].m_objCS = &m_csSynopsis;

    if (m_csInited) {
        LeaveCriticalSection(&m_csSynopsis);
        LeaveCriticalSection(&m_csSnaptit);
        LeaveCriticalSection(&m_csBox2d);
        LeaveCriticalSection(&m_csSnap);
		LeaveCriticalSection(&m_csSnapFs);
    }
}

bool GameMenu::someImageLoaded(){
	std::map<std::string, Image>::iterator it;
	bool hasImage = false;
	for (it = menuImages.begin(); it != menuImages.end() && !hasImage; ++it) {
		std::string clave = it->first;
		hasImage = it->second.hasImage();
	}
	return hasImage;
}

void GameMenu::findFirstImage(){
	int count = 0;
	if (sizeof(FS_IMAGES[0]) > 0){
		count = sizeof(FS_IMAGES) / sizeof(FS_IMAGES[0]);
	}
	const int initial = selectedFsImage;
	while (!menuImages[FS_IMAGES[selectedFsImage]].hasImage()){
		selectedFsImage = (selectedFsImage + 1) % count;
		if (selectedFsImage == initial)
			break;
	}
}

void GameMenu::nextImageLoaded(){
	bool hasImage = false;
	int count = 0;
	if (sizeof(FS_IMAGES[0]) > 0){
		count = sizeof(FS_IMAGES) / sizeof(FS_IMAGES[0]);
	}
	const int initial = selectedFsImage;
	do{
		selectedFsImage = (selectedFsImage + 1) % count;
		hasImage = menuImages[FS_IMAGES[selectedFsImage]].hasImage();
	} while (!hasImage && initial != selectedFsImage);
}

void GameMenu::prevImageLoaded(){
	bool hasImage = false;
	int count = 0;
	if (sizeof(FS_IMAGES[0]) > 0){
		count = sizeof(FS_IMAGES) / sizeof(FS_IMAGES[0]);
	}
	const int initial = selectedFsImage;

	do{
		selectedFsImage = selectedFsImage == 0 ? count - 1 : selectedFsImage - 1;
		hasImage = menuImages[FS_IMAGES[selectedFsImage]].hasImage();
	} while (!hasImage && initial != selectedFsImage);
}

/**
 * 
 */
void GameMenu::refreshScreen(ListMenu &listMenu){
	const ConfigEmu emu = *cfgLoader->getCfgEmu();
    //Drawing the emulator name
    TTF_Font *fontBig = Fonts::getFont(Fonts::FONTBIG);
    TTF_Font *fontsmall = Fonts::getFont(Fonts::FONTSMALL);
    const int sepVertX = listMenu.getW();
    const int halfWidth = overlay->w / 2;
	bool debug = true;
	const SDL_Color &textColor = Constant::colors[clWhite].sdlColor;
	const SDL_Color &menuBars = Constant::colors[clMenuBars].sdlColor;
	GameFile *game = NULL;
	
	if (listMenu.curPos >= 0 && (std::size_t)listMenu.curPos < listMenu.filteredGames.size()){
		game = listMenu.filteredGames.at(listMenu.curPos);
	}

	if (getEmuStatus() == EMU_MENU_IMAGE_VIEWER){
		//Con el candado de la imagen, porque el worker puede estar sustituyendola
		Image& selectedImage = menuImages[FS_IMAGES[selectedFsImage]];
		EnterCriticalSection(selectedImage.m_objCS);
		const std::string path = selectedImage.getFilepath();
		if (path != fsImage.getFilepath()){
			fsImage.cloneSurface(selectedImage.getImg(), path, overlay->format);
		}
		LeaveCriticalSection(selectedImage.m_objCS);
		fsImage.printImage(overlay);
	} else if (!emu.generalConfig){
		//Drawing the rest of list and images
        if (listMenu.layout == LAYBOXES) {
			//Draw the title. It can be an image or a text
			drawTitle(listMenu, fontBig);
			//Draw a status bar with the time, connection status and mouse availability 
			drawStatusBar(listMenu);
			//Draw the scrapping process text
			showScrapProcess(listMenu);
			//Show the update process
			showUpdateDbProcess(listMenu);
			//Horizontal separation line
			fastline(this->overlay, listMenu.marginX, listMenu.marginY - 1 , overlay->w - listMenu.marginX, listMenu.marginY - 1, menuBars);
			//Vertical separation line
            fastline(this->overlay, sepVertX, listMenu.marginY , sepVertX, listMenu.getH() + listMenu.marginY - 1, menuBars);
			//Drawing all the menu entries
            listMenu.draw(this->overlay, getEmuStatus() != EMU_MENU_FILTER);

			if (getEmuStatus() == EMU_MENU_FILTER){
				drawFilters(listMenu);
			} else {
				drawSelectedGameAssets(listMenu, game);
			}

			if (listMenu.showBottomInfo){
				const int posYBottom = listMenu.getY() + listMenu.getH();
				fastline(this->overlay, 0, posYBottom , overlay->w - 1, posYBottom, menuBars);
				SDL_Rect rect = {0, posYBottom + 1, overlay->w, overlay->h - posYBottom};
				drawInfoButtons(rect);
			}

        } else if (listMenu.layout == LAYSIMPLE) {
            if (listMenu.updateAssets && game != NULL){
                //Snapshot picture
                menuImages[SNAPFS].loadImageFromGame(dirutil::getPathPrefix(emu.assets) + string(Constant::tempFileSep)
                    + "snap" + string(Constant::tempFileSep), *game, ".png");
            }
            menuImages[SNAPFS].printImage(this->overlay);
            //Draw the menu element after the image
            Fonts::drawTextCent(overlay, fontBig, emu.name.c_str(), 
				halfWidth, face_h_big < listMenu.marginY ? (listMenu.marginY - face_h_big) / 2 : 0 , 
				true, false, textColor, 0);

            fastline(this->overlay, listMenu.marginX, listMenu.marginY - 1, listMenu.getW(), listMenu.marginY - 1, textColor);
            listMenu.draw(this->overlay);

        } else if (listMenu.layout == LAYTEXT) {
			Fonts::drawTextCent(overlay, fontBig, emu.name.c_str(), 
				halfWidth, face_h_big < listMenu.marginY ? (listMenu.marginY - face_h_big) / 2 : 0 , 
				true, false, textColor, 0);

            fastline(this->overlay, listMenu.marginX, listMenu.marginY - 1, listMenu.getW(), listMenu.marginY - 1, textColor);
            listMenu.draw(this->overlay);
        }
	} else {
		//Show the config menu by default if everything fails
		configMenus->draw(overlay);
		showScrapProcess(listMenu);
		showUpdateDbProcess(listMenu);
    } 
}

void GameMenu::drawSelectedGameAssets(ListMenu &listMenu, GameFile *game){
	if (game == NULL)
		return;

	const ConfigEmu emu = *cfgLoader->getCfgEmu();

	if (listMenu.updateAssets){
		const std::string assetsDir = dirutil::getPathPrefix(emu.assets) + std::string(Constant::tempFileSep);
		// Labels inline (bajo lock para no chocar con createMenuImages)
		if (game->hasGameData){
			menuTextAreas[YEAR].loadString(LanguageManager::instance()->get("menu.filter.year") + ": " + Constant::TipoToStr(game->gameData.year));
			menuTextAreas[MANUFACTURER].loadString(LanguageManager::instance()->get("menu.filter.manufacturer") + ": " + game->gameData.manufacturer);
			menuTextAreas[SYSTEM].loadString(LanguageManager::instance()->get("menu.filter.system") + ": " + listMenu.extractSystem(game->gameData.sourcefile));
		} else {
			menuTextAreas[YEAR].clear();
			menuTextAreas[MANUFACTURER].clear();
			menuTextAreas[SYSTEM].clear();
		}
		
		if (emu.use_rom_file){
			const std::string txtPlayTime = LanguageManager::instance()->get("menu.filter.playtime") + ": " + (game->playTimeSec > 0 ? Constant::formatPlayTimeHours(game->playTimeSec) : "-");
			menuTextAreas[PLAYTIME].loadString(txtPlayTime);
			if (game->hasGameData){
				menuTextAreas[PLAYTIME].setX(this->overlay->w - Fonts::getSize(menuTextAreas[PLAYTIME].getFontType(), txtPlayTime) - menuTextAreas[PLAYTIME].marginX * 2);
			} else {
				menuTextAreas[PLAYTIME].setX(overlay->w / 2);
			}
		} else {
			menuTextAreas[PLAYTIME].clear();
		}
		

		const int synMaxW = menuTextAreas[SYNOPSIS].getW() - menuTextAreas[SYNOPSIS].marginX;
		m_menuAssetLoader.submit(dirutil::getFileNameNoExt(game->longFileName),
						            assetsDir, this->overlay->format, this->overlay->w,
						            synMaxW);
	}
					
	/* Textos estaticos (YEAR/MANUFACTURER/SYSTEM): solo lectura, sin lock */
	menuTextAreas[YEAR].draw(this->overlay);
	menuTextAreas[PLAYTIME].draw(this->overlay);
	menuTextAreas[MANUFACTURER].draw(this->overlay);
	menuTextAreas[SYSTEM].draw(this->overlay);

	if (menuTextAreas[YEAR].isEmpty() && menuTextAreas[MANUFACTURER].isEmpty() && menuTextAreas[SYSTEM].isEmpty() && menuTextAreas[PLAYTIME].isEmpty()){
		menuTextAreas[SYNOPSIS].setY(this->overlay->h / 2 + face_h_big);
		menuTextAreas[SYNOPSIS].setH(overlay->h - menuTextAreas[SYNOPSIS].getY());
	} else if (!menuTextAreas[YEAR].isEmpty() && !menuTextAreas[MANUFACTURER].isEmpty() && !menuTextAreas[SYSTEM].isEmpty()){
		menuTextAreas[SYNOPSIS].setY(menuTextAreas[SYSTEM].getY() + face_h_big * 2 + 2);
		menuTextAreas[SYNOPSIS].setH(overlay->h - menuTextAreas[SYNOPSIS].getY());
	} else if (!menuTextAreas[PLAYTIME].isEmpty()){
		menuTextAreas[SYNOPSIS].setY(menuTextAreas[PLAYTIME].getY() + face_h_big * 2 + 2);
		menuTextAreas[SYNOPSIS].setH(overlay->h - menuTextAreas[SYNOPSIS].getY());
	}

	if (listMenu.showBottomInfo){
		menuTextAreas[SYNOPSIS].setH(menuTextAreas[SYNOPSIS].getH() - face_h_big * 2);
	}

	/* SYNOPSIS: try-lock por si el worker lo esta adoptando */
	if (TryEnterCriticalSection(menuTextAreas[SYNOPSIS].m_objCS)){
		menuTextAreas[SYNOPSIS].draw(this->overlay, this->gameTicks);
		LeaveCriticalSection(menuTextAreas[SYNOPSIS].m_objCS);
	}

	/* Imagenes: try-lock independiente por asset */
	if (TryEnterCriticalSection(menuImages[SNAP].m_objCS)){
		menuImages[SNAP].printImage(this->overlay);
		LeaveCriticalSection(menuImages[SNAP].m_objCS);
	}
	if (overlay->w >= 640){
		if (TryEnterCriticalSection(menuImages[SNAPTIT].m_objCS)){
			menuImages[SNAPTIT].printImage(this->overlay);
			LeaveCriticalSection(menuImages[SNAPTIT].m_objCS);
		}
		if (TryEnterCriticalSection(menuImages[BOX2D].m_objCS)){
			menuImages[BOX2D].printImage(this->overlay);
			LeaveCriticalSection(menuImages[BOX2D].m_objCS);
		}
	}
}

void GameMenu::drawStatusBar(ListMenu &listMenu){
	static uint32_t lastTick = 0;
	static SDL_Surface *srfHora = NULL;
	static char stringLastHora[9] = {0};
	char stringHora[9] = {0}; 
	TTF_Font *fontsmall;
	
	const int x = listMenu.marginX;
	const int y = (listMenu.marginY - face_h_small) / 2;
	SDL_Rect dstRectHora;
	int mouseSupport = 0;
	SDL_Rect dstRectIcoMouse = {x, y - Icons::getInstance().icon_w_add, face_h_big, face_h_big};

	// Forzar actualizacion si es la primera vez que se ejecuta o si pasaron 10 segundos
	if (srfHora == NULL || this->gameTicks.ticks > lastTick + FPS_DESIRED * 10 || this->gameTicks.ticks == 0){
		lastTick = this->gameTicks.ticks;
		fontsmall = Fonts::getFont(Fonts::FONTSMALL);
		
		SYSTEMTIME horaLocal;
		GetLocalTime(&horaLocal);

		// Formateo seguro
		sprintf_s(stringHora, sizeof(stringHora), "%02d:%02d", horaLocal.wHour, horaLocal.wMinute);
		
		// strncmp evita leer memoria basura fuera del array de 9 bytes
		if (strncmp(stringLastHora, stringHora, 5) != 0){
			strncpy_s(stringLastHora, sizeof(stringLastHora), stringHora, _TRUNCATE);
			if (srfHora != NULL) SDL_FreeSurface(srfHora);
			srfHora = Fonts::renderUtf8Solid(fontsmall, stringHora, Constant::colors[clWhite].sdlColor);
		}
	}
	
	if (overlay == NULL) return;

	//Dibujamos si esta cargado el plugin de dashlaunch para el mouse. En Windows no lo dibujamos 
	#ifdef _XBOX
	mouseSupport = XBOX_isHidMousePluginConnected();
	if (mouseSupport){
		Icons::getInstance().drawIcon(overlay, &dstRectIcoMouse, ico_mouse);
	} else {
		dstRectIcoMouse.w = 0;
		dstRectIcoMouse.h = 0;
	}
	#else
		dstRectIcoMouse.w = 0;
		dstRectIcoMouse.h = 0;
	#endif

	//Dibujamos el tiempo
	if (srfHora != NULL){
		SDL_Rect dstRectIco = {x + dstRectIcoMouse.w / 2, y - Icons::getInstance().icon_w_add, 0, 0};
		Icons::getInstance().drawIcon(overlay, &dstRectIco, ico_clock);
		dstRectHora.x = dstRectIco.x + face_h_big + Icons::getInstance().icon_w_add;
		dstRectHora.y = y;
		dstRectHora.w = srfHora->w;
		dstRectHora.h = srfHora->h;
		SDL_BlitSurface(srfHora, NULL, overlay, &dstRectHora);
	}
}

void GameMenu::drawTitle(ListMenu &listMenu, TTF_Font *fontBig){
	const SDL_Color &textColor = Constant::colors[clWhite].sdlColor;
	const ConfigEmu emu = *cfgLoader->getCfgEmu();

	std::string title;
	if (!title_image.hasImage()){
		title = emu.name;
	} 

	if (listMenu.gameDataFields.systems.size() > 0 && (int)listMenu.gameDataFields.systems.size() > listMenu.gameDataFields.getPosSystem()){
		if (listMenu.gameDataFields.getPosSystem() > -1){
			title += " (" + listMenu.gameDataFields.systems[listMenu.gameDataFields.getPosSystem()] + ")";
		} else {
			title += " " + LanguageManager::instance()->get("menu.filter.all");
		}
	}

	const int titleY = face_h_big < listMenu.marginY ? (listMenu.marginY - face_h_big) / 2 : 0;

	const bool drawFilter = listMenu.gameDataFields.getPosSystem() != -1 || listMenu.gameDataFields.getPosManufacturer() != -1
		|| listMenu.gameDataFields.getPosYear() != -1 || listMenu.gameDataFields.isOnlyFavorites() != DEFAULT_GAMEDATA_FAVORITE
		|| listMenu.gameDataFields.isOnlyParents() != DEFAULT_GAMEDATA_PARENTS;
	
	const int icoFaceH = face_h_big + Icons::icon_w_add;
	SDL_Rect rect = {-1, listMenu.marginY / 2 - icoFaceH / 2, icoFaceH, icoFaceH};
	
	//Drawing the title
	if (title_image.hasImage()){
		title_image.printImage(this->overlay);
		rect.x = title_image.newOffset.w - icoFaceH - Icons::icon_w_add;
		if (!title.empty()){
			Fonts::drawTextTransparent(overlay, fontBig, title.c_str(), title_image.newOffset.w + title_image.newDim.w + 10, titleY, textColor, 0);
		}
	} else {
		SDL_Rect txtRect = Fonts::drawTextCentTransparent(overlay, fontBig, title.c_str(), 0, titleY, true, false, textColor, 0);
		rect.x = txtRect.x - icoFaceH - Icons::icon_w_add;
	}

	if (drawFilter && rect.x > -1)
			Icons::getInstance().drawIcon(overlay, &rect, ico_filter);
}

void GameMenu::drawInfoButtons(SDL_Rect &rect){
	//Allow to redraw the buttons if it's needed. The buttons can change due 
	//to the use of a rom file that contains all the scanned roms. In that case we show the favorites enable/disable button
	//In other case we disable the button
	static bool canSetFavorites = cfgLoader->getCfgEmu()->use_rom_file;
	if (canSetFavorites != cfgLoader->getCfgEmu()->use_rom_file){
		canSetFavorites = cfgLoader->getCfgEmu()->use_rom_file;
		joystick->infoButtonsDirty = true;
	}

	if (joystick->infoButtonsDirty){
		if (infoBtnSrf){
			SDL_FreeSurface(infoBtnSrf);
			infoBtnSrf = NULL;
		}
		joystick->infoButtonsDirty = false;
	}

	if (infoBtnSrf != NULL){
		SDL_BlitSurface(infoBtnSrf, NULL, overlay, &rect);
		return;
	}

	TTF_Font *fontBig = Fonts::getFont(Fonts::FONTBIG);
	TTF_Font *fontSmall = Fonts::getFont(Fonts::FONTSMALL);

	const int posY = rect.h / 2;
	int x = 10;
	
	SDL_Surface *txtSrf = SDL_CreateRGBSurface(SDL_SWSURFACE, rect.w, rect.h, overlay->format->BitsPerPixel, 
			overlay->format->Rmask, overlay->format->Gmask, overlay->format->Bmask, overlay->format->Amask);
	
	//Sin memoria: no se pintan los botones y se reintenta en el siguiente frame
	if (txtSrf == NULL) return;

	const int buttonsColor = clWhite;
	const int buttonsTransparentColor = clBlack;

	//Setting the transparency effect
	Uint32 colorkey = SDL_MapRGBA(txtSrf->format,
                                            Constant::colors[buttonsTransparentColor].sdlColor.r,
                                            Constant::colors[buttonsTransparentColor].sdlColor.g,
                                            Constant::colors[buttonsTransparentColor].sdlColor.b,
                                            0xFF);

    //SDL_SetColorKey(txtSrf, SDL_SRCCOLORKEY, colorkey);
	//SDL_SetAlpha(txtSrf, SDL_RLEACCEL, colorkey);
	SDL_FillRect(txtSrf, NULL, colorkey);

	SDL_Rect drawnRect = {0, 0, 0, 0};
	int tw = 0, th = 0;
	const int circleCenterY = posY;

	for (unsigned int i=0; i < joystick->infoButtons.size(); i++){
		//No queremos mostrar el boton para anyadir a favoritos si no tenemos un 
		//core habilitado para que pueda mostrar favoritos
		if (joystick->infoButtons[i].joyBtn == JOY_BUTTON_R3 && !canSetFavorites) continue;

		Fonts::getSize(fontSmall, joystick->infoButtons[i].text, tw, th);
		const int circleCenterX = x + tw / 2;

		if (joystick->infoButtons[i].shape == BS_CIRCLE){
			Icons::getInstance().drawFillCircleColorAA(txtSrf, circleCenterX, circleCenterY, face_h_big / 2, Constant::colors[buttonsColor].colorRaw);	
		} else if (joystick->infoButtons[i].shape == BS_DOUBLE_CIRCLE){
			Icons::getInstance().drawFillCircleColorAA(txtSrf, circleCenterX, circleCenterY, (int)(face_h_big * 4 / 5.0f), Constant::colors[buttonsColor].colorRaw);
			Icons::getInstance().drawFillCircleColorAA(txtSrf, circleCenterX, circleCenterY, (int)(face_h_big * 2 / 3.0f + 2), Constant::colors[buttonsTransparentColor].colorRaw);
			Icons::getInstance().drawFillCircleColorAA(txtSrf, circleCenterX, circleCenterY, face_h_big / 2 + 2, Constant::colors[buttonsColor].colorRaw);
		}
		
		drawnRect = Fonts::drawText(txtSrf, fontSmall, joystick->infoButtons[i].text.c_str(), x, posY - face_h_small / 2, Constant::colors[buttonsTransparentColor].sdlColor, 0);

		if (!joystick->infoButtons[i].mergeNext){
			x += drawnRect.w + face_h_big / 2;
		} else {
			x += drawnRect.w;
		}
		
		if (!joystick->infoButtons[i].mergeNext){
			std::string desc = joystick->infoButtons[i].description;
			if (i > 0 && joystick->infoButtons[i-1].mergeNext){
				desc = reduceWords(joystick->infoButtons[i-1].description, joystick->infoButtons[i].description);
			}
			drawnRect = Fonts::drawText(txtSrf, fontBig, desc.c_str(), x, posY - face_h_big / 2, Constant::colors[buttonsColor].sdlColor, 0);
		} else {
			drawnRect.w = 0;
		}

		if (joystick->infoButtons[i].mergeNext){
			x += drawnRect.w + (i + 1 < joystick->infoButtons.size() ? face_h_big : 0);
		} else {
			x += drawnRect.w + (i + 1 < joystick->infoButtons.size() ? face_h_big : 0);
		}
	}

	drawnRect.w = x;
	drawnRect.x = 0;
	drawnRect.y = 0;
	drawnRect.h = rect.h;

	SDL_Rect dstRect = { (rect.w - drawnRect.w) / 2, rect.y, 0, 0};

	infoBtnSrf = SDL_CreateRGBSurface(SDL_SWSURFACE, rect.w, rect.h, overlay->format->BitsPerPixel, 
			overlay->format->Rmask, overlay->format->Gmask, overlay->format->Bmask, overlay->format->Amask);
	if (infoBtnSrf == NULL){
		SDL_FreeSurface(txtSrf);
		return;
	}
	SDL_FillRect(infoBtnSrf, NULL, colorkey);
	
	SDL_Rect dstRect2 = { (rect.w - drawnRect.w) / 2, 0, 0, 0};
	SDL_BlitSurface(txtSrf, &drawnRect, infoBtnSrf, &dstRect2);
	SDL_BlitSurface(infoBtnSrf, NULL, overlay, &rect);
	SDL_SetAlpha(infoBtnSrf, SDL_RLEACCEL, 0xFF);

	//SDL_BlitSurface(txtSrf, &drawnRect, overlay, &dstRect);
	SDL_FreeSurface(txtSrf);
}

std::string GameMenu::reduceWords(const std::string &sentence1, const std::string &sentence2) {
    // 1. Unir todas las palabras en un solo flujo manteniendo el orden original
    std::vector<std::string> allWords = Constant::splitChar(sentence1, ' ');
    std::vector<std::string> v2 = Constant::splitChar(sentence2, ' ');
    allWords.insert(allWords.end(), v2.begin(), v2.end());

    // 2. Contar frecuencias y registrar la primera aparicion de cada palabra
    std::map<std::string, int> counts;
    std::map<std::string, std::size_t> firstAppearance;
    
    for (std::size_t i = 0; i < allWords.size(); ++i) {
        const std::string &w = allWords[i];
        counts[w]++;
        if (firstAppearance.find(w) == firstAppearance.end()) {
            firstAppearance[w] = i;
        }
    }

    // 3. Pasar los datos unicos a un vector para poder ordenarlos
    std::vector<WordFreq> sortedWords;
    std::map<std::string, int>::iterator it;
    for (it = counts.begin(); it != counts.end(); ++it) {
        WordFreq wf = { it->first, it->second, firstAppearance[it->first] };
        sortedWords.push_back(wf);
    }

    // 4. Ordenar: mayor frecuencia primero
    std::sort(sortedWords.begin(), sortedWords.end());

    // 5. Construir la frase final respetando la logica de separadores
    std::string finalSentence;
    int lastWordHits = 0;

    for (std::size_t i = 0; i < sortedWords.size(); ++i) {
        const std::string &elem = sortedWords[i].word;
        
        // '/' si la anterior no se repetia, ' ' si se repetia
        std::string sep = (lastWordHits == 0) ? "/" : " ";
        finalSentence += finalSentence.empty() ? elem : sep + elem;

        // Si la palabra actual se repite (count > 1), marcamos hit
        lastWordHits = (sortedWords[i].count > 1) ? 1 : 0;
    }

	// CORRECCION: Forzar la primera letra a mayuscula si el texto no esta vacio
    if (!finalSentence.empty()) {
        finalSentence[0] = static_cast<char>(::toupper(static_cast<unsigned char>(finalSentence[0])));
    }

    return finalSentence;
}


void GameMenu::initAchievements(){
	const bool loadAchievement = getCfgLoader()->configMain[cfg::enableAchievements].valueBool;
	if (loadAchievement){
		Achievements::instance()->setHardcoreMode(getCfgLoader()->configMain[cfg::hardcoreRA].valueBool);
		const std::string user = getCfgLoader()->configMain[cfg::raUser].valueStr;
		const std::string pass = getCfgLoader()->configMain[cfg::raPass].valueStr;
		Achievements::instance()->login(user.c_str(), pass.c_str());
	}
}

/**
* se traduce el id del sistema, que debe corresponder a la lista de consolas definidas en #include <rc_consoles.h>
*/
int GameMenu::translateSystemAchievement(){
	vector<string> v = Constant::splitChar(getCfgLoader()->getCfgEmu()->system, '_');
	int system = 0;
	if (v.size() > 0){
		system = Constant::strToTipo<int>(v.at(0));
		return gsTogdGameid[system];
	}
	return 0;
}

/**
* se obtienen los id's de las traducciones del sistema de logros, que debe corresponder a la 
* lista de consolas definidas en #include <rc_consoles.h>
*/
bool GameMenu::cargarSystemAchievementTranslation(const std::string& nombreArchivo) {
    std::ifstream file(nombreArchivo.c_str());
    std::string line;
    bool seccionEncontrada = false;

    if (!file.is_open()) return false;

    while (std::getline(file, line)) {
        // Eliminar espacios en blanco al inicio/final si fuera necesario (opcional)
            
        // 1. Buscamos el inicio de la seccion
        if (line == "[SCREENSCRAPPER_TO_ACHIEVEMENTS]") {
            seccionEncontrada = true;
            continue; // Pasamos a la siguiente linea
        }

        // 2. Si ya estamos en la seccion correcta, procesamos los datos
        if (seccionEncontrada) {
            // Si encontramos otra seccion (empieza por [), dejamos de leer
            if (!line.empty() && line[0] == '[') {
                break; 
            }

            // Ignorar comentarios o lineas vacias
            if (line.empty() || line[0] == '#') {
                continue;
            }

            // 3. Extraer clave=valor
            std::size_t pos = line.find('=');
            if (pos != std::string::npos) {
                std::string keyStr = line.substr(0, pos);
                std::string valueStr = line.substr(pos + 1);

				int key = Constant::strToTipo<int>(keyStr);
                int value = Constant::strToTipo<int>(valueStr);

                gsTogdGameid[key] = value;
            }
        }
    }
    file.close();
    return seccionEncontrada;
}

/**
*
*/
void GameMenu::loadGameAchievements(unzippedFileInfo& unzipped){
	LOG_DEBUG("Unload achievements");
    // 1. Limpiar SIEMPRE antes de configurar nada nuevo
    Achievements::instance()->doUnload();

	LOG_DEBUG("Checking hardcore mode");
    // 2. Configurar el modo (Hardcore/Softcore)
    Achievements::instance()->setHardcoreMode(getCfgLoader()->configMain[cfg::hardcoreRA].valueBool);

	LOG_DEBUG("Getting libretro memory");
    // 3. Obtener punteros de memoria (Asegarate de que el Core ya esta cargado)
    uint8_t* w_data = (uint8_t*)retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
    std::size_t w_size = retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
    uint8_t* s_data = (uint8_t*)retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    std::size_t s_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);

	LOG_DEBUG("Setting memory sources");
    // 4. Pasar a la clase de logros
    Achievements::instance()->set_memory_sources(w_data, w_size, s_data, s_size);

	LOG_DEBUG("getting memory descriptors");
	// 4b. Pasar los descriptores de memoria del core (si los envio via SET_MEMORY_MAPS)
	{
		unsigned desc_count = 0;
		const struct retro_memory_descriptor* descs = get_core_memory_descriptors(&desc_count);
		/* Siempre actualizar si desc_count==0 sobreescribimos cualquier
		 * descriptor heredado de la carga anterior (defensa en profundidad
		 * frente a cores que no reemiten SET_MEMORY_MAPS entre juegos). */
		Achievements::instance()->set_core_descriptors(desc_count > 0 ? descs : NULL, desc_count);
	}

	LOG_DEBUG("Translating achievements");
    // 5. Cargar logica del juego
    int system = translateSystemAchievement();
    std::string pathToRom = unzipped.extractedPath.empty() ? unzipped.originalPath : unzipped.extractedPath;

	Achievements::instance()->setScreenFormat(this->overlay->format);
	LOG_DEBUG("Loading achievements from game");
    Achievements::instance()->load_game((uint8_t *)unzipped.memoryBuffer, unzipped.romsize, pathToRom, system, messagesAchievement);
	
}

std::string GameMenu::configButtonsJOY(){
    bool salir = false;
    string salida = "";
	const int TIMETOLIMITFRAME = (int)(1000 / 30.0);
	int mNumJoysticks = SDL_NumJoysticks();
	std::map<int, int>* mPrevAxisValues; //Almacena los valores de los ejes de cada joystick
	std::map<int, int>* mPrevHatValues; //Almacena los valores de las crucetas de cada joystick
	mPrevAxisValues = new std::map<int, int>[mNumJoysticks];
    mPrevHatValues = new std::map<int, int>[mNumJoysticks];

	int buttons = SDL_JoystickNumButtons(joystick->g_joysticks[0]);
    long delay = 0;
    unsigned long before = 0;
    //Posiciones de los botones calculadas en porcentaje respecto al alto y ancho de la imagen
    //t_posicion_precise imgButtonsRelScreen[] = {{0.3512,0.682,0,0},{0.3512,0.84,0,0},{0.295,0.76,0,0},{0.4075,0.76,0,0},
    //        {0.79375,0.616,0,0},{0.87625,0.496,0,0},{0.2225,0.194,0,0},{0.7775,0.194,0,0},{0.39375,0.512,0,0},{0.60875,0.512,0,0}};

    int tam = 14;
    int i=0;
    /*UIPicture obj;

    obj.setX(0);
    obj.setY(0);
    obj.setW(this->getWidth());
    obj.setH(this->getHeight());
    obj.loadImgFromFile(Constant::getAppDir() +  Constant::getFileSep() + "imgs" + Constant::getFileSep() + "xbox_360_controller-small.png");
    //Para que se guarde la relacion de aspecto
    obj.getImgGestor()->setBestfit(false);
    //Para redimensionar la imagen al contenido
    obj.getImgGestor()->setResize(true);*/

    do{
        //SDL_Event event;
        before = SDL_GetTicks();

        /*if (!obj.getImgDrawed()){
            //Limpiamos la pantalla
            clearScr(cBgScreen);
            //Dibujamos la imagen
            drawImgObj(&obj);
            //Obtenemos las variables que indican la posicion de la imagen una vez que
            //ha sido pintada por pantalla
            int imgX = obj.getImgGestor()->getImgLocationRelScreen().x;
            int imgY = obj.getImgGestor()->getImgLocationRelScreen().y;
            int imgW = obj.getImgGestor()->getImgLocationRelScreen().w;
            int imgh = obj.getImgGestor()->getImgLocationRelScreen().h;
            double relacionAncho =  obj.getImgGestor()->getImgOrigWidth() > 1 ? this->getWidth() / (double) obj.getImgGestor()->getImgOrigWidth()  : 0.2;
            double relacionAlto =  obj.getImgGestor()->getImgOrigHeight() > 1 ? this->getHeight() / (double) obj.getImgGestor()->getImgOrigHeight()  : 0.2;
            //Marcamos la posicion del boton que hay que pulsar
            pintarCirculo(imgW * imgButtonsRelScreen[i].x + imgX, imgh * imgButtonsRelScreen[i].y + imgY, 40 * (relacionAncho < relacionAlto ? relacionAncho : relacionAlto), cRojo);
//            pintarFillCircle(overlay,
//                             imgW * imgButtonsRelScreen[i].x + imgX,
//                             imgh * imgButtonsRelScreen[i].y + imgY,
//                             40 * relacionAncho,
//                             SDL_MapRGB(overlay->format, 255,0,0));

            //Dibujamos el texto de la accion
            drawTextCent(JoystickButtonsMSG[i], 0, 20, true, false, cBlanco);
            cachearObjeto(&obj);
        } else {
            cachearObjeto(&obj);
        }*/
		
		SDL_FillRect(this->overlay, NULL, Constant::colors[clBackground].color);
		Fonts::drawTextCent(this->overlay, Fonts::getFont(Fonts::FONTSMALL), FRONTEND_BTN_TXT[i].c_str(), 0, 20, true, false, Constant::colors[clWhite].sdlColor, 0);
        salviaFlip(this->gameScreen);
		/*
        while( SDL_PollEvent( &event ) ){
             switch( event.type ){
                case SDL_QUIT:
                    salir = true;
                    break;
                case SDL_KEYDOWN: // PC buttons
                    if (event.key.keysym.sym == SDLK_ESCAPE){
                        salir = true;
                    }
                    break;
                case SDL_JOYBUTTONDOWN :
					joystick->buttonsMapperFrontend.buttons[event.jbutton.button] = JoyButtonsVal[i];
                    i++;
                    break;
                case SDL_JOYHATMOTION:
					if (event.jhat.value != 0){ //Solo en el momento del joydown
						if (event.jhat.value & SDL_HAT_UP){
							joystick->buttonsMapperFrontend.hats[event.jhat.value & SDL_HAT_UP] = JoyButtonsVal[i];
						} else if (event.jhat.value & SDL_HAT_DOWN){
							joystick->buttonsMapperFrontend.hats[event.jhat.value & SDL_HAT_DOWN] = JoyButtonsVal[i];
						} else if (event.jhat.value & SDL_HAT_LEFT){
							joystick->buttonsMapperFrontend.hats[event.jhat.value & SDL_HAT_LEFT] = JoyButtonsVal[i];
						} else if (event.jhat.value & SDL_HAT_RIGHT){
							joystick->buttonsMapperFrontend.hats[event.jhat.value & SDL_HAT_RIGHT] = JoyButtonsVal[i];
						}
                        i++;
                    }
                    break;
                case SDL_JOYAXISMOTION:
                    //int normValue;
                    if((abs(event.jaxis.value) > DEADZONE) != (abs(mPrevAxisValues[event.jaxis.which][event.jaxis.axis]) > DEADZONE)){
						if (abs(event.jaxis.value) > DEADZONE) {
							// 0 si es negativo (Izquierda/Arriba), 1 si es positivo (Derecha/Abajo)
							int isPositive = (event.jaxis.value > 0);
							int buttonIdx = (event.jaxis.axis * 2) + isPositive;

							LOG_DEBUG("Eje: %d, Valor: %d -> Boton Virtual: %d", 
									   event.jaxis.axis, event.jaxis.value, buttonIdx);

							joystick->buttonsMapperFrontend.axis[buttonIdx] = JoyButtonsVal[i++];
						} else {
							// CENTRO: Opcionalmente manejar el reposo aqui si es necesario
						}
                    }
                    mPrevAxisValues[event.jaxis.which][event.jaxis.axis] = event.jaxis.value;
                    break;
             }
        }*/

		//buttons + 4 -> sumando las 4 crucetas
        if (i == tam || i >= buttons + 4){
            salir = true;
        }

        delay = before - SDL_GetTicks() + TIMETOLIMITFRAME;
        if(delay > 0) SDL_Delay(delay);
    } while (!salir);

    //joystick->saveButtonsFrontend(Constant::getAppDir() + Constant::getFileSep() + "joystick.ini");
    return salida;
}

bool GameMenu::isDebug(){
	bool debug;
	getCfgLoader()->configMain[cfg::debug].getPropValue(debug);
    return debug;
}

void GameMenu::setCfgLoader(CfgLoader *cfgLoader){
    this->cfgLoader = cfgLoader;
}

CfgLoader * GameMenu::getCfgLoader(){
	return this->cfgLoader;
}

void GameMenu::drawFilters(ListMenu &listMenu){
	if (configMenus->menuGameFilter == NULL)
		return;

	int x = menuTextAreas[SYNOPSIS].getX() + listMenu.marginX;
	int y = menuImages[SNAP].getY();
	int w = menuTextAreas[SYNOPSIS].getW() - 2*listMenu.marginX;
	std::string val;
	TTF_Font *fontbig = Fonts::getFont(Fonts::FONTBIG);
	SDL_Color lineTextColor;
	const int sw_h = face_h_big - 2;
	const int sw_w = sw_h * 2;
	auto opciones = configMenus->menuGameFilter->opciones;
	const SDL_Color &black = Constant::colors[clBlack].sdlColor;
	const SDL_Color &white = Constant::colors[clWhite].sdlColor;
	const SDL_Color &menuBars = Constant::colors[clMenuBars].sdlColor;
	SDL_Rect rectElem = {x, y, w, face_h_big};
	
	if (filterAlphaRec == NULL || filterAlphaRec->w != rectElem.w || filterAlphaRec->h != rectElem.h){
		if (filterAlphaRec != NULL){
			SDL_FreeSurface(filterAlphaRec);
		}
		Image::createRectAlphaFilled(filterAlphaRec, rectElem, overlay->format, clBkgMenu, true);
	}

	JFY_TYPE justifyCenter(JFY_CENTER, w);

	std::string filterTitle = Constant::string_format(LanguageManager::instance()->get("menu.filter.number"), listMenu.filteredGames.size());
	SDL_Rect fillHeaderRect = {x, y, w, face_h_big + 3};
	fastline(this->overlay, x, y + face_h_big + 3, x + w, y + face_h_big + 3, menuBars);
	Fonts::drawTextTransparent(overlay, fontbig, filterTitle.c_str(), x, y, Constant::colors[clWhite].sdlColor, 0, justifyCenter);
	y += face_h_big + 7;

	for (int i=0; i < (int)opciones.size(); i++){
		if (i == configMenus->menuGameFilter->seleccionado){
			rectElem.y = y + i * (face_h_big + 3);
			if (filterAlphaRec)
				SDL_BlitSurface(filterAlphaRec, NULL, overlay, &rectElem);
			lineTextColor = black;
		} else {
			lineTextColor = white;
		}

		SDL_Rect dimLeft = Fonts::drawTextTransparent(overlay, fontbig, opciones[i]->titulo.getStr().c_str(), x, y + i * (face_h_big + 3), lineTextColor, 0);
		const int leftTxtDim = dimLeft.w + 3;
		JFY_TYPE justifyHelper(JFY_RIGHT, w - leftTxtDim);

		if (opciones[i]->tipo == OPC_LISTA_REF){
			OpcionListaRef* l = reinterpret_cast<OpcionListaRef*>(opciones[i]);
			if (l == NULL) continue;

			int size = (int)(*l->items).size();
			int idx = *l->indice;

			if (idx <= -1){
				val = LanguageManager::instance()->get("menu.filter.all");
			} else if (idx < size){
				val = (*l->items).at(idx);
				//Lamentablemente la informacion de los anyos de mame no esta bien especificada.
				//revisar mameparser.h -> convertYear si se quiere saber como se clasifican los anyos con el simbolo ?
				if (val.length() == 2){
					if (val == "20"){
						val = "2000's";
					} else {
						val = "19" + val + "'s";
					}
				} else if (val == "9999"){
					val = LanguageManager::instance()->get("menu.filter.unknown");
				}
			} else {
				val = "-";
			}
			SDL_Rect dimRight = Fonts::drawTextTransparent(overlay, fontbig, val.c_str(), x + leftTxtDim, y + i * (face_h_big + 3), lineTextColor, 0, justifyHelper);

		} else if (opciones[i]->tipo == OPC_BOOLEANA){
			OpcionBool* b = reinterpret_cast<OpcionBool*>(opciones[i]);
			if (b == NULL) continue;

			SDL_Rect baseRect = {
				(Sint16)(x + leftTxtDim + justifyHelper.getJustification(sw_w)),
				(Sint16)(y + i * (face_h_big + 3) + 1),
				(Uint16)sw_w,
				(Uint16)sw_h
			};

			Icons::getInstance().drawBooleanSwitch(*b->valor, baseRect, overlay);
		}
	}
}

/**
*
*/
void GameMenu::showScrapProcess(ListMenu &listMenu){
	TTF_Font *fontsmall = Fonts::getFont(Fonts::FONTSMALL);
    const int halfWidth = overlay->w / 2;
	const SDL_Color &textColor = Constant::colors[clWhite].sdlColor;

	if (Scrapper::isScrapping()){
		std::string str = "Scrapping: " + Constant::TipoToStr(Scrapper::g_status.procesados) + "/" + Constant::TipoToStr(Scrapper::g_status.total); 
		if (Scrapper::g_status.remainingMedia > 0){
			str += " - " + LanguageManager::instance()->get("msg.download.media") + " " + Constant::TipoToStr(Scrapper::g_status.remainingMedia);
		}
		std::string str2 = std::string(Scrapper::g_status.emuActual) + " - " + std::string(Scrapper::g_status.juegoActual);
		Fonts::drawTextTransparent(overlay, fontsmall, str.c_str(), halfWidth + halfWidth / 4, face_h_small < listMenu.marginY ? (listMenu.marginY - face_h_small) / 2 - face_h_small / 2 : 0 , textColor, 0);
		Fonts::drawTextTransparent(overlay, fontsmall, str2.c_str(), halfWidth + halfWidth / 4, face_h_small < listMenu.marginY ? (listMenu.marginY - face_h_small) / 2 + face_h_small / 2: 0 , textColor, 0);
	}

	if (Scrapper::g_status.abortType == ABORT_LIMIT_CUOTA){
		showSystemMessage(LanguageManager::instance()->get("msg.scrap.abort.cuota"), 3000);
		Scrapper::g_status.abortType = ABORT_NONE;
	} else if (Scrapper::g_status.abortType == ABORT_SCRAP_END){
		configMenus->stopScrapping(NULL);
		Scrapper::g_status.abortType = ABORT_NONE;
	}
}

void GameMenu::showUpdateDbProcess(ListMenu &listMenu){
	TTF_Font *fontsmall = Fonts::getFont(Fonts::FONTSMALL);
    const int halfWidth = overlay->w / 2;
	const SDL_Color &textColor = Constant::colors[clWhite].sdlColor;

	if (DbUpdater::isUpdating()){
		std::string str = LanguageManager::instance()->get("menu.updatedb.updating") + ": " + Constant::TipoToStr(DbUpdater::g_status.procesados) + "/" + Constant::TipoToStr(DbUpdater::g_status.total); 
		std::string str2 = std::string(DbUpdater::g_status.emuActual);

		Fonts::drawTextTransparent(overlay, fontsmall, str.c_str(), halfWidth + halfWidth / 4, face_h_small < listMenu.marginY ? (listMenu.marginY - face_h_small) / 2 - face_h_small / 2 : 0 , textColor, 0);
		Fonts::drawTextTransparent(overlay, fontsmall, str2.c_str(), halfWidth + halfWidth / 4, face_h_small < listMenu.marginY ? (listMenu.marginY - face_h_small) / 2 + face_h_small / 2: 0 , textColor, 0);
	}
}

/**
 * 
 */
void GameMenu::showMessage(string msg){
	if (msg.empty()) return;

    int startGray = 240;
    static const int bkg = SDL_MapRGB(this->overlay->format, startGray, startGray, startGray);
    TTF_Font *fontsmall = Fonts::getFont(Fonts::FONTSMALL);
    
    int rw = Fonts::getSize(Fonts::FONTSMALL, msg) + 5; 
    int rh = face_h_small * 2;
    int rx = (this->overlay->w - rw) / 2;
    int ry = (this->overlay->h - rh) / 2 + face_h_small / 2;

	SDL_Rect rect = {rx, ry, rw, rh};
    SDL_FillRect(this->overlay, &rect, bkg);
    
    const int step = 40;
    for (int i=1; i < 5; i++){
        int fadingBkg = SDL_MapRGB(this->overlay->format, startGray - i*step, startGray - i*step, startGray - i*step);
		//drawing_mode(DRAW_MODE_TRANS, this->overlay, rx, ry);
		rectangleColor(this->overlay, rx - i, ry - i, rx + rw + i, ry + rh + i, fadingBkg);
    }

    //drawing_mode(DRAW_MODE_SOLID, this->overlay, rx, ry);
	Fonts::drawTextCent(overlay, fontsmall, msg.c_str(), 
		this->overlay->w / 2, this->overlay->h / 2, true, true, Constant::colors[clBlack].sdlColor, -1);
}

/**
 * 
 */
void GameMenu::loadEmuCfg(ListMenu &menuData){
	dirutil dir;
	TTF_Font *fontsmall = Fonts::getFont(Fonts::FONTSMALL);
	const int& cblack = Constant::colors[clBlack].color;
	const SDL_Color& white = Constant::colors[clWhite].sdlColor;
	const ConfigEmu *emu = cfgLoader->getCfgEmu();
	const string mapfilepath = dirutil::getPathPrefix(emu->assets + Constant::getFileSep() + emu->map_file);
	const std::string relativePath = menuData.listDir.getRelativePath();
	std::string dirToScan = dirutil::getPathPrefix(emu->rom_directory, CfgLoader::configMain[cfg::roms_path].valueStr);
	if (!relativePath.empty()){
		dirToScan.append(Constant::getFileSep() + relativePath);
	}
    vector<unique_ptr<FileProps>> files;
	string extFilter = " " + emu->rom_extension;
	extFilter = Constant::replaceAll(extFilter, " ", ".");

    if (cfgLoader->emulators.size() == 0){
		return;
    }

	if ((std::size_t)cfgLoader->emuCfgPos >= cfgLoader->emulators.size()){
        cfgLoader->emuCfgPos = 0;
    } 

    if (emu->use_rom_file && !emu->map_file.empty() && dirutil::fileExists(mapfilepath.c_str())){
        menuData.mapFileToList(*emu);
    } else if (!emu->rom_directory.empty()){
		//Continuamos para escanear el sistema de ficheros y crear la base de datos si aplica
		LOG_DEBUG("Listing directory: %s", dirToScan.c_str());
		if (emu->menu_directory_recursive || emu->use_rom_file){
			dir.listFilesRecursive(dirToScan.c_str(), files, extFilter, "", true, emu->use_rom_file, false);
		} else {
			dir.listFiles(dirToScan.c_str(), files, extFilter, "", emu->menu_show_directories, false, false);
		}
        menuData.filesToList(files, *emu);
        files.clear();
    } else {
		menuData.clear();
	}
	loadResources(menuData);
}

void GameMenu::loadResources(ListMenu &menuData){
	const ConfigEmu *emu = cfgLoader->getCfgEmu();

	//Se cargan las imagenes
	const std::string assetsDir = getAssetsDir(*emu);
	const std::string packetAssetsFile = dirutil::getPathPrefix(assetsDir + Constant::getFileSep() + SCRAPPING_DAT);

	if (dirutil::fileExists(packetAssetsFile.c_str())){
		filePackage.Load(packetAssetsFile.c_str());
	} else {
		//Sin esto seguiria cargado el del sistema anterior
		filePackage.Clear();
	}

	if (packetAssetsFile != lastPackagePath){
		//Despues de cambiar el paquete, para que el worker no pueda volver a leer del anterior
		lastPackagePath = packetAssetsFile;
		invalidateAssets();
	}
	//else {
	//	filePackage.Pack(dir.getPathPrefix(emu->assets), packetAssetsFile.c_str());
	//	LOG_DEBUG("Creating assets in %s\n", emu->assets.c_str());
	//}
	loadBgImageAndTitleEmu();	

	//Resize the menus if we are showing the navigation bar
	bool showNavBar = !menuData.listZipped.pathInZip.empty() || !menuData.listZipped.file.empty() || !menuData.listDir.getRelativePath().empty();
	menuData.resizeMarginTop(showNavBar ? face_h_big : 0, overlay->h);
}

/**
* Al cambiar de sistema se olvidan las imagenes y la sinopsis cargadas y los intentos fallidos.
* El worker identifica cada asset por su ruta relativa (snap\juego.png), que es la misma en todos
* los sistemas: sin esto, un juego con el mismo nombre conservaria los del sistema anterior.
*/
void GameMenu::invalidateAssets(){
	m_menuAssetLoader.cancel();

	for (auto it = menuImages.begin(); it != menuImages.end(); ++it) {
		Image& image = it->second;
		EnterCriticalSection(image.m_objCS);
		image.closeImage();
		image.clearAttempts();
		LeaveCriticalSection(image.m_objCS);
	}

	auto itSyn = menuTextAreas.find(SYNOPSIS);
	if (itSyn != menuTextAreas.end()){
		TextArea& synopsis = itSyn->second;
		EnterCriticalSection(synopsis.m_objCS);
		synopsis.clear();
		synopsis.setFilepath("");
		synopsis.clearAttempts();
		LeaveCriticalSection(synopsis.m_objCS);
	}
	fsImage.closeImage();
}

void GameMenu::loadBgImageAndTitleEmu(){
	ConfigEmu *emu = cfgLoader->getCfgEmu();
	const std::string assetsDir = getAssetsDir(*emu);
	dirutil dir;

	//Se carga la imagen del emulador que va en el titulo
	std::string titleEmuImg = dir.getPathPrefix(assetsDir + Constant::getFileSep() + TITLE_EMU_FILENAME);
	if (dir.fileExists(titleEmuImg.c_str())){
		if (title_image.getFilepath() != titleEmuImg)
			title_image.loadImage(titleEmuImg, NULL);
	} else {
		title_image.closeImage();
	}

	//Loading the background image if exists
	loadBgImage();
}

string GameMenu::getAssetsDir(const ConfigEmu &emu){
	return emu.title_bkg_assets.empty() ? emu.assets : emu.title_bkg_assets;
}

/**
 * 
 */
string GameMenu::encloseWithCharIfSpaces(string str, string encloseChar){
    str = Constant::Trim(str);
    return str.find(" ") != string::npos ? encloseChar + str + encloseChar : str;
}

/**
 * 
 */
vector<string> GameMenu::launchProgram(const std::string& fullPathRom){
    dirutil dir;
    vector<string> commands;
	Launcher launcher;

    if (cfgLoader->emulators.size() <= (std::size_t)cfgLoader->emuCfgPos)
        return commands;

	ConfigEmu* emu = cfgLoader->getCfgEmu();
	const std::string pathExecutable = dirutil::getPathPrefix(emu->executable, dirutil::getPathPrefix(emu->directory));
	//Setting the executable if needed to launch a different emulator than the current one
	commands.emplace_back(pathExecutable);

	#ifdef _XBOX
		//A la xbox le da igual si el path tiene espacios
		commands.emplace_back(fullPathRom);
	#else
		commands.emplace_back(encloseWithCharIfSpaces(fullPathRom, "\"")); 
	#endif

	#ifdef LIBRETRO_DYNAMIC
	/* Si el core tiene DLL (cores\<Core>.dll) se carga aqui mismo, sin
	 * relanzar, y el juego lo carga quien nos llama, como cualquier juego del
	 * core actual (ver switchDynamicCore en salvia.cpp). La DLL se recarga en
	 * CADA juego, tambien si es la del core que ya esta cargado: el core empieza
	 * siempre como recien arrancado (variables globales y estaticas a su valor
	 * inicial), como cuando cada core era un ejecutable y RELOAD_CORE lo
	 * relanzaba. Sin DLL, su ejecutable de siempre (abajo): asi conviven cores
	 * en DLL y cores que todavia no lo estan (los de Direct3D, de momento).
	 *
	 * PARA REVERTIRLO (recargar solo al cambiar de core y reutilizar la DLL
	 * entre juegos del mismo core):
	 *  1. Aqui, quitar este bloque y llamar a switchDynamicCore solo dentro del
	 *     if de abajo, antes del LOG_DEBUG:
	 *         if (!emuCanLaunchGame()){
	 *             #ifdef LIBRETRO_DYNAMIC
	 *             if (switchDynamicCore(dirutil::getFileNameNoExt(emu->executable))){
	 *                 return commands;
	 *             }
	 *             #endif
	 *             LOG_DEBUG(...); this->running = !launcher.launch(commands);
	 *         }
	 *  2. En switchDynamicCore (salvia.cpp), volver a poner al principio:
	 *         if (CoreDll::isLoaded() && CoreDll::name() == core) return true;
	 *  3. En CoreDll::load (libretro_dynamic.cpp), volver a poner antes del
	 *     unload():
	 *         if (coreName == g_coreName) return true;
	 * Con eso, cannonball y prboom (los de RELOAD_CORE) volverian a arrancar
	 * su segundo juego sobre el estado que dejo el primero. */
	if (switchDynamicCore(dirutil::getFileNameNoExt(emu->executable))){
		return commands;
	}
	#endif

	//Comprobamos si hay que lanzar el emulador correspondiente
	if (!emuCanLaunchGame()){
		LOG_DEBUG("Launching %s %s\n", emu->executable.c_str(), fullPathRom.c_str());
		this->running = !launcher.launch(commands);
	} 
	// Si llegamos aqui, tenemos que lanzar la rom en el propio ejecutable porque el soporte es correcto para esta rom
	return commands;
}

/**
* Comprueba si el emulador para ejecutar el juego es el que hay cargado actualmente.
* Hay algunos cores que no se desinicializan correctamente e implica mucha investigacion
* portearlos. Para esos casos (ej: PRBOOM), se define el preprocesador RELOAD_CORE, para que
* haga un reinicio de todo el frontend. Esto tiene sus desventajas, pero es la forma mas limpia
* de mantenerse actualizado upstream con el git de algunos cores
*
* Devuelve true si se puede abrir el juego con el core actual
* Devuelve false si hay que cargar otro core
*/
bool GameMenu::emuCanLaunchGame(){
#ifndef RELOAD_CORE
	ConfigEmu* emu = cfgLoader->getCfgEmu();
	const std::string execActual = Constant::getAppExecutable();
	return emu->executable.find(execActual) != string::npos;
#else
	return false;
#endif
}

/**
* To list the contents of a zip file and be able to load a rom, the name of the zip file
* should begin with a character "@"
*/
FILE_STATUS GameMenu::listableZip(ListMenu &listMenu, FILE_NAVIGATION nav, std::string filename){
	dirutil dir;
	ConfigEmu emu = *cfgLoader->getCfgEmu();
	FILE_STATUS ret = FS_NOZIP_TO_LIST;
	string romFile;
	string romFileName;

	romFile = filename;
	romFileName = dir.getFileName(filename);

	bool selectedListableZip = !romFile.empty() && !romFileName.empty() && romFileName[0] == '@' && nav == FS_ZIP_CD;

	if ( selectedListableZip || !listMenu.listZipped.getInternalDir().empty() || !listMenu.listZipped.file.empty()){
		//Try to list the contents of the directory
		if (selectedListableZip){
			if (!emu.menu_directory_recursive){
				listMenu.listZipped.dir = emu.use_rom_directory ? dirutil::getPathPrefix(emu.rom_directory, CfgLoader::configMain[cfg::roms_path].valueStr) + string(Constant::tempFileSep) : "";
				listMenu.listZipped.file = emu.use_extension ? dir.getFileName(romFile) : dir.getFileNameNoExt(romFile);
			} else {
				listMenu.listZipped.dir = emu.use_rom_directory ? dir.getFolder(romFile) + Constant::getFileSep() : "";
				listMenu.listZipped.file = emu.use_extension ? dir.getFileName(romFile) : dir.getFileNameNoExt(romFile);
			}
		} 
		std::string romzip = listMenu.listZipped.dir + listMenu.listZipped.file;

		// Abrir el ZIP
		ZipBrowser zb;
		if (!zb.Open(romzip)){
			LOG_ERROR("Error: Zip file could not be opened: %s", romzip.c_str());
			return ret;
		}
		LOG_DEBUG("Zip file opened: %s", romzip.c_str());
		
		std::string internalPath = listMenu.listZipped.getInternalDir();
		if (!selectedListableZip && nav == FS_ZIP_CD){
			internalPath += romFile;
		} 

		ZipBrowser::PathType pathType = zb.GetPathType(internalPath);

		if (pathType == ZipBrowser::PATH_DIR){
			//internalPath += Constant::getFileSep();
			listMenu.listZipped.entries = zb.ListDirectory(internalPath);
			if (!listMenu.listZipped.entries.empty()){
				listMenu.clear();
				listMenu.zippedToList(Constant::strToTipo<int>(emu.system));
				//Solo actualizamos el path interno si es un directorio
				if (nav == FS_ZIP_CD && romFileName[0] != '@' && (selectedListableZip || !romFile.empty())){
					listMenu.listZipped.cd(romFileName);
				}
			}
			ret = FS_ZIP_NAVIGATION;
		} else if (pathType == ZipBrowser::PATH_FILE){
			// Extracting the file. We try to extract the file as is, with it's original name, but it can cause filesystem
			// issues due to illegal characters. In order to address that, first we try the original name. If it was 
			// unsuccesfull, we try removing those illegal characters. If after all, we have another error, we try to generate
			// a MD5 hash and extract it with that name.
			// We are on the need to generate a unique name to don't affect to the sram file save, since the name is used to 
			// store the information and therefore, we will lose the data after loading a different game

			std::string extractionPath = Constant::getTmpDir() + Constant::getFileSep() + dir.getFileName(internalPath);
			//First try. Extract the current internal name file
			ret = extractFileFromZip(internalPath, extractionPath, zb, listMenu);
			
			if (ret != FS_ZIP_FILE_EXTRACTED){
				//Error Extract the file trying to remove some special characters
				LOG_ERROR("Error extracting %s Trying to delete special chars...", extractionPath.c_str());
				extractionPath = Constant::getTmpDir() + Constant::getFileSep() + dir.getFileName(Constant::checkPath(internalPath));
				ret = extractFileFromZip(internalPath, extractionPath, zb, listMenu);
			}

			if (ret != FS_ZIP_FILE_EXTRACTED){
				//Extract the file generating an md5 hash of the full filename path "\1 US - Q-Z\Sonic The Hedgehog 3 (USA).md"
				LOG_ERROR("Error extracting %s Trying to generate an md5 hash...", extractionPath.c_str());
				extractionPath = Constant::getTmpDir() + Constant::getFileSep() + Constant::GetMD5(internalPath) + dir.getExtension(internalPath);
				ret = extractFileFromZip(internalPath, extractionPath, zb, listMenu);
			}
			
			if (ret != FS_ZIP_FILE_EXTRACTED){
				LOG_ERROR("Unable to extract file");
			}
		} 
		zb.Close();
	}
	loadResources(listMenu);
	return ret;
}

FILE_STATUS GameMenu::listableDir(ListMenu &listMenu, FILE_NAVIGATION nav){
	dirutil dir;
	ConfigEmu emu = *cfgLoader->getCfgEmu();
	FILE_STATUS ret = FS_DIR_EMPTY;
	string romFile;
	std::string fileSelected;
	std::string rompath;

	//Cargamos el directorio base del core
	listMenu.listDir.dir = emu.use_rom_directory ? dirutil::getPathPrefix(emu.rom_directory, CfgLoader::configMain[cfg::roms_path].valueStr) : "";

	//Obtenemos el nombre del fichero o directorio a cargar
	if (listMenu.curPos >= 0 && (std::size_t)listMenu.curPos < listMenu.filteredGames.size()){
		auto game = listMenu.filteredGames.at(listMenu.curPos);
		romFile = game->longFileName;
	}

	if (nav == FS_DIR_CD){
		if (!emu.use_rom_file){
			if (!emu.menu_directory_recursive){
				string tmpPath = dir.getPathPrefix(listMenu.listDir.getRelativePath(), listMenu.listDir.dir);
				romFile = dir.getPathPrefix(romFile, tmpPath);
			}
		}

		if (dir.isDir(romFile.c_str())){
			listMenu.listDir.addRelativePath(dir.getLastFolderOrFilename(romFile));
		} else if (!emu.menu_directory_recursive){
			fileSelected = emu.use_extension ? dir.getFileName(romFile) : dir.getFileNameNoExt(romFile);
		} else {
			fileSelected = romFile;
		}
	}

	rompath = dir.getPathPrefix(listMenu.listDir.getRelativePath(), listMenu.listDir.dir);
	LOG_DEBUG("dir: %s, file: %s", rompath.c_str(), fileSelected.c_str());
	
	if (fileSelected.empty() && dir.isDir(rompath.c_str())){
		if (emu.use_rom_file){
			//Obteniendo los resultados filtrados de la base de datos
			listMenu.applyDbFilter(emu);
			listMenu.resetIndexPos();
		} else if (!emu.menu_directory_recursive) {
			//Obteniendo los resultados del propio filesystem
			vector<unique_ptr<FileProps>> files;
			string extFilter = " " + emu.rom_extension;
			extFilter = Constant::replaceAll(extFilter, " ", ".");
			dir.listFiles(rompath.c_str(), files, extFilter, "", emu.menu_show_directories, false, false);
			listMenu.filesToList(files, emu);
		}
		ret = FS_DIR_NAVIGATION;
	} else {
		listMenu.listDir.file = fileSelected;
		ret = FS_DIR_ISFILE;
	}
	loadResources(listMenu);
	return ret;
}

/**
* Extracts a compressed file from the zip file, and sets it's filepath on "listMenu.listZipped.extractedFile" variable. 
* Returns FS_ZIP_FILE_EXTRACTED on success or FS_ZIP_EXTRACT_ERROR on failure
*/

FILE_STATUS GameMenu::extractFileFromZip(const std::string& internalPath, const std::string& extractionPath, ZipBrowser& zb, ListMenu &listMenu){
	LOG_DEBUG("extrayendo %s...", internalPath.c_str());
	LOG_DEBUG("...en %s", extractionPath.c_str());
	if (zb.ExtractFile(internalPath, extractionPath)){
		//Establecemos cual es el nombre del fichero extraido en el filesystem
		listMenu.listZipped.extractedFile = extractionPath;
		return FS_ZIP_FILE_EXTRACTED;
	} else {
		return FS_ZIP_EXTRACT_ERROR;
	}
}

bool GameMenu::updateFps(){
	if (!*this->mustUpdateFps)
		return false;

	const uint32_t currentTick = SDL_GetTicks();
	const bool firstInit       = (fpsSurface == NULL);
	const bool shouldUpdateFps = (currentTick - lastFpsUpdate >= 500) || firstInit;
	const bool shouldUpdateMem = (currentTick - lastMemUpdate >= 5000) || firstInit;

	// 1. Actualizacion de contadores internos
	this->sync->update_fps_counter(shouldUpdateFps, currentTick);

	static char lastMemText[64] = {0};
	bool needRebuild = firstInit;

	// 2. Logica para FPS y CPU (cada 500ms)
	if (shouldUpdateFps) {
		this->sync->sample_cpu_utilization();

		char newCpuText[64];
		char newFpsText[64];
		_snprintf(newCpuText, sizeof(newCpuText), CPU_FORMAT, this->sync->utilization);
		newCpuText[sizeof(newCpuText) - 1] = '\0';
		_snprintf(newFpsText, sizeof(newFpsText), FPS_FORMAT, this->sync->g_actualFps);
		newFpsText[sizeof(newFpsText) - 1] = '\0';

		if (strcmp(newCpuText, this->sync->cpuText) != 0) {
			strcpy(this->sync->cpuText, newCpuText);
			needRebuild = true;
		}
		if (strcmp(newFpsText, this->sync->fpsText) != 0) {
			strcpy(this->sync->fpsText, newFpsText);
			needRebuild = true;
		}

		lastFpsUpdate = currentTick;
	}

	// 3. Logica para MEMORIA (cada 5000ms)
	if (shouldUpdateMem) {
		uint64_t availMB = 0;
		uint32_t totalPercent = 0;
#ifdef _XBOX
		MEMORYSTATUS ms;
		ms.dwLength = sizeof(ms);
		GlobalMemoryStatus(&ms);
		availMB = ms.dwAvailPhys / (1024u * 1024u);
		if (ms.dwTotalPhys > 0) {
			totalPercent = (uint32_t)(((uint64_t)(ms.dwTotalPhys - ms.dwAvailPhys) * 100u) / ms.dwTotalPhys);
		}
#else
		MEMORYSTATUSEX ms;
		ms.dwLength = sizeof(ms);
		GlobalMemoryStatusEx(&ms);
		availMB = ms.ullAvailPhys / (1024ULL * 1024ULL);
		totalPercent = ms.dwMemoryLoad;
#endif
		char newMemText[64];
		if (availMB >= 1024) {
			_snprintf(newMemText, sizeof(newMemText), "MEM: %u%% (%.2fGB Free)",
				(unsigned)totalPercent, (double)availMB / 1024.0);
		} else {
			_snprintf(newMemText, sizeof(newMemText), "MEM: %u%% (%uMB Free)",
				(unsigned)totalPercent, (unsigned)availMB);
		}
		newMemText[sizeof(newMemText) - 1] = '\0';

		if (strcmp(newMemText, lastMemText) != 0) {
			strcpy(lastMemText, newMemText);
			needRebuild = true;
		}

		lastMemUpdate = currentTick;
	}

	// 4. Composicion en una unica superficie 32bpp con el formato del overlay
	// (evita 3 SDL_FillRect + 3 conversiones 8bpp->32bpp en cada frame y
	// elimina los restos al encoger el texto de CPU/MEM).
	if (needRebuild) {
		TTF_Font *font = Fonts::getFont(Fonts::FONTSMALL);
		if (font) {
			const SDL_Color &fg = Constant::colors[clWhite].sdlColor;
			const SDL_Color &bg = Constant::colors[clBlack].sdlColor;

			SDL_Surface *memLine = Fonts::renderUtf8Shaded(font, lastMemText, fg, bg);
			SDL_Surface *cpuLine = Fonts::renderUtf8Shaded(font, this->sync->cpuText, fg, bg);
			SDL_Surface *fpsLine = Fonts::renderUtf8Shaded(font, this->sync->fpsText, fg, bg);

			int neededW = rectFps.w;
			if (memLine && memLine->w + 3 > neededW) neededW = memLine->w + 3;
			if (cpuLine && cpuLine->w > neededW)     neededW = cpuLine->w;
			if (fpsLine && fpsLine->w > neededW)     neededW = fpsLine->w;
			if (neededW > this->overlay->w)          neededW = this->overlay->w;

			const int statsH = rectFps.y + rectFps.h - 1;
			if (!fpsSurface || neededW > fpsSurface->w || statsH != fpsSurface->h) {
				int allocW = neededW;
				if (!fpsSurface) {
					const int estMemW = Fonts::getSize(font, "MEM: 100% (8888MB Free)") + 3;
					if (estMemW > allocW && estMemW <= this->overlay->w) allocW = estMemW;
				}
				if (fpsSurface) SDL_FreeSurface(fpsSurface);
				const SDL_PixelFormat *fmt = this->overlay->format;
				fpsSurface = SDL_CreateRGBSurface(SDL_SWSURFACE, allocW, statsH,
					fmt->BitsPerPixel, fmt->Rmask, fmt->Gmask, fmt->Bmask, fmt->Amask);
				if (fpsSurface) SDL_SetAlpha(fpsSurface, SDL_RLEACCEL, 0xFF);
			}

			if (fpsSurface) {
				// Fondo transparente: al blitear sin SDL_SRCALPHA borra restos previos
				SDL_FillRect(fpsSurface, NULL, 0);
				memset(fpsLineRects, 0, sizeof(fpsLineRects));

				const int statsX = this->overlay->w - fpsSurface->w;
				const int fpsLocalX = rectFps.x - statsX;

				if (memLine) {
					SDL_Rect dstMem = { (Sint16)(fpsSurface->w - memLine->w - 3), 0, fpsSurface->w, memLine->h };
					SDL_FillRect(fpsSurface, &dstMem, bkgTextFps);
					fpsLineRects[0] = dstMem;   // ya recortado a la superficie
					SDL_BlitSurface(memLine, NULL, fpsSurface, &dstMem);
				}
				if (cpuLine) {
					SDL_Rect dstCpu = { (Sint16)fpsLocalX, (Sint16)(rectFps.y - cpuLine->h - 1), fpsSurface->w, cpuLine->h };
					SDL_FillRect(fpsSurface, &dstCpu, bkgTextFps);
					fpsLineRects[1] = dstCpu;   // ya recortado a la superficie
					SDL_BlitSurface(cpuLine, NULL, fpsSurface, &dstCpu);
				}
		
				if (fpsLine) {
					SDL_Rect dstFps = { (Sint16)fpsLocalX, (Sint16)(rectFps.y - 1), fpsSurface->w, (Uint16)rectFps.h };
					SDL_FillRect(fpsSurface, &dstFps, bkgTextFps);
					fpsLineRects[2] = dstFps;   // ya recortado a la superficie
					SDL_BlitSurface(fpsLine, NULL, fpsSurface, &dstFps);
				}
			}

			if (memLine) SDL_FreeSurface(memLine);
			if (cpuLine) SDL_FreeSurface(cpuLine);
			if (fpsLine) SDL_FreeSurface(fpsLine);
		}
	}

	// 5. Dibujo: blit 32bpp->32bpp directo sobre el overlay
	if (fpsSurface) {
		const int statsX = this->overlay->w - fpsSurface->w;
		if (getEmuStatus() == EMU_STARTED) {
			// En juego el overlay no se redibuja y debajo esta la imagen del core:
			// se copia la superficie entera, y sus pixeles a 0 borran los restos.
			SDL_Rect dstStats = { (Sint16)statsX, 1, fpsSurface->w, fpsSurface->h };
			SDL_BlitSurface(fpsSurface, NULL, this->overlay, &dstStats);
		} else {
			// En los menus el fondo esta pintado en el propio overlay, que se
			// redibuja en cada frame: copiar los pixeles a 0 le abriria un hueco
			// negro.  Solo se copian las zonas con texto.  (Con SDL_SRCALPHA no
			// vale: SDL conserva el alfa del destino y sobre el fondo HLSL, con el
			// overlay a 0, el texto no se veria.)
			for (int i = 0; i < 3; i++) {
				if (fpsLineRects[i].w == 0 || fpsLineRects[i].h == 0) continue;
				SDL_Rect dstLine = { (Sint16)(statsX + fpsLineRects[i].x), (Sint16)(1 + fpsLineRects[i].y), 0, 0 };
				SDL_BlitSurface(fpsSurface, &fpsLineRects[i], this->overlay, &dstLine);
			}
		}
	}

	return shouldUpdateFps;
}

void GameMenu::processFrontendEvents(HOTKEYS_LIST hotkey, ListMenu &listMenu){

	//Actions to be processed or post-processed from a thread
	//First, check if the save should be made effective
	if (statesSram.saveContext.action_postponed.cycles == 0){
		std::string msg = statesSram.saveState();
		statesSram.saveContext.action_postponed.action = SAVE_NONE;
		statesSram.saveContext.action_postponed.cycles = -1;

		if (!msg.empty())
			showSystemMessage(msg, 3000);
	}

	/* Lo que publica el hilo de guardado, copiado con el mutex: el hilo escribe
	 * esos std::string desde otro hilo y leerlos sin el (como se hacia con
	 * savingMessage en cada frame) es una carrera que puede corromperlos.  Se
	 * copia dentro y se usa fuera, para no tener el mutex mientras se pinta. */
	std::string toast, guardando;
	float progresoGuardado;
	bool capturaGuardada;
	SDL_mutexP(statesSram.saveContext.g_saveQueue.saveMutex);
	toast.swap(statesSram.saveContext.g_saveQueue.toastMessage);   //se la lleva y la deja vacia
	capturaGuardada  = statesSram.saveContext.g_saveQueue.screenshotSaved;
	statesSram.saveContext.g_saveQueue.screenshotSaved = false;
	guardando        = statesSram.saveContext.g_saveQueue.savingMessage;
	progresoGuardado = statesSram.saveContext.g_saveQueue.savingProgress;
	SDL_mutexV(statesSram.saveContext.g_saveQueue.saveMutex);

	//Second, check if there is some save message from the thread
	if (!toast.empty())
		showSystemMessage(toast, 3000);

	//Thirdly, check if there is an screenshot saved
	if (capturaGuardada)
		configMenus->poblarPartidasGuardadas(getCfgLoader(), romPaths.rompath);

	//Finaly, show a savestate progress message
	showProgressMessage(guardando, progresoGuardado, 3000);

	// Procesamos hotkeys
	processHotkeys(hotkey, listMenu);
}

void GameMenu::processFrontendEventsAfter(){
	// Actualizamos el contador de media de fps
	updateFps();
	//Mostramos mensajes
	processMessages();
	//Mostramos mensajes de los logros
	processMessagesAchievements();
	//Actualizamos para detectar cuando soltamos un boton
	processKeyUp();
	if (isOnscreenKeybEnabled()){
		drawKeyboard(Fonts::getFont(Fonts::FONTSMALL), *keyb);
	}
}

void GameMenu::processKeyUp(){
	if (getEmuStatus() == EMU_STARTED) return;
	joystick->inputs.updateLastState();
}

/**
* Procesamos las hotkeys mientras el juego esta corriendo
*/
void GameMenu::processHotkeys(HOTKEYS_LIST hotkey, ListMenu &listMenu){
	if (getEmuStatus() != EMU_STARTED) return;

	#ifndef SALVIA_GPU_VIDEO
	int modeOk = true;
	int startingMode = *this->current_scaler_mode;
	struct retro_system_av_info av_info;
	retro_get_system_av_info(&av_info);
	const unsigned ancho_base = av_info.geometry.base_width;
	const unsigned alto_base = av_info.geometry.base_height;
	#endif

	std::string msgShader;
	ConfigEmu *emu = getCfgLoader()->getCfgEmu();

	std::string msg;

	switch (hotkey){
		case HK_RATIO:
			*this->current_ratio = (*this->current_ratio + 1) % TOTAL_VIDEO_RATIO;
			SDL_XBOX_SetDisplaySize(aspectRatioValues[*this->current_ratio]);
			showSystemMessage(aspectRatioStrings[*this->current_ratio], 3000);
			break;

		case HK_SHADER:
			#ifdef SALVIA_GPU_VIDEO
			{
				/* La lista de shaders es dinamica (assets\shaders): el tope del
				 * ciclado sale del registro, no de una constante.
				 *
				 * La hotkey cicla el ajuste EFECTIVO, con la MISMA precedencia
				 * que checkDisplayOptions: si el core tiene un override, mueve
				 * el override; si esta en Auto, mueve el shader global. Antes
				 * escribia siempre en el global y aplicaba sin mirar el
				 * override, asi que en un core con override los dos caminos se
				 * contradecian: la hotkey cambiaba la pantalla pero el menu
				 * general no, porque checkDisplayOptions seguia resolviendo al
				 * override. */
				ShaderRegistry* shaders = ShaderRegistry::instance();
				int totalShaders = shaders->count();
				if (totalShaders > 0){
					ConfigEmu* cfgEmu = getCfgLoader()->getCfgEmu();
					int next;

					if (cfgEmu != NULL && cfgEmu->shaderMode > 0){
						/* Override activo: el 0 del menu de overrides es "Auto",
						 * de ahi el +1 al guardarlo. */
						next = (cfgEmu->shaderMode - 1 + 1) % totalShaders;
						cfgEmu->shaderMode = next + 1;
					} else {
						*this->current_shader = (*this->current_shader + 1) % totalShaders;
						next = *this->current_shader;
					}

					XBOX_SelectEffect(next);
					/* Mantener sincronizado el ultimo valor aplicado: si no,
					 * checkDisplayOptions creeria que sigue el anterior. */
					cfgLoader->current_video_settings.filter = next;

					msgShader = LanguageManager::instance()->get("msg.filter") + " "
						+ shaders->displayName(next);
					showSystemMessage(msgShader, 3000);
				}
			}
			#else
				do {
					*this->current_scaler_mode = ((*this->current_scaler_mode + 1) % TOTAL_VIDEO_SCALE);

					const int dw = this->overlay->w;
					const int dh = this->overlay->h;
					bool cannotScale2x = (*current_scaler_mode == SCALE2X || *current_scaler_mode == SCALE_HQ2X_ALT //|| *current_scaler_mode == SCALE_HQ2X 
						|| *current_scaler_mode == SCALE_XBRZ_2X 
						|| *current_scaler_mode == SCALE_XBRZ_2X_TH) && ((int)ancho_base * 2 > dw || (int)alto_base * 2 > dh);
					bool cannotScale3x = (*current_scaler_mode == SCALE3X || *current_scaler_mode == SCALE3X_ADV 
						|| *current_scaler_mode == SCALE_HQ3X_ALT || *current_scaler_mode == SCALE_XBRZ_3X 
						|| *current_scaler_mode == SCALE_XBRZ_3X_TH) && ((int)ancho_base * 3 > dw || (int)alto_base * 3 > dh);
					bool cannotScale4x = (*current_scaler_mode == SCALE4X || *current_scaler_mode == SCALE4X_ADV 
						|| *current_scaler_mode == SCALE_XBRZ_4X) && ((int)ancho_base * 4 > dw || (int)alto_base * 4 > dh);

					#ifdef _XBOX
						//XBOX CPU can't handle this algorithm implementations at 60fps
						cannotScale2x = cannotScale2x || *current_scaler_mode == SCALE_XBRZ_2X  || *current_scaler_mode == SCALE_XBRZ_2X_TH || *current_scaler_mode == SCALE_HQ2X_ALT; //|| *current_scaler_mode == SCALE_HQ2X;
						cannotScale3x = cannotScale3x || *current_scaler_mode == SCALE_XBRZ_3X || *current_scaler_mode == SCALE_XBRZ_3X_TH || *current_scaler_mode == SCALE_HQ3X_ALT;
						cannotScale4x = cannotScale4x || *current_scaler_mode == SCALE_XBRZ_4X;
					#endif

					if (cannotScale2x || cannotScale3x || cannotScale4x || *current_scaler_mode == NO_VIDEO){
						modeOk = false;
					} else if (*this->current_integer_scale == false && (*current_scaler_mode == SCALE4X || *current_scaler_mode == SCALE3X 
								|| *current_scaler_mode == SCALE2X || *current_scaler_mode == SCALE1X)) {
						//Si queremos pantalla completa, no tiene sentido pasemos por un scalenx.
						modeOk = false;
					} else {
						modeOk = true;
					}
				} while(!modeOk && *current_scaler_mode != startingMode);

				LOG_INFO("scaler %d - %s\n", *current_scaler_mode, videoScaleStrings[*current_scaler_mode].c_str());

				selectScalerMode(*current_scaler_mode);
				SDL_FillRect(this->overlay, NULL, this->uBkgColor);
				showSystemMessage(videoScaleStrings[*current_scaler_mode], 3000);
			#endif
			break;
		case HK_EXIT_GAME:
			if (!Achievements::instance()->canPause()){
				showLangSystemMessage("msg.error.hardcore.pause", 3000);
				break;
			} 

			if (bg_screenshot){
				SDL_FreeSurface(bg_screenshot);
				bg_screenshot = NULL;
			}

			clonarPantallaOrTextura(gameScreen, 180);
			fillOverlay(clBackground);
			setEmuStatus(EMU_MENU);
			
			//Update assets now because they where freed by clearMenuImages to save memory
			loadBgImageAndTitleEmu();
			if (listMenu.curPos >= 0 && (std::size_t)listMenu.curPos < listMenu.filteredGames.size()){
				listMenu.updateAssets = true;
				drawSelectedGameAssets(listMenu, listMenu.filteredGames.at(listMenu.curPos));
			}

			if (listMenu.curPos >= 0 && listMenu.curPos < (int)listMenu.filteredGames.size())
					listMenu.updateGameTime(*cfgLoader->getCfgEmu(), listMenu.filteredGames[listMenu.curPos]->longFileName);
			break;
		case HK_VIEW_MENU:
			if (!Achievements::instance()->canPause()){
				showLangSystemMessage("msg.error.hardcore.pause", 3000);
				break;
			} 

			setEmuStatus(getEmuStatus() == EMU_MENU_OVERLAY ? getLastStatus() : EMU_MENU_OVERLAY);
			if (bg_screenshot){
				SDL_FreeSurface(bg_screenshot);
				bg_screenshot = NULL;
			}

			if (getEmuStatus() == EMU_MENU_OVERLAY && overlay){
				clonarPantallaOrTextura(gameScreen, 180);
				
				//Si hay mensajes de logros en curso, mostramos el menu de logros
				if (!messagesAchievement.empty() && messagesAchievement.get_at(0)->type == ACH_UNLOCKED){
					configMenus->setAchievementsAsSelected();
					configMenus->descargarLogros();
				} else if (!configMenus->obtenerMenuActual()->opciones.empty()){
					auto option = configMenus->obtenerMenuActual()->opciones.front();
					if (option->tipo == OPC_ACHIEVEMENT){
						configMenus->descargarLogros();
					} else if (option->tipo == OPC_SAVESTATE){
						configMenus->poblarPartidasGuardadas(getCfgLoader(), romPaths.rompath);
					}
				}
		
				if (listMenu.curPos >= 0 && listMenu.curPos < (int)listMenu.filteredGames.size())
					listMenu.updateGameTime(*cfgLoader->getCfgEmu(), listMenu.filteredGames[listMenu.curPos]->longFileName);

			}
			break;
		case HK_ONSCREEN_KEYB:
			if (!emu->keyboard_type.empty()){
				setOnscreenKeyboard(!isOnscreenKeybEnabled());
				if (!isOnscreenKeybEnabled()){
					SDL_Rect rectMem = {keyb->iniX, keyb->iniY, keyb->keyboardW + 1, keyb->keyboardH + 1};
					clearOverlayRect(rectMem);
				}
			}
			break;
		case HK_FAST_FORWARD:
			if (!Achievements::instance()->isHardcoreMode()){
				const float speed = CfgLoader::configMain[cfg::fastForwardMult].valueInt / (float)10;
				if (speed == 0){
					showLangSystemMessage("msg.fastfoward.speed.wrong", 3000);
					break;
				}
				/* El avance rapido es de Sync: mismo reloj de vblanks con varios
				 * frames por cada uno que se presenta, sin tocar la sincronizacion
				 * elegida, que vuelve sola al salir. */
				if (!sync->isFastForward()){
					sync->setFastForward(true, speed);
					showSystemMessage(Constant::string_format(LanguageManager::instance()->get("msg.fastfoward.speed"), speed * 100), 3000);
				} else {
					sync->setFastForward(false, 1.0f);
					showLangSystemMessage("msg.fastfoward.reset", 3000);
				}
			} else {
				showLangSystemMessage("msg.fastfoward.hardcore", 3000);
			}
			break;

		case HK_SAVESTATE:
			#ifdef NO_SAVEGAMES
				showLangSystemMessage("msg.filesave.forbidden", 3000);
			#else
				SDL_mutexP(statesSram.saveContext.g_saveQueue.saveMutex);
				if (statesSram.saveContext.g_saveQueue.action == SAVE_STATE){
					LOG_ERROR("Savestate pending. Aborting new savestate...");
					SDL_mutexV(statesSram.saveContext.g_saveQueue.saveMutex);
					break;
				}
				SDL_mutexV(statesSram.saveContext.g_saveQueue.saveMutex);

				statesSram.saveContext.action_postponed.cycles = 1;
				statesSram.saveContext.action_postponed.action = SAVE_STATE;
			#endif
			break;

		case HK_LOADSTATE:
			// loadState debe ejecutarse en el hilo principal		
			#ifdef NO_SAVEGAMES
				showLangSystemMessage("msg.filesave.forbidden", 3000);
			#else
				msg = statesSram.loadState();
				if (!msg.empty())
					showSystemMessage(msg, 3000);
			#endif
			break;

		case HK_MAX:
			// No hacemos nada para el valor limite
			break;

		case HK_SLOT_UP:
			statesSram.saveContext.g_currentSlot = (statesSram.saveContext.g_currentSlot + 1) % MAX_SAVESTATES;
			showSystemMessage(LanguageManager::instance()->get("msg.selectslot") + Constant::intToString(statesSram.saveContext.g_currentSlot), 2000);
			break;

		case HK_SLOT_DOWN:
			statesSram.saveContext.g_currentSlot = (statesSram.saveContext.g_currentSlot - 1 < 0) ? MAX_SAVESTATES - 1 : statesSram.saveContext.g_currentSlot - 1;
			showSystemMessage(LanguageManager::instance()->get("msg.selectslot") + Constant::intToString(statesSram.saveContext.g_currentSlot), 2000);
			break;
	}
}

void GameMenu::setEmuStatus(int tmpStat){
	if (status == EMU_MENU_IMAGE_VIEWER){
		//No queremos volver al visor de imagenes
		lastStatus = EMU_MENU;
	} else {
		lastStatus = status;
	}
	status = tmpStat;
	//Fondo HLSL del menu: estado retenido decidido en cada transicion
	applyMenuBackground();
	//Siempre que cambiemos de estado de emulacion,
	//reseteamos los botones del joystick
	joystick->inputs.clearAll();

	//Deshabilitamos el teclado si lo estabamos mostrando en el core
	if (lastStatus == EMU_STARTED && status != EMU_STARTED && isOnscreenKeybEnabled()){
		setOnscreenKeyboard(false);
	}

	if (status == EMU_STARTED && lastStatus != EMU_STARTED){
		BadgeDownloader::instance().stop();
		//Restauramos el shader porque parece haber algun problema con HLSLBackground::draw
		checkDisplayOptions();
	}
}

struct retro_system_av_info GameMenu::getAvInfo(){
	struct retro_system_av_info av_info;
	memset(&av_info, 0, sizeof(av_info));
	retro_get_system_av_info(&av_info);
	return av_info;
}

/**
* Copia de la pantalla del juego para el fondo del menu. Devuelve NULL si no hay memoria
* (los juegos de CV1000 en la 360 la dejan casi a cero): el menu pinta entonces el fondo liso.
*/
SDL_Surface* GameMenu::clonarPantalla(SDL_Surface* src, int transparency) {
    if (!src || !overlay) return NULL;
	SDL_Surface* copia = NULL;
	//Dimensiones y calculo de aspecto
	Dimension srcDim = {src->w, src->h};
	Dimension dstDim = {overlay->w, overlay->h};
	Dimension resDim = Image::relacion(srcDim, dstDim);
	Dimension resCen = Image::centrado(resDim, dstDim);
	SDL_Rect dstRect = {resCen.w , resCen.h, (Uint16)resDim.w, (Uint16)resDim.h};

	if (resDim.w == src->w && resDim.h == src->h){
		copia = SDL_CreateRGBSurface(SDL_SWSURFACE, overlay->w, overlay->h, overlay->format->BitsPerPixel, 
			overlay->format->Rmask, overlay->format->Gmask, 
			overlay->format->Bmask, 0);
		if (!copia) {
			LOG_WARN("clonarPantalla: sin memoria para el fondo del menu");
			return NULL;
		}
		SDL_BlitSurface(src, NULL, copia, NULL);
		boxRGBA(copia, 0, 0, copia->w -1, copia->h -1, Constant::colors[clBackground].sdlColor.r, Constant::colors[clBackground].sdlColor.g, Constant::colors[clBackground].sdlColor.b, transparency);
	} else {
		SDL_Surface *tmp = SDL_CreateRGBSurface(SDL_SWSURFACE, overlay->w, overlay->h, 
			src->format->BitsPerPixel, src->format->Rmask, src->format->Gmask, 
			src->format->Bmask, src->format->Amask);
		
		double zoomX = (double)dstRect.w / srcDim.w;
		double zoomY = (double)dstRect.h / srcDim.h;
		SDL_Surface *tmp2 = tmp ? zoomSurface(src, zoomX, zoomY, false) : NULL;
		if (!tmp2) {
			LOG_WARN("clonarPantalla: sin memoria para el fondo del menu");
			if (tmp) SDL_FreeSurface(tmp);
			return NULL;
		}
		SDL_BlitSurface(tmp2, NULL, tmp, &dstRect);
		SDL_FreeSurface(tmp2);

		if (transparency < 255) {
			boxRGBA(tmp, 0, 0, tmp->w - 1, tmp->h - 1, 
					Constant::colors[clBackground].sdlColor.r, 
					Constant::colors[clBackground].sdlColor.g, 
					Constant::colors[clBackground].sdlColor.b, 
					transparency);
		}
		copia = SDL_ConvertSurface(tmp, overlay->format, overlay->flags);
		//copia = SDL_DisplayFormat(tmp);
		SDL_FreeSurface(tmp);
		if (!copia) {
			LOG_WARN("clonarPantalla: sin memoria para el fondo del menu");
			return NULL;
		}
	}
	// Imagen plana sin transparencias
	SDL_SetAlpha(copia, SDL_RLEACCEL, 0xFF);
    return copia;
}

/** Necesitamos clonar la pantalla de texturas D3D */
void GameMenu::clonarPantallaOrTextura(SDL_Surface* src, int transparency) {
	int widthTex, heightTex;
	if (SDL_XBOX_hasExternalGameTexture(&widthTex, &heightTex)) {
		LOG_DEBUG("Has external game texture");
		const std::size_t total = (std::size_t)widthTex * heightTex * 4;
		uint8_t *shot = new (std::nothrow) uint8_t[total];
		if (!shot) {
			LOG_WARN("clonarPantallaOrTextura: sin memoria para la captura");
			return;   // bg_screenshot ya es NULL: el menu pinta el fondo liso
		}

		if (SDL_XBOX_CaptureGameTexture(shot, (int)widthTex, (int)heightTex)) {
			SDL_Surface *tmp = SDL_CreateRGBSurfaceFrom(
				shot,
				widthTex,
				heightTex,
				32,                 // bits por pixel
				widthTex * 4,       // pitch
				0x00FF0000,         // R
				0x0000FF00,         // G
				0x000000FF,         // B
				0xFF000000          // A
			);
			if (tmp) {
				bg_screenshot = clonarPantalla(tmp, transparency);
				SDL_FreeSurface(tmp);
			} else {
				LOG_ERROR("SDL_CreateRGBSurfaceFrom failed: %s", SDL_GetError());
			}
		}
		delete [] shot;
	} else {
		bg_screenshot = clonarPantalla(src, transparency);
	}
}

void GameMenu::selectScalerMode(int mode){
#if !defined(_XBOX) && !defined(SALVIA_GPU_VIDEO)
	// 3. Selector de escalado
	switch(mode) {
		case FULLSCREEN:
				#ifdef WIN
					//Tests made with Genesis Sonic 1, idle on the first stage 
					//current_scaler = scale_software_fixed_point;				//520fps
					current_scaler = scale_software_fixed_point_safe2;		    //508fps	
					//current_scaler = scale_software_fixed_point_simple_safe;  //490fps
					//current_scaler = scale_software_fixed_point_sse2_safe;    //490fps
					//current_scaler = scale_software_fixed_point_simple;       //450fps
					//current_scaler = scale_software_float_sse;		        //430fps
					//current_scaler = scale_software_fixed_point_notif;        //400fps
					//current_scaler = scale_software_fixed_point_x86_simd;	    //380fps	
					//current_scaler = scale_software_fixed_point_noif_x86;	    //360fps
					//current_scaler = scale_software_float;				    //265fps
				#elif defined(_XBOX)
					current_scaler = scale_software_fixed_point_xbox_final; //112fps
				#else
					current_scaler = scale_software_fixed_point_safe2;		//106fps
				#endif
			break;

		case SCALE1X:
			#ifdef WIN
				current_scaler = fast_video_blit;
			#elif defined(_XBOX)
				current_scaler = fast_video_blit_xbox;
			#endif
			break;

		case SCALE2X:
			current_scaler = scale2x_software;
			break;

		case SCALE3X:
			current_scaler = scale3x_software;
			break;

		case SCALE4X:
			current_scaler = scale4x_software;
			break;

		case SCALE2X_ADV:
			current_scaler = scale2x_advance;
			break;

		case SCALE3X_ADV:
			current_scaler = scale3x_advance;
			break;

		case SCALE4X_ADV:
			current_scaler = scale4x_advance;
			break;

		case SCALE_HQ2X_ALT:
			#ifdef _XBOX
			current_scaler = scale_hqnx_alt;
			#else
			current_scaler = scale_hq2x_xbox;
			#endif
			current_scaler_scale = 2;
			break;

		case SCALE_HQ3X_ALT:
			current_scaler = scale_hqnx_alt;
			current_scaler_scale = 3;
			break;

		case SCALE_XBRZ_2X: 
			current_scaler = scale_xBRZ_nx;
			current_scaler_scale = 2;
			break;

		case SCALE_XBRZ_2X_TH:
			current_scaler = xbrz_scale_multithread;
			current_scaler_scale = 2;
			break;

		case SCALE_XBRZ_3X: 
			current_scaler = scale_xBRZ_nx;
			current_scaler_scale = 3;
			break;

		case SCALE_XBRZ_3X_TH: 
			current_scaler = xbrz_scale_multithread;
			current_scaler_scale = 3;
			break;

		case SCALE_XBRZ_4X: 
			current_scaler = scale_xBRZ_nx;
			current_scaler_scale = 4;
			break;

		case NO_VIDEO:
			current_scaler = no_video;
			break;

		default:
			current_scaler = scale_software_fixed_point_safe2;
			break;
	}
#endif
}

void GameMenu::showLangSystemMessage(std::string text, uint32_t duration) {
	showSystemMessage(LanguageManager::instance()->get(text), duration);
}

void GameMenu::showSystemMessage(std::string text, uint32_t duration) {

	if (text.empty() || duration == 0) return;

    Message msg;
    msg.content = text;
    msg.timeout = duration;
    msg.ticks = SDL_GetTicks();
    
    std::string newText = Fonts::recortarAlTamanyo(text, this->overlay->w);
	SDL_Surface *line = Fonts::renderUtf8Blended(Fonts::getFont(Fonts::FONTBIG), newText.c_str(), Constant::colors[clWhite].sdlColor);

	if (line == NULL)
		return;

	const int gap = 4;
	msg.cache = SDL_CreateRGBSurface(SDL_SWSURFACE, line->w + gap, line->h + gap, 
															overlay->format->BitsPerPixel,
															overlay->format->Rmask, 
															overlay->format->Gmask, 
															overlay->format->Bmask, 
															overlay->format->Amask);
	if (msg.cache == NULL){
		SDL_FreeSurface(line);
		return;
	}

	if (!CfgLoader::configMain[cfg::smoothFonts].valueBool)
		SDL_FillRect(msg.cache, NULL, Constant::colors[clPaleBlue].color);
	else {
		roundedBoxRGBA(msg.cache, 0, 0, msg.cache->w, msg.cache->h, 4, 
			Constant::colors[clPaleBlue].sdlColor.r,
			Constant::colors[clPaleBlue].sdlColor.g,
			Constant::colors[clPaleBlue].sdlColor.b,
			0xC0);
	}
    
    if (msg.cache) {
        msg.rect.x = 5;
        // La posicion Y se calculara dinamicamente al dibujar para que se apilen
        msg.rect.w = msg.cache->w + gap;
        msg.rect.h = face_h_big + gap;
		if (!CfgLoader::configMain[cfg::smoothFonts].valueBool){
			SDL_Rect rect = {gap / 2, gap / 2, 0, 0};
			SDL_BlitSurface(line, NULL, msg.cache, &rect);
		} else {
			Image::blendSurfaceOver(line, msg.cache, gap / 2, gap / 2);
		}
		SDL_SetAlpha(msg.cache, SDL_RLEACCEL, 0xFF);
        messages.push_back(msg);
    }
	SDL_FreeSurface(line);
}

void GameMenu::showProgressMessage(std::string text, float progress, uint32_t duration){
	static std::string lastText;
	static SDL_Rect rectBadge = {0, 0, 0, 0};
	static SDL_Surface *srfMsg = NULL;
	static SDL_Surface *surfaceToScreen = NULL;

	
	if (text.empty() && !lastText.empty()){
		clearOverlayRect(rectBadge); 
		rectBadge.y = 0;
		lastText = text;
	} else if (!text.empty()){
		if (text != lastText){
			if (srfMsg != NULL) SDL_FreeSurface(srfMsg);
			if (surfaceToScreen != NULL) SDL_FreeSurface(surfaceToScreen);
			surfaceToScreen = NULL;

			srfMsg = Fonts::renderUtf8Blended(Fonts::getFont(Fonts::FONTBIG), text.c_str(), Constant::colors[clWhite].sdlColor);
			if (srfMsg != NULL){
				surfaceToScreen = SDL_CreateRGBSurface(SDL_SWSURFACE, srfMsg->w, srfMsg->h, 
																overlay->format->BitsPerPixel,
																overlay->format->Rmask, 
																overlay->format->Gmask, 
																overlay->format->Bmask, 
																overlay->format->Amask);
				rectBadge.y = this->overlay->h - srfMsg->h - MSG_GAP_Y;
			}
			if (surfaceToScreen != NULL) SDL_SetAlpha(surfaceToScreen, SDL_RLEACCEL, 0xFF);
		}

		if (srfMsg != NULL && surfaceToScreen != NULL){
			SDL_Rect rectProgress = {0, 0, (Uint16)(srfMsg->w * progress), srfMsg->h};
			SDL_FillRect(surfaceToScreen, NULL, Constant::colors[clBlack].color);
			SDL_FillRect(surfaceToScreen, &rectProgress, Constant::colors[clBkgMenuDarker].color);
			SDL_BlitSurface(srfMsg, NULL, surfaceToScreen, NULL);
			SDL_BlitSurface(surfaceToScreen, NULL, overlay, &rectBadge);
		}
		lastText = text;
	}
}

void GameMenu::renderTrackers() {
    Achievements* ach = Achievements::instance();
    if (ach->trackers.empty()) return;

    TTF_Font* font = Fonts::getFont(Fonts::FONTSMALL);
	int posX = rectFps.x;
    int posY = 5;

	if (*this->mustUpdateFps) {
		posY += rectFps.h +  rectFps.y;
	}

    ach->trackers.render(this->overlay, font, posX, posY);
}


void GameMenu::renderChallenges() {
    Achievements* ach = Achievements::instance();
    if (ach->challenges.empty()) return;
	ach->challenges.render(this->overlay, 0);
}

void GameMenu::renderProgress() {
	Achievements::instance()->progress.render(overlay, 0, Constant::colors[clBackground]);
}

void GameMenu::processMessagesAchievements(){
	if (!getCfgLoader()->configMain[cfg::enableAchievements].valueBool)
		return;

	//No actualizar logros en pantalla si estamos haciendo rewind
	if (joystick->hotkeys->isHotkeyPressed(&joystick->inputs, HK_REWIND) != HK_MAX){
		return;
	}

	const uint32_t currentTicks = SDL_GetTicks();

	// 2. Solo procesar si realmente ha pasado tiempo (Throttle)
    // No necesitas actualizar la logica de logros cada 16ms (60fps). 
    // Hacerlo cada 33ms o 100ms libera muchisima CPU.
    static uint32_t lastUpdate = 0;
    if (currentTicks - lastUpdate > 33) { 
		// Actualizar estado interno de los logros
		updateAchievementsState(currentTicks);
		// Gestion de la cola de mensajes (Expiracion y carga)
		handleMessageQueue(currentTicks);
		lastUpdate = currentTicks;
	}
    
	// 3. Renderizado condicional: Solo entra si hay algo que dibujar
	// Renderizado (Si hay mensajes)
	if (!messagesAchievement.empty()) {
		renderCurrentAchievement();
	}
    
	// Renderizado de trackers
	renderTrackers();
	// Renderizado de challenges
	renderChallenges();
	// Renderizado de progresos
	renderProgress();
}

inline void GameMenu::updateAchievementsState(uint32_t currentTicks) {
    if (getEmuStatus() == EMU_STARTED) {
		Achievements* ach = Achievements::instance();
        ach->doFrame();
        // Load new messages to the list
		while (!ach->messages.empty()) {
			AchievementState msg;
			if (ach->messages.pop_with_new_surfaces(msg, this->overlay->format)){
				messagesAchievement.add(msg);
			}
			//Liberamos para que no se haga un doble free por si acaso
			msg.badge = NULL;
			msg.badgeLocked = NULL;
		}
    } else {
        // 1second logic when we are on the emulator's menu
        static uint32_t lastIdleTick = 0;
        if (currentTicks - lastIdleTick > 1000) {
            Achievements::instance()->doIdle();
            lastIdleTick = currentTicks;
        }
    }
}

inline void GameMenu::handleMessageQueue(uint32_t currentTicks) {
    if (messagesAchievement.empty()) return;

    // Obtenemos referencia al primer mensaje
	AchievementState* ach = messagesAchievement.get_at(0);
    
    if (ach->ticks == 0) {
        messagesAchievement.update_ticks(currentTicks); // Iniciar temporizador
    } else if (currentTicks - ach->ticks > ach->timeout) {
		//Limpiamos el ultimo mensaje
		ach->clearSurfaces();
		AchievementState msg;
        messagesAchievement.pop(msg);
		clearLastAchievementArea();
    }
}


void GameMenu::clearLastAchievementArea() {
    // Solo limpiamos si el area tiene dimensiones validas
	if (achievement_surface.lastPos.w > 0 && achievement_surface.lastPos.h > 0) {
		clearOverlayRect(achievement_surface.lastPos);
    }

	if (achievement_surface.srf){
		SDL_FreeSurface(achievement_surface.srf);
		achievement_surface.srf = NULL;
	}
}

void GameMenu::renderCurrentAchievement() {
	if (messagesAchievement.empty())
		return;

    AchievementState* msg = messagesAchievement.get_at(0); 

	if (msg->type == ACH_LOAD_GAME) {
        showAchievementMessage(Constant::string_format(LanguageManager::instance()->get("msg.achievement.loaded.title"), msg->title.c_str()), 
							   Constant::string_format(LanguageManager::instance()->get("msg.achievement.loaded.points"), msg->achvTotal, msg->scoreTotal), 
							   Constant::string_format(LanguageManager::instance()->get("msg.achievement.loaded.unlocked"), msg->achvUnlocked), 
                               msg->badge);
    } else if (msg->type == ACH_UNLOCKED){
		Achievements::instance()->setShouldRefresh(true);
        showAchievementMessage(LanguageManager::instance()->get("msg.achievement.unlocked.title"), msg->title, msg->description, msg->badge);
    } else if (msg->type == ACH_WARNING){
        showAchievementMessage(LanguageManager::instance()->get("msg.achievement.warning.title"), msg->title, msg->description, msg->badge);
    }
}

void GameMenu::showAchievementMessage(const std::string &line1Str, const std::string &line2Str, const std::string &line3Str, SDL_Surface *badge){

	if (achievement_surface.srf == NULL){
		SDL_Surface *line1 = Fonts::renderUtf8Blended(Fonts::getFont(Fonts::FONTSMALL), line1Str.c_str(), Constant::colors[clWhite].sdlColor);
		SDL_Surface *line2 = Fonts::renderUtf8Blended(Fonts::getFont(Fonts::FONTSMALL), line2Str.c_str(), Constant::colors[clYellow].sdlColor);
		SDL_Surface *line3 = Fonts::renderUtf8Blended(Fonts::getFont(Fonts::FONTSMALL), line3Str.c_str(), Constant::colors[clBlue].sdlColor);

		const int paddingBottom = 10;
		//Una linea es NULL si su texto esta vacio o si no hay memoria
		int maxW = 0;
		if (line1 != NULL && line1->w > maxW) maxW = line1->w;
		if (line2 != NULL && line2->w > maxW) maxW = line2->w;
		if (line3 != NULL && line3->w > maxW) maxW = line3->w;
		int line_height, badgeW, badgeH, badgePad;
		Fonts::getBadgeSize(badgeW, badgeH, badgePad, line_height);
		//Si el texto no cabe, el cartel ocupa el ancho de la pantalla y el texto se corta
		const int maxTextW = overlay->w - 2 * 10 - badgeW - badgePad * 3;
		if (maxW > maxTextW) maxW = maxTextW;
		const int maxH = this->overlay->h -paddingBottom -line_height * 3;
		SDL_Rect rect = {10 + badgeW, 0, 0, line_height};
		achievement_surface.pos.x = rect.x - badgeW;
		achievement_surface.pos.y = maxH;
		achievement_surface.pos.w = maxW + badgeW + badgePad * 3;
		achievement_surface.pos.h = this->overlay->h - maxH - paddingBottom;

		Achievements& self = *Achievements::instance();

		//Limpiamos el espacio ocupado por la superficie anterior
		clearLastAchievementArea();
		achievement_surface.lastPos = achievement_surface.pos;
		//La creamos de nuevo (superficie intermedia para blits posteriores)
		achievement_surface.srf = SDL_CreateRGBSurface(SDL_SWSURFACE, achievement_surface.pos.w, achievement_surface.pos.h, 
															overlay->format->BitsPerPixel,
															overlay->format->Rmask, 
															overlay->format->Gmask, 
															overlay->format->Bmask, 
															overlay->format->Amask);

		if (achievement_surface.srf == NULL){
			SDL_FreeSurface(line1);
			SDL_FreeSurface(line2);
			SDL_FreeSurface(line3);
			return;
		}

		// Fondo semitransparente: el alpha va escrito en los propios píxeles.
		// El overlay es una textura ARGB que D3D compone sobre el juego usando
		// su canal alpha (D3DBLEND_SRCALPHA/INVSRCALPHA), así que un píxel con
		// alpha 0xC0 se ve al ~75 % de opacidad sobre el juego.
		Uint32 bkg = SDL_MapRGBA(achievement_surface.srf->format,
								 Constant::colors[clPaleBlue].sdlColor.r,
								 Constant::colors[clPaleBlue].sdlColor.g,
								 Constant::colors[clPaleBlue].sdlColor.b,
								 0xC0);   // 0xC0 ≈ 75 % opaco
		SDL_FillRect(achievement_surface.srf, NULL, bkg);

		/* Mezclamos texto y badge nosotros mismos para que queden opacos:
		 * SDL_BlitSurface conservaria el alfa 0xC0 del fondo. */
		Image::blendSurfaceOver(line1, achievement_surface.srf, badgeW + badgePad * 2, 0);
		Image::blendSurfaceOver(line2, achievement_surface.srf, badgeW + badgePad * 2, line_height);
		Image::blendSurfaceOver(line3, achievement_surface.srf, badgeW + badgePad * 2, line_height * 2);
	
		SDL_FreeSurface(line1);
		SDL_FreeSurface(line2);
		SDL_FreeSurface(line3);

		if (badge != NULL){
			Image::blendSurfaceOver(badge, achievement_surface.srf, badgePad, badgePad);
		}

		// Copia directa (sin SDL_SRCALPHA): el blit debe copiar también el canal
		// alpha de la superficie al overlay. Si se usara blending, SDL compondría
		// contra el overlay (que está a alpha 0) y el cartel quedaría invisible.
		SDL_SetAlpha(achievement_surface.srf, SDL_RLEACCEL, 0xFF);
	}

	if (achievement_surface.srf != NULL){
		SDL_BlitSurface(achievement_surface.srf, NULL, overlay, &achievement_surface.pos);
	}
}

/**
*
*/
void GameMenu::processMessages() {
	//Se anyaden mensajes recibidos desde achievements para el login
	Achievements& ach = *Achievements::instance();
	//El hilo de red los anyade desde login_callback. Nos los llevamos con el candado cogido
	//y los pintamos fuera, para no tenerlo mientras se dibuja el texto
	std::deque<std::string> pendientes;
	EnterCriticalSection(&ach.m_csMessages);
	pendientes.swap(ach.messagesToInform);
	LeaveCriticalSection(&ach.m_csMessages);

	//Del mas antiguo al mas reciente
	for (std::size_t i = 0; i < pendientes.size(); i++){
		showSystemMessage(pendientes[i], 3000);
	}

    if (messages.empty()) return;

    // 1. LIMPIEZA TOTAL: Antes de mover nada, borramos la zona donde suelen estar
    // (Opcional: puedes calcular un rect global que cubra todos los mensajes)
    for (std::size_t i = 0; i < messages.size(); ++i) {
        clearOverlayRect(messages[i].rect); 
    }

    // 2. ACTUALIZACION: Eliminar mensajes caducados
    uint32_t currentTicks = SDL_GetTicks();
    for (int i = (int)messages.size() - 1; i >= 0; i--) {
        if (currentTicks - messages[i].ticks > messages[i].timeout) {
            if (messages[i].cache) SDL_FreeSurface(messages[i].cache);
            messages.erase(messages.begin() + i);
        }
    }

    if (messages.empty()) return;

	const int gapY = 3;
    // Usamos referencia directa en el bucle para mayor seguridad que el puntero mData
    for (int i = (int)messages.size() - 1; i >= 0; --i) {
        Message &m = messages[i];
        if (m.cache) {
			//Calculo de la coordenada y para que se apilen los mensajes
			m.rect.y = this->overlay->h - (m.rect.h + gapY) * (i + 1);
            // Dibujamos texto
            SDL_BlitSurface(m.cache, NULL, this->overlay, &m.rect);
        }
    }
}

void GameMenu::processConfigChanges(){
	selectScalerMode(*this->current_scaler_mode);
}

void GameMenu::setRomPaths(std::string rp){
	dirutil dir;
	romPaths.rompath = rp;
	const std::string coreName = getCfgLoader()->configMain[cfg::libretro_core].valueStr;
	std::string statesDir = getCfgLoader()->configMain[cfg::libretro_state].valueStr + Constant::getFileSep() + coreName;
			
	if (!dir.dirExists(statesDir.c_str())){
		dir.createDirRecursive(statesDir.c_str());
	}

	romPaths.savestate = statesDir + Constant::getFileSep() + 
		dir.getFileNameNoExt(rp) + STATE_EXT;

	std::string sramDir = getSramPath();
	romPaths.sram = sramDir + Constant::getFileSep() + 
		dir.getFileNameNoExt(rp) + ".srm";

	// Cheats: <path_prefix>\data\cheats\<core>\<rom>.cht (formato RetroArch). path_prefix
	// ya termina en separador. El usuario deja aqui sus .cht importados.
	std::string cheatsDir = getCfgLoader()->configMain[cfg::path_prefix].valueStr + "data" + Constant::getFileSep() + "cheats" +
		Constant::getFileSep() + coreName;
	if (!dir.dirExists(cheatsDir.c_str())){
		dir.createDirRecursive(cheatsDir.c_str());
	}
	romPaths.cht = cheatsDir + Constant::getFileSep() + dir.getFileNameNoExt(rp) + ".cht";

	//Loading the joystick configuration if exists
 	this->joystick->loadRetroJoyIni();
}

std::string GameMenu::getSramPath(){
	dirutil dir;
	std::string sramDir = getCfgLoader()->configMain[cfg::libretro_save].valueStr + Constant::getFileSep() +
		getCfgLoader()->configMain[cfg::libretro_core].valueStr;
			
	if (!dir.dirExists(sramDir.c_str())){
		dir.createDirRecursive(sramDir.c_str());
	}
	return sramDir;
}

void GameMenu::startScrapping(){
	LOG_DEBUG("Starting the scrap process");
	if (Scrapper::isScrapping()){
		showLangSystemMessage("msg.scrapinprogress", 3000);
		return;
	}
	ScrapperConfig config;
	
	config.lenguaPreferida = cfgLoader->configMain[cfg::scrapLang].valueStr;
	config.regionPreferida = cfgLoader->configMain[cfg::scrapRegion].valueStr;
	config.origin = static_cast<SCRAP_FROM>(cfgLoader->configMain[cfg::scrapOrigin].valueInt);
	config.scrapArtType = static_cast<SCRAP_GAMES>(this->configMenus->getScrapGamesSelection());
	config.apiKeyTGDB = cfgLoader->configMain[cfg::apikeytgdb].valueStr;

	LOG_DEBUG("Seleccionando lengua %s y region %s", config.lenguaPreferida.c_str(), config.regionPreferida.c_str());
	SafeDownloadQueue dwQueue;
	int totalGames = 0;
	std::vector<ConfigEmu> emuThreadedScrapper;

	for (std::size_t i=0; i < cfgLoader->emulators.size() - 1; i++){
		if (this->configMenus->scrapSelection[i].selected){
			int idxEmu = this->configMenus->scrapSelection[i].index;
			if (idxEmu >= 0 && (std::size_t)idxEmu < cfgLoader->emulators.size() - 1){
				LOG_DEBUG("Scrapping system list %s", this->configMenus->scrapSelection[idxEmu].name.c_str());
				emuThreadedScrapper.push_back(cfgLoader->emulators[idxEmu].get()->config);
				totalGames += scrapper.scrapSystem(cfgLoader->emulators[idxEmu].get()->config, config, dwQueue, true);
			}
		}
	}
	Scrapper::g_status.total = totalGames;
	LOG_DEBUG("Total of games to scrap: %d", totalGames);
	if (emuThreadedScrapper.size() > 0){
		Scrapper::StartScrappingAsync(emuThreadedScrapper, config);
	}
}

void GameMenu::updateDb(){
	std::vector<ConfigEmu> emuThreadedUpdater;
	int totalCores = 0;
	for (std::size_t i=0; i < cfgLoader->emulators.size() - 1; i++){
		if (cfgLoader->emulators[i]->config.use_rom_file) {
			LOG_DEBUG("updating system %s", cfgLoader->emulators[i]->config.name.c_str());
			emuThreadedUpdater.push_back(cfgLoader->emulators[i]->config);
			totalCores++;
		}
	}

	Scrapper::g_status.total = totalCores;
	LOG_DEBUG("Total of cores to update: %d", totalCores);
	if (emuThreadedUpdater.size() > 0){
		DbUpdater::StartUpdatingAsync(emuThreadedUpdater);
	}
}


/* ---------------------------------------------------------------------------
 *  Reticula del lightgun
 * ---------------------------------------------------------------------------
 *
 *  Con un GunCon de verdad no hace falta: apuntas el arma fisica a la tele y el
 *  juego no dibuja nada. Con raton no hay a donde apuntar, asi que sin reticula
 *  el juego es injugable -- no por un fallo, sino por como es el dispositivo.
 *
 *  Va en el OVERLAY, no en gameScreen ni en el rasterizador del core:
 *
 *   - El overlay esta en pixeles de PANTALLA, el mismo espacio del que sale
 *     inputs.mouse_x/mouse_y y por tanto el mismo del que el core saca las
 *     coordenadas que manda al GunCon. Los dos usan la MISMA fraccion
 *     mouse/(ancho-1), asi que reticula y punto de disparo coinciden por
 *     construccion. Dibujando en gameScreen habria que hacer el mapeo inverso
 *     pantalla->core atravesando escalador, aspect y overscan, y cualquier
 *     desajuste apareceria como "el tiro no cae donde apunta la reticula", que
 *     es el sintoma mas dificil de atribuir.
 *   - El overlay se compone DESPUES del shader, asi que HQ2X/xBR no la
 *     desenfocan.
 *   - Y no obliga a tocar los tres renderers ni a pelearse con el hilo GPU.
 *
 *  El borrado por rect es el mismo patron que ya usan los contadores de FPS y
 *  memoria, que tambien se actualizan durante la partida.
 * ------------------------------------------------------------------------- */

/* Superficie contra la que SDL ACOTA las coordenadas del raton, o sea el
 * espacio en el que vienen inputs.mouse_x/mouse_y.  Cualquier normalizacion
 * del raton (reticula del lightgun, SCREEN_X/Y del GunCon) tiene que dividir
 * por ESTAS dimensiones y no por otras.
 *
 * NO usar SDL_GetVideoSurface() directamente: en libSDLx360 miente.
 * XBOX_ResizeGameTexture() reemplaza this->screen -- que es el
 * #define SDL_VideoSurface (current_video->screen) -- por una superficie del
 * tamano del core, y deja ->visible (#define SDL_PublicSurface, lo que
 * devuelve SDL_GetVideoSurface()) apuntando a la del arranque.  El acotado del
 * raton usa SDL_VideoSurface (SDL_mouse.c), asi que en Xbox las coordenadas
 * llegan en PIXELES DEL CORE.  Con SDL_GetVideoSurface() la reticula solo
 * alcanzaba 1/5 del ancho y 1/3 del alto: 255/1280 y 239/720, medido con Time
 * Crisis a 256x240 y backbuffer 720p. */
SDL_Surface* GameMenu::getMouseSurface(){
#ifdef _XBOX
	/* hw_refresh guarda el resultado de XBOX_ResizeGameTexture en gameScreen,
	 * asi que gameScreen ES SDL_VideoSurface: el mismo objeto. */
	return gameScreen;
#else
	/* SDL de escritorio: SDL_VideoSurface y SDL_PublicSurface tienen las mismas
	 * dimensiones, y aqui gameScreen NO sirve -- es la superficie del juego, a
	 * tamano del core, mientras el raton se acota a la ventana. */
	return SDL_GetVideoSurface();
#endif
}

void GameMenu::drawLightgunCrosshair(){
	const bool enabled = this->cfgLoader->configMain[cfg::lightgunCrossEnabled].valueBool;
	if (!this->overlay || !enabled) return;

	/* Sin overlay propio (Windows sin SALVIA_GPU_VIDEO, ver engine.cpp) el
	 * overlay ES gameScreen: la misma superficie y sin canal alfa.  Ahi
	 * clearOverlayRect rellena con 0, asi que la reticula iria dejando
	 * rectangulos NEGROS sobre la imagen del juego en vez de borrarse.  Mejor sin
	 * reticula que con rastro.  En Xbox y en Windows con GPU son superficies
	 * distintas y esto no hace nada. */
	if (this->overlay == this->gameScreen) return;

	SDL_Surface* vs = getMouseSurface();
	const bool haveSurface = (vs && vs->w >= 2 && vs->h >= 2);

	/* Una reticula POR PUERTO de pistola: con dos ratones se pueden tener dos
	 * pistolas independientes (ver Joystick::updateMice) y cada jugador necesita
	 * ver la suya. Que raton lleva cada puerto lo dice mouseOfPort; -1 = ese
	 * puerto se quedo sin raton (dos pistolas y uno solo) y no se dibuja nada.
	 *
	 * Se compara el tipo BASE del device id, no el id completo: asi vale para
	 * cualquier subclase (GunCon, Justifier) y para cualquier core, sin que el
	 * frontend tenga que conocer sus constantes. */
	int miOf[MAX_PLAYERS];
	bool someMiceFound = false;
	for (int p = 0; p < MAX_PLAYERS; p++){
		int mi = -1;
		if (haveSurface && this->joystick){
			const int dev = this->joystick->g_ports[p].current_device_id;
			if (dev > 0 && (dev & 0xFF) == RETRO_DEVICE_LIGHTGUN){
				mi = this->joystick->inputs.mouseOfPort[p];
				if (mi >= t_joy_state::MAX_MICE) mi = -1;
				else someMiceFound = true;
			}
		}
		miOf[p] = mi;
	}

	//Si no hay ratones, salimos
	if (!someMiceFound) return;

	/* Borrar TODAS las posiciones anteriores ANTES de dibujar ninguna: puerto a
	 * puerto, el borrado de la segunda mira se comeria un trozo de la primera
	 * cuando se cruzan. Y al dejar de haber pistola, esto la borra una vez y no
	 * se vuelve a tocar el overlay (si no, se quedaria pegada). */
	for (int p = 0; p < MAX_PLAYERS; p++){
		if (this->crosshairDrawn[p]){
			clearOverlayRect(this->crosshairRect[p]);
			this->crosshairDrawn[p] = false;
		}
	}

	if (!haveSurface || !this->joystick) return;

	/* La fraccion del raton es la MISMA que manda el core al GunCon (ver la
	 * rama RETRO_DEVICE_LIGHTGUN de salvia.cpp), pero hay que repartirla sobre
	 * el rectangulo donde se dibuja la IMAGEN del juego, no sobre la pantalla
	 * entera.
	 *
	 * Con un core 4:3 en un backbuffer 16:9 la imagen ocupa los 960 pixeles
	 * centrales de 1280 y sobran 160 por lado; el hack de widescreen cambia ese
	 * reparto. Repartiendo sobre la pantalla completa, reticula y disparo
	 * coinciden en el centro y se separan hacia los bordes, cada uno hacia su
	 * lado -- 160 px en el borde, medido con Time Crisis. */
	int gx, gy, gw, gh;
	SDL_XBOX_GetGameRectOnOverlay(&gx, &gy, &gw, &gh);
	if (gw < 2 || gh < 2) { gx = 0; gy = 0; gw = this->overlay->w; gh = this->overlay->h; }

	const int posCrossSize = this->cfgLoader->configMain[cfg::lightgunCrossSize].valueInt;
	int sizeDivisor = LIGHTGUN_SIZES[0];
	if (posCrossSize >= 0 && posCrossSize < LIGHTGUN_SIZES_COUNT){
		sizeDivisor = LIGHTGUN_SIZES[posCrossSize];
	}

	const int posCrossThickness = this->cfgLoader->configMain[cfg::lightgunThickness].valueInt;
	int lineThickness = LIGHTGUN_THICKNESS[1];
	if (posCrossThickness >= 0 && posCrossThickness < LIGHTGUN_THICKNESS_COUNT){
		lineThickness = LIGHTGUN_THICKNESS[posCrossThickness];
	}

	/* Tamano proporcional al alto para que se vea igual en 480p y en 720p. */
	int rad = this->overlay->h / sizeDivisor;
	if (rad < 4) rad = 4;
	const int gap = rad / 3 + 1;
	const int arm = rad * 2;
	const int ext = rad + gap + arm + 1;

	/* 0xRRGGBBAA: SDL_gfx toma el alfa en el byte BAJO (mira el
	 * `(color & 255) == 255` de hlineColor), no un pixel del formato de la
	 * superficie. Un color por jugador para poder distinguir las miras cuando hay
	 * dos; el jugador 1 se queda con el rojo de siempre. */
	static const Uint32 crossColors[MAX_PLAYERS] = {
		0xFF0000FFu,   /* rojo  */
		0x30A0FFFFu,   /* azul  */
		0x40D040FFu,   /* verde */
		0xFFC000FFu    /* ambar */
	};

	const t_joy_state& in = this->joystick->inputs;
	const uint8_t diffThickness = lineThickness / 2;

	for (int p = 0; p < MAX_PLAYERS; p++){
		const int mi = miOf[p];
		if (mi < 0) continue;

		const int cx = gx + (int)(((long)in.mice_x[mi] * (gw - 1)) / (vs->w - 1));
		const int cy = gy + (int)(((long)in.mice_y[mi] * (gh - 1)) / (vs->h - 1));
		const Uint32 col = crossColors[p];

		/* circleColor y NO aacircleColor: la version antialiased blendea por
		 * software contra el overlay, que esta TRANSPARENTE (negro con alfa 0).  En
		 * _putPixelAlpha un borde con cobertura 128 sale (127,0,0) con alfa 127, y
		 * la GPU compone con alfa RECTO -> el borde queda al doble de oscuro del que
		 * toca: halo sucio.  Y aaellipseColor replota los pixeles de los ejes, que al
		 * blendear se oscurecen dos veces: motas.  circleColor con alfa 255 escribe
		 * directo (pixelColorNolock) y el replotado pasa a ser inocuo. */
		//circleColor(this->overlay, cx, cy, rad, col);
		
		//hlineColor(this->overlay, cx - rad - gap - arm, cx - rad - gap, cy, col);
		//hlineColor(this->overlay, cx + rad + gap, cx + rad + gap + arm, cy, col);
		//vlineColor(this->overlay, cx, cy - rad - gap - arm, cy - rad - gap, col);
		//vlineColor(this->overlay, cx, cy + rad + gap, cy + rad + gap + arm, col);

		boxColor(this->overlay, cx - rad - gap - arm, cy - diffThickness, cx - rad - gap, cy + diffThickness, col); //Left
		boxColor(this->overlay, cx + rad + gap, cy - diffThickness, cx + rad + gap + arm, cy + diffThickness, col); //Right
		boxColor(this->overlay, cx - diffThickness, cy - rad - gap - arm, cx + diffThickness, cy - rad - gap, col); //Top
		boxColor(this->overlay, cx - diffThickness, cy + rad + gap, cx + diffThickness, cy + rad + gap + arm, col); //Bottom

		//pixelColor(this->overlay, cx, cy, col);

		/* Rect sucio para el frame siguiente. No se acota a la superficie: tanto
		 * SDL_FillRect como las primitivas de SDL_gfx recortan solas. */
		this->crosshairRect[p].x = (Sint16)(cx - ext);
		this->crosshairRect[p].y = (Sint16)(cy - ext);
		this->crosshairRect[p].w = (Uint16)(ext * 2 + 1);
		this->crosshairRect[p].h = (Uint16)(ext * 2 + 1);
		this->crosshairDrawn[p]  = true;
	}
}

void GameMenu::clearOverlay(){
	memset(overlay->pixels, 0, overlay->pitch * overlay->h); 
	/* Un borrado de TODA la superficie invalida el rect de la reticula: si no,
	 * al volver al juego se borraria un rect sobre lo que acabo de pintar el
	 * menu, dejando un agujero transparente (ver drawLightgunCrosshair). */
	memset(crosshairDrawn, 0, sizeof(crosshairDrawn));
}

void GameMenu::clearOverlayRect(SDL_Rect& rect){
	SDL_FillRect(overlay, &rect, 0);
}

void GameMenu::fillOverlay(int colorIndex){
	if (colorIndex < clTotalColors && this->overlay != NULL){
		SDL_FillRect(this->overlay, NULL, Constant::colors[colorIndex].color);
	}
	/* Un borrado de TODA la superficie invalida el rect de la reticula: si no,
	 * al volver al juego se borraria un rect sobre lo que acabo de pintar el
	 * menu, dejando un agujero transparente (ver drawLightgunCrosshair). */
	memset(crosshairDrawn, 0, sizeof(crosshairDrawn));
}

void GameMenu::fillOverlayAlpha(int colorIndex, int alpha){
	if (colorIndex < clTotalColors){
		const SDL_Color& col = Constant::colors[colorIndex].sdlColor;
		const Uint32 colorA = SDL_MapRGBA(this->overlay->format, col.r, col.g, col.b, alpha);
		SDL_FillRect(this->overlay, NULL, colorA);
	}
	memset(crosshairDrawn, 0, sizeof(crosshairDrawn));   /* igual que fillOverlay */
}

void GameMenu::drawSelectedKey(TTF_Font* font, t_keyboard& keyb, int row, int col){
	// 3. REMARCADO DE LA TECLA SELECCIONADA (En tiempo real)
    if (row >= 0 && row < keyb.rows &&
        col >= 0 && col < keyb.cols) 
    {
        // Para saber la posicion X exacta de la tecla seleccionada, 
        // sumamos los anchos de las teclas anteriores en su misma fila
        int targetX = keyb.iniX;
        for (int c = 0; c < col; c++) {
            if (keyb.layoutWidth[row][c] == 0) continue; // Ignoramos celdas absorbidas
            
            // Si la celda es un salto por culpa del ENTER vertical, sumamos el ancho que le corresponderia
            if (keyb.caps[row][c].h == 0) {
                int actualW = (keyb.layoutWidth[row][c] * keyb.keyW) + ((keyb.layoutWidth[row][c] - 1) * keyb.spaceX);
                targetX += actualW + keyb.spaceX;
            } else {
                targetX += keyb.caps[row][c].w + keyb.spaceX;
            }
        }

        int targetY = keyb.iniY + row * (keyb.keyH + keyb.spaceY);
        int targetW = keyb.caps[row][col].w;
        int targetH = keyb.caps[row][col].h;

        // Solo dibujamos si es una tecla valida y visible
        if (targetW > 0 && targetH > 0) {
            // Pintar un fondo encima de otro color (ej: Amarillo semitransparente)
            //boxRGBA(gameMenu->overlay, targetX, targetY, targetX + targetW, targetY + targetH, 255, 255, 0, 220);
			static bool colorChange = false;
			if (keyb.caps[row][col].blinkingPeriod == 0){
				colorChange = false;
			} else if (keyb.caps[row][col].blinkingPeriod-- % (TOTAL_BLINK_FRAMES / 3) == 0){
				colorChange = !colorChange;
			}

			SDL_Rect rect = {targetX, targetY, targetW, targetH};
			if (!colorChange){
				//roundedBoxRGBA(this->overlay, targetX, targetY, targetX + targetW, targetY + targetH, 5, 255, 255, 0, 220);
				SDL_FillRect(this->overlay, &rect, SDL_MapRGB(overlay->format, 255, 255, 0));
			} else {
				//roundedBoxRGBA(this->overlay, targetX, targetY, targetX + targetW, targetY + targetH, 5, 255, 128, 0, 255);
				SDL_FillRect(this->overlay, &rect, SDL_MapRGB(overlay->format, 255, 128, 0));
			}
            
            // Dibujar tambien un borde amarillo salido para resaltar aun mas
            //roundedRectangleRGBA(this->overlay, targetX, targetY, targetX + targetW, targetY + targetH, 5, 255, 255, 0, 255);
            //roundedRectangleRGBA(this->overlay, targetX + 1, targetY + 1, targetX + targetW - 1, targetY + targetH - 1, 5, 255, 255, 0, 255);
			//rectangleColor(overlay, targetX, targetY, targetX + targetW, targetY + targetH, SDL_MapRGB(overlay->format, 255, 255, 0));
			//rectangleColor(overlay, targetX + 1, targetY + 1, targetX + targetW - 1, targetY + targetH - 1, SDL_MapRGB(overlay->format, 255, 255, 0));
			rectangleRGBA(this->overlay, targetX, targetY, targetX + targetW, targetY + targetH, 255, 200, 0, 255);
            rectangleRGBA(this->overlay, targetX + 1, targetY + 1, targetX + targetW - 1, targetY + targetH - 1, 255, 200, 0, 255);
			

            // Volvemos a pintar el texto encima para que destaque bien sobre el nuevo fondo de seleccion
            if (font != nullptr && !keyb.caps[row][col].keyLabel.empty()) {
                SDL_Surface* textSurface = Fonts::renderUtf8Blended(font, keyb.caps[row][col].keyLabel.c_str(), keyb.textSelectedColor);
                if (textSurface != nullptr) {
                    SDL_Rect destRect;
                    destRect.x = targetX + (targetW - textSurface->w) / 2;
                    destRect.y = targetY + (targetH - textSurface->h) / 2;
                    SDL_BlitSurface(textSurface, nullptr, this->overlay, &destRect);
                    SDL_FreeSurface(textSurface);
                }
            }
        }
    }
}


void GameMenu::drawKeyboard(TTF_Font* font, t_keyboard& keyb){
    // 1. GENERACION DE LA CACHE (Solo se ejecuta la primera vez)
	const int kw = keyb.keyW;
	const int kh = keyb.keyH;

	int totalKeyboardW = (keyb.cols * (kw + keyb.spaceX));
    int totalKeyboardH = (keyb.rows * (kh + keyb.spaceY));
    if (keyb.keyboardSurface == nullptr) {
        SDL_Surface* rawSurface = SDL_CreateRGBSurface(SDL_SWSURFACE, totalKeyboardW, totalKeyboardH, 
                                                       this->overlay->format->BitsPerPixel,
                                                       this->overlay->format->Rmask, 
                                                       this->overlay->format->Gmask, 
                                                       this->overlay->format->Bmask, 
                                                       this->overlay->format->Amask);
        if (rawSurface == nullptr) return;

        // Nivel de opacidad de las teclas (0=transparente, 255=opaco). Como el
        // overlay se mezcla luego en D3D9 (XBOX_DrawOverlay con D3DBLEND_SRCALPHA),
        // este alpha controla cuanto se mezcla con el contenido detras (el juego).
        const Uint8 KEY_ALPHA = 180;
		Uint8 fillColorAlpha = KEY_ALPHA;

#ifndef _XBOX
		Uint32 colorkey = SDL_MapRGB(rawSurface->format, 255, 0, 255);
        SDL_FillRect(rawSurface, nullptr, colorkey);
        SDL_SetColorKey(rawSurface, SDL_SRCCOLORKEY, colorkey);
		fillColorAlpha = 0xFF;
#endif

        for (int row = 0; row < keyb.rows; row++){
            //int currentX = keyb.iniX;
			int currentX = 0;
            for (int col = 0; col < keyb.cols; col++){
                if (keyb.layoutWidth[row][col] == 0) continue;
                if (keyb.caps[row][col].h == 0) {
                    int defaultW = kw;
                    int actualW = (keyb.layoutWidth[row][col] * defaultW) + ((keyb.layoutWidth[row][col] - 1) * keyb.spaceX);
                    currentX += actualW + keyb.spaceX;
                    continue;
                }
                if (keyb.caps[row][col].keyLabel.empty()){
                    currentX += keyb.caps[row][col].w + keyb.spaceX;
                    continue;
                }    

                int keybPosX = currentX;
				int keybPosY = row * (kh + keyb.spaceY);

                // Dibujamos el fondo base de la tecla con alpha = KEY_ALPHA.
                // CLAVE: SDL_MapRGBA (no SDL_MapRGB) para que el byte alpha del
                // Uint32 empaquetado sea el que queremos, no 0. Si lo metieramos
                // con MapRGB o con un literal sin componente alta, los pixeles
                // saldrian con alpha=0 y el overlay no mostraria nada.
                SDL_Rect rect = { keybPosX, keybPosY, keyb.caps[row][col].w, keyb.caps[row][col].h };
                Uint32 keyBg = SDL_MapRGBA(rawSurface->format,
                                            Constant::colors[clRed].sdlColor.r,
                                            Constant::colors[clRed].sdlColor.g,
                                            Constant::colors[clRed].sdlColor.b,
                                            fillColorAlpha);

                SDL_FillRect(rawSurface, &rect, keyBg);

                if (font != nullptr && !keyb.caps[row][col].keyLabel.empty()) {
                    SDL_Surface* textSurface = Fonts::renderUtf8Blended(font, keyb.caps[row][col].keyLabel.c_str(), keyb.textColor);
                    if (textSurface != nullptr) {
                        SDL_Rect destRect;
                        destRect.x = keybPosX + (keyb.caps[row][col].w - textSurface->w) / 2;
                        destRect.y = keybPosY + (keyb.caps[row][col].h - textSurface->h) / 2;
                        destRect.w = textSurface->w;
                        destRect.h = textSurface->h;

                        SDL_BlitSurface(textSurface, nullptr, rawSurface, &destRect);
                        SDL_FreeSurface(textSurface);
                    }
                }
                currentX += keyb.caps[row][col].w + keyb.spaceX;
            }
        }
		
#ifdef _XBOX
        // NO convertimos con SDL_DisplayFormat (perderia el canal alpha) ni
        // con SDL_DisplayFormatAlpha (haria un SDL_SRCALPHA per-surface que
        // luego mezclaria INTERNAMENTE durante el blit en SDL, en lugar de
        // dejar el alpha-blending para D3D9). El rawSurface ya tiene el
        // formato exacto del overlay (clonamos sus mascaras al crearlo).
        //
        // Quitar SDL_SRCALPHA hace que el blit final (rawSurface ? overlay)
        // sea una COPIA literal de pixeles RGBA. El alpha de cada pixel
        // (KEY_ALPHA para fondos, 255 para texto, intermedio en bordes
        // antialiasados) llega intacto al overlay; XBOX_DrawOverlay despues
        // dibuja el quad con D3DBLEND_SRCALPHA / D3DBLEND_INVSRCALPHA y
        // mezcla cada pixel con el framebuffer del juego. Regla de SDL 1.2:
        //   RGBA?RGBA SIN SDL_SRCALPHA = copia pixeles tal cual.
        //   RGBA?RGBA CON SDL_SRCALPHA = SDL alpha-blendea internamente.
        SDL_SetAlpha(rawSurface, SDL_RLEACCEL, 0xFF);
        keyb.keyboardSurface = rawSurface;   // cacheamos directamente
#else 
		SDL_SetAlpha(rawSurface, SDL_SRCALPHA | SDL_RLEACCEL, KEY_ALPHA);
        keyb.keyboardSurface = SDL_DisplayFormatAlpha(rawSurface);
		SDL_FreeSurface(rawSurface);
#endif
    }
    
	//Drawing the keyboard
	SDL_Rect rect = { keyb.iniX, keyb.iniY, totalKeyboardW, totalKeyboardH};
    SDL_BlitSurface(keyb.keyboardSurface, nullptr, this->overlay, &rect);
	
	//Drawing the selected key
	drawSelectedKey(font, keyb, keyb.selectedRow, keyb.selectedCol);

	//Drawint a selected modifier if any
	for (int i=0; i < (int)keyb.pressedMods.size(); i++){
		drawSelectedKey(font, keyb, keyb.pressedMods[i].row, keyb.pressedMods[i].col);
	}
}


bool GameMenu::loadBgImage(){
	const dirutil dir;
	const ANIM_BACKGROUNDS bgType = static_cast<ANIM_BACKGROUNDS>(this->cfgLoader->configMain[cfg::animBG].valueInt);
	const std::string image = dir.getPathPrefix(getAssetsDir(*cfgLoader->getCfgEmu()) + Constant::getFileSep() + BG_FILENAME) + ".jpg";

	bool found = dir.fileExists(image.c_str());
	if (bgType == BG_IMAGE && found){
		return this->bg_image.loadImage(image.c_str(), this->overlay->format);
	} else {
		this->bg_image.closeImage();
	}
	return false;
}

void GameMenu::checkDisplayOptions(){
	const auto &cfgEmu = getCfgLoader()->getCfgEmu();

	#ifdef SALVIA_GPU_VIDEO
	// Overriding the shader mode if the core has specified something greater than 0. 
	// 0 is actually -1 in the cfg file which represents "Auto"
	const int currentShader = cfgEmu->shaderMode > 0 ? cfgEmu->shaderMode - 1 : *this->current_shader;
	if (cfgLoader->current_video_settings.filter != currentShader){
		XBOX_SelectEffect(currentShader);
		cfgLoader->current_video_settings.filter = currentShader;
	}

	// Overriding the integer scale if the core has specified something greater than 0. 
	// 0 is actually -1 in the cfg file which represents "Auto"
	const bool currentIntegerScale = cfgEmu->integerScale > 0 ? (cfgEmu->integerScale - 1) == 1 : *this->current_integer_scale;
	if (cfgLoader->current_video_settings.integer_scale != currentIntegerScale){
		SDL_XBOX_SetDisplayFullscreen(currentIntegerScale == false);
		cfgLoader->current_video_settings.integer_scale = currentIntegerScale;
	}

	// Overriding the integer scale type if the core has specified something greater than 0. 
	// 0 is actually -1 in the cfg file which represents "Auto"
	const int currentIntegerScaleType = cfgEmu->scaleIntMode > 0 ? cfgEmu->scaleIntMode - 1 : *this->current_integer_scale_type;
	if (cfgLoader->current_video_settings.integer_scale_type != currentIntegerScaleType){
		SDL_XBOX_SetDisplayOverflow(currentIntegerScaleType);
		cfgLoader->current_video_settings.integer_scale_type = currentIntegerScaleType;
	}
	#endif

	// Overriding the aspect ratio if the core has specified something greater than 0. 
	// 0 is actually -1 in the cfg file which represents "Auto"
	float currentRatio = cfgEmu->aspectRatio > 0 ? aspectRatioValues[cfgEmu->aspectRatio - 1] : aspectRatioValues[*this->current_ratio];
	if (cfgLoader->current_video_settings.ratio != currentRatio){
		LOG_DEBUG("SetDisplaySize: ratio=%.3f, tex=%dx%d", currentRatio, cfgLoader->current_video_settings.sw, cfgLoader->current_video_settings.sh);
		#ifdef SALVIA_GPU_VIDEO
		SDL_XBOX_SetDisplaySize(currentRatio);
		#endif
		cfgLoader->current_video_settings.ratio = currentRatio;
	}
}

void GameMenu::drawLoadingProgressBar(SDL_Surface*& screen, const t_progress &progressData) {
	if (!screen) return;

	float progress = progressData.progress;
	SDL_Surface* copia = SDL_ConvertSurface(screen, screen->format, screen->flags);

	// Clamp progress between 0.0 and 1.0
	if (progress < 0.0f) progress = 0.0f;
	if (progress > 1.0f) progress = 1.0f;

	std::string titleMsg = progressData.title.empty() ? LanguageManager::instance()->get("msg.loading") + "..." : progressData.title;
	TTF_Font* fontTitle = Fonts::getFont(Fonts::FONTBIG);

	// Define unified Warm Gold color palette mapped to the screen pixel format
	SDL_PixelFormat* fmt              = screen->format;
	const Uint32 COLOR_BOX_SHADOW      = SDL_MapRGB(fmt, 12, 10, 8);
	const Uint32 COLOR_BOX_BORDER      = SDL_MapRGB(fmt, 247, 221, 114); // Base gold accent
	const Uint32 COLOR_BOX_HEADER_BG   = SDL_MapRGB(fmt, 115, 96, 36);   // Deep warm bronze/gold
	const Uint32 COLOR_BOX_HIGHLIGHT   = SDL_MapRGB(fmt, 255, 242, 180); // Bright pale gold highlight
	const Uint32 COLOR_BOX_BODY_BG     = SDL_MapRGB(fmt, 30, 27, 22);    // Dark warm charcoal
	const Uint32 COLOR_BOX_TRACK_BG    = SDL_MapRGB(fmt, 18, 16, 13);    // Recessed bar track
	const Uint32 COLOR_BOX_TRACK_SHADE = SDL_MapRGB(fmt, 10, 9, 7);      // Inner top shadow for depth
	const Uint32 COLOR_BOX_FILL_TOP    = SDL_MapRGB(fmt, 255, 238, 160); // Bright gold top half
	const Uint32 COLOR_BOX_FILL_BOT    = SDL_MapRGB(fmt, 212, 178, 68);  // Rich gold bottom half
	const Uint32 COLOR_BOX_FILL_GLOW   = SDL_MapRGB(fmt, 255, 250, 220); // Specular highlight line
	const Uint32 COLOR_BOX_GOLD_TEXT   = SDL_MapRGB(fmt, 247, 221, 114); // Percentage text color

	// 1. Measure text dimensions dynamically
	int titleW = 0, titleH = 0;
	Fonts::getSize(fontTitle, titleMsg, titleW, titleH);

	int msgW = 0, msgH = 0;
	TTF_Font* fontMsg = Fonts::getFont(Fonts::FONTSMALL);
	if (!progressData.txt0.empty()) {
		Fonts::getSize(fontMsg, progressData.txt0, msgW, msgH);
	}

	// 2. Define unified layout proportions separating padding/gaps from element heights
	const int screenW        = screen->w;
	const int screenH        = screen->h;
	const int paddingX       = 30;
	const int headerPaddingY = 10;
	const int bodyPaddingY   = 18;
	const int rowGap         = 10;
	const int barH           = progressData.showProgress ? 20 : 0;

	const int percentScale   = 2;
	const int percentRowH    = progressData.showProgress ? 8 * percentScale : 0; // Base glyph height (8px) * scale

	// Window width: 50% of screen, expanding to fit the widest text (title or txt0)
	int minBoxW = screenW / 2;
	if (minBoxW < 380) minBoxW = 380;

	int maxTextW      = (titleW > msgW) ? titleW : msgW;
	int requiredTextW = maxTextW + (paddingX * 2);
	int boxW          = (requiredTextW > minBoxW) ? requiredTextW : minBoxW;
	if (boxW > screenW - 40) boxW = screenW - 40;

	// Calculate total height dynamically by stacking elements and gaps
	int headerH = titleH + (headerPaddingY * 2);
	int bodyH   = bodyPaddingY;
	if (!progressData.txt0.empty()) {
		bodyH += msgH + rowGap;
	}
	bodyH += percentRowH + rowGap + barH + bodyPaddingY;
	int boxH = headerH + bodyH;

	// Center the unified dialog on screen
	int boxX = (screenW - boxW) / 2;
	int boxY = (screenH - boxH) / 2;

	// 3. Drop shadow
	SDL_Rect shadowRect = { static_cast<Sint16>(boxX + 6), static_cast<Sint16>(boxY + 6), static_cast<Uint16>(boxW), static_cast<Uint16>(boxH) };
	SDL_FillRect(screen, &shadowRect, COLOR_BOX_SHADOW);

	// 4. Outer gold border
	SDL_Rect borderRect = { static_cast<Sint16>(boxX - 2), static_cast<Sint16>(boxY - 2), static_cast<Uint16>(boxW + 4), static_cast<Uint16>(boxH + 4) };
	SDL_FillRect(screen, &borderRect, COLOR_BOX_BORDER);

	// 5. Header background (top title bar)
	SDL_Rect headerRect = { static_cast<Sint16>(boxX), static_cast<Sint16>(boxY), static_cast<Uint16>(boxW), static_cast<Uint16>(headerH) };
	SDL_FillRect(screen, &headerRect, COLOR_BOX_HEADER_BG);

	// 6. Subtle top edge highlight
	SDL_Rect topHighlight = { static_cast<Sint16>(boxX), static_cast<Sint16>(boxY), static_cast<Uint16>(boxW), 2 };
	SDL_FillRect(screen, &topHighlight, COLOR_BOX_HIGHLIGHT);

	// 7. Main dialog body background
	SDL_Rect bodyRect = { static_cast<Sint16>(boxX), static_cast<Sint16>(boxY + headerH), static_cast<Uint16>(boxW), static_cast<Uint16>(bodyH) };
	SDL_FillRect(screen, &bodyRect, COLOR_BOX_BODY_BG);

	// 8. Divider line between header and body
	SDL_Rect dividerRect = { static_cast<Sint16>(boxX), static_cast<Sint16>(boxY + headerH), static_cast<Uint16>(boxW), 1 };
	SDL_FillRect(screen, &dividerRect, COLOR_BOX_BORDER);

	// 9. Draw Header Title (centered inside the header)
	int titleX = boxX + (boxW - titleW) / 2;
	int titleY = boxY + headerPaddingY;
	Fonts::drawText(screen, fontTitle, titleMsg.c_str(), titleX, titleY, Constant::colors[clWhite].sdlColor, 0);

	// Track vertical cursor inside the body so layout stays synced with calculated bodyH
	int currentY = boxY + headerH + bodyPaddingY;

	// 9.1 Draw optional message (txt0)
	if (!progressData.txt0.empty()) {
		int msgX = boxX + (boxW - msgW) / 2;
		Fonts::drawText(screen, fontMsg, progressData.txt0.c_str(), static_cast<Sint16>(msgX), static_cast<Sint16>(currentY), Constant::colors[clWhite].sdlColor, 0);
		currentY += msgH + rowGap;
	}

	if (progressData.showProgress){
		// 10. Draw Percentage centered inside the body above the progress bar
		int percentVal = static_cast<int>(progress * 100.0f);
		int percentX   = boxX + (boxW / 2);
		PB_drawPercent(screen, percentVal, percentX, currentY + (percentRowH / 2), percentScale, COLOR_BOX_GOLD_TEXT);
		currentY += percentRowH + rowGap;

		// 11. Draw Progress Bar aligned with the inner margins of the dialog
		int barX = boxX + paddingX;
		int barY = currentY;
		int barW = boxW - (paddingX * 2);

		// Bar outer gold border (1px)
		SDL_Rect barBorderRect = { static_cast<Sint16>(barX - 1), static_cast<Sint16>(barY - 1), static_cast<Uint16>(barW + 2), static_cast<Uint16>(barH + 2) };
		SDL_FillRect(screen, &barBorderRect, COLOR_BOX_BORDER);

		// Bar dark recessed track
		SDL_Rect trackRect = { static_cast<Sint16>(barX), static_cast<Sint16>(barY), static_cast<Uint16>(barW), static_cast<Uint16>(barH) };
		SDL_FillRect(screen, &trackRect, COLOR_BOX_TRACK_BG);

		// Bar inner top shadow
		SDL_Rect innerShadowRect = { static_cast<Sint16>(barX), static_cast<Sint16>(barY), static_cast<Uint16>(barW), 3 };
		SDL_FillRect(screen, &innerShadowRect, COLOR_BOX_TRACK_SHADE);

		// Bar metallic gold fill
		const int innerPad = 2;
		const int maxFillW = barW - (innerPad * 2);
		const int fillH    = barH - (innerPad * 2);
		int fillW          = static_cast<int>(maxFillW * progress);

		if (fillW > 0) {
			int fillX = barX + innerPad;
			int fillY = barY + innerPad;
			int halfH = fillH / 2;

			SDL_Rect fillTopRect = { static_cast<Sint16>(fillX), static_cast<Sint16>(fillY), static_cast<Uint16>(fillW), static_cast<Uint16>(halfH) };
			SDL_FillRect(screen, &fillTopRect, COLOR_BOX_FILL_TOP);

			SDL_Rect fillBotRect = { static_cast<Sint16>(fillX), static_cast<Sint16>(fillY + halfH), static_cast<Uint16>(fillW), static_cast<Uint16>(fillH - halfH) };
			SDL_FillRect(screen, &fillBotRect, COLOR_BOX_FILL_BOT);

			SDL_Rect glowLineRect = { static_cast<Sint16>(fillX), static_cast<Sint16>(fillY), static_cast<Uint16>(fillW), 1 };
			SDL_FillRect(screen, &glowLineRect, COLOR_BOX_FILL_GLOW);
		}
	}

	salviaFlip(gameScreen);
	// Restore the overlay to avoid darkening the scene in subsequent messages
	SDL_BlitSurface(copia, NULL, screen, NULL);
	SDL_FreeSurface(copia);
}



void GameMenu::showMessageBox(const std::string& titleMsg, const std::string& gameMsg){
	t_progress progressData;
	progressData.title = titleMsg;
	progressData.txt0  = gameMsg;
	progressData.showProgress = false;
	drawLoadingProgressBar(overlay, progressData);
}