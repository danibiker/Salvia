#pragma once

#include <SDL.h>
#include <SDL_joystick.h>
#include <io/keyboard.h>
#include <video/HLSLBackground.h>
#include <db/romhistory.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifdef _XBOX
#include <xtl.h>
#else
#include <windows.h>
#endif

extern int launchGame(std::string rompath, bool tmpDelete=true);
extern t_rom_paths romPaths;
extern GameMenu *gameMenu;

struct t_save_status{
	ListStatus* status;
	GameHistory* gh;
	
	t_save_status(){
		status = NULL;
		gh = NULL;
	}

	~t_save_status(){
		if (status != NULL)
			delete status;
		if (gh != NULL)
			delete gh;
	}
};

std::vector<struct MenuStatus> historyNavigation;
void setStatusFromListMenu(ListMenu &listMenu, struct ListStatus &status);


DWORD WINAPI saveToDiskThread(LPVOID lpParam) {
	t_save_status *saveStatus = static_cast<t_save_status *>(lpParam);
	if (!saveStatus) return 1;

	Uint32 time = SDL_GetTicks();
	//Saving the history
	if (saveStatus->gh != NULL){
		RomHistory rh;
		rh.open();
		LOG_DEBUG("RomHistory abierta %d ms", SDL_GetTicks() - time);
		time = SDL_GetTicks();
		rh.beginTransaction();
		rh.insertGame(*saveStatus->gh);
		rh.commitTransaction();
		LOG_DEBUG("RomHistory insertada %d ms", SDL_GetTicks() - time);
		time = SDL_GetTicks();
	}

	if (saveStatus->status != NULL){
		saveStatus->status->saveMenuPos();
		LOG_DEBUG("Posicion del menu guardado %d ms", SDL_GetTicks() - time);
	}

	delete saveStatus;
	return 0;
}

int launch(std::string romToLaunch, bool deleteTmpDir, std::string gameTitle){
	//Launch the game with the proper emulator if the actual is not correct
	gameMenu->launchProgram(romToLaunch);
	//Launch the game if the actual emulator is correct
	if (!romToLaunch.empty()){
		LOG_DEBUG("Launching rom %s", romToLaunch.c_str());
		if (launchGame(romToLaunch, deleteTmpDir)){
			gameMenu->setEmuStatus(EMU_STARTED);
			//Setting the romname to the Faqs downloader menu
			if (gameTitle.empty()){
				gameMenu->configMenus->setGameLoaded(gameTitle);
			} else {
				gameMenu->configMenus->setGameLoaded(romToLaunch);
			}
		}
		return 0;
	}
	return 1;
}

void launchGameHistory(ListMenu &listMenu){
	gameMenu->configMenus->volverMenuInicial();
	gameMenu->clearOverlay();
	OpcionHistory* opc = gameMenu->configMenus->getSelectedHistory();

	if (opc != NULL){
		LOG_DEBUG("About to launch %s from console %s", opc->valor.gameTitle.c_str(), opc->valor.consoleName.c_str());
		if (gameMenu->getCfgLoader()->setCfgEmuForConsoleName(opc->valor.consoleName) != NULL){
			std::string rompath;
			FILE_STATUS fs = FS_ZIP_EXTRACT_ERROR;
			std::string lowerLongFilename = opc->valor.longFileName;
			Constant::lowerCase(&lowerLongFilename);

			if (lowerLongFilename.find("@") != std::string::npos && lowerLongFilename.find(".zip") != std::string::npos){
				listMenu.listZipped.dir = opc->valor.longFileName.substr(0, opc->valor.longFileName.find("@"));
				std::string zipAndContent = opc->valor.longFileName.substr(listMenu.listZipped.dir.length());
				listMenu.listZipped.file = zipAndContent.substr(0, zipAndContent.find_first_of("/\\"));
				std::string content = zipAndContent.substr(listMenu.listZipped.file.length());
				std::vector<string> internalPathInZip = Constant::split(content, Constant::getFileSep());

				for (std::size_t i=0; i < internalPathInZip.size(); i++){
					LOG_DEBUG("path: %s", internalPathInZip.at(i).c_str());
					if (i < internalPathInZip.size() - 1){
						listMenu.listZipped.cd(internalPathInZip.at(i));
					} else {
						//Uncompress the file selected
						fs = gameMenu->listableZip(listMenu, FS_ZIP_CD, internalPathInZip.at(i));
					}
				}

				if (fs == FS_ZIP_FILE_EXTRACTED){
					//List the compressed folder contents. We have already filled the internalPath, so we don't need
					//to specify a filename or directory to scan
					gameMenu->listableZip(listMenu, FS_ZIP_CD, "");
					//Set the rompath to the extracted file
					rompath = listMenu.listZipped.extractedFile;
				}
			} else {
				rompath = opc->valor.longFileName;
				gameMenu->loadEmuCfg(listMenu);
			}

			if (!rompath.empty()){
				ListStatus status;
				setStatusFromListMenu(listMenu, status);
				status.saveMenuPos();
				launch(rompath, true, opc->valor.gameTitle);
			} else {
				LOG_DEBUG("File not found %s", rompath.c_str());
				gameMenu->showSystemMessage(Constant::string_format(LanguageManager::instance()->get("msg.error.history.filenotfound"), rompath.c_str()), 3000);
			}
		} else {
			LOG_DEBUG("Error finding emulator for console %s", opc->valor.consoleName.c_str());
			gameMenu->showSystemMessage(Constant::string_format(LanguageManager::instance()->get("msg.error.history.systemnotfound"), opc->valor.consoleName.c_str()), 3000);
		}
	}
}

/**
*
*/
bool processActions(GameMenu*& gameMenu, t_option_action &optionAction, ListMenu &listMenu){
	bool ret = false;	
	
	if (optionAction.option == OPC_SAVESTATE){
		const char *filepath = (const char *) optionAction.elem;
		int iPosSlot = optionAction.indexSelected;
		dirutil dir;

		if (iPosSlot >= 0 && iPosSlot < MAX_SAVESTATES) {
			switch(optionAction.action){
				case ASK_CARGAR:
					LOG_DEBUG("Peticion cargar Partida: %s", filepath);
					gameMenu->statesSram.saveContext.g_currentSlot = iPosSlot;
					gameMenu->statesSram.loadState();
					gameMenu->setEmuStatus(EMU_STARTED);
					gameMenu->configMenus->resetStatus();
					gameMenu->clearOverlay();
					ret = true;
					break;
				case ASK_GUARDAR:
					LOG_DEBUG("Peticion guardar Partida: %s", filepath);
					gameMenu->statesSram.saveContext.g_currentSlot = iPosSlot;
					gameMenu->statesSram.saveContext.action_postponed.cycles = 1;
					gameMenu->statesSram.saveContext.action_postponed.action = SAVE_STATE;
					gameMenu->setEmuStatus(EMU_STARTED);
					gameMenu->configMenus->resetStatus();
					gameMenu->clearOverlay();
					break;
				case ASK_ELIMINAR:
					LOG_DEBUG("Peticion eliminar Partida: %s", filepath);
					dir.borrarArchivo(filepath);
					dir.borrarArchivo(std::string(filepath) + ".png");
					gameMenu->configMenus->resetStatus();
					gameMenu->configMenus->poblarPartidasGuardadas(gameMenu->getCfgLoader(), romPaths.rompath);
					break;
			}
		}
	} else if(gameMenu->configMenus->getStatus() == EXIT_CONFIG) {
		gameMenu->configMenus->resetStatus();
		gameMenu->clearOverlay();
		gameMenu->setEmuStatus(gameMenu->getLastStatus());
	} else if(gameMenu->configMenus->getStatus() == START_SCRAPPING) {
		gameMenu->configMenus->volverMenuInicial();
		gameMenu->clearOverlay();
		gameMenu->startScrapping();
	} else if (gameMenu->configMenus->getStatus() == UPDATE_DB){
		gameMenu->configMenus->volverMenuInicial();
		gameMenu->clearOverlay();
		gameMenu->updateDb();
	} else if (gameMenu->configMenus->getStatus() == LAUNCH_GAME_HISTORY){
		launchGameHistory(listMenu);
	} else if (gameMenu->configMenus->getStatus() == EXIT_EMULATION){
		gameMenu->running = false;
	} 

	gameMenu->joystick->inputs.clearAll();
	if (optionAction.elem) {
		free(optionAction.elem);
		optionAction.elem = NULL;
	}
	return ret;
}

inline void procesarOverlayTeclado(){
	if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_UP)){
		gameMenu->keyb->prevRow();
	} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_DOWN)){
		gameMenu->keyb->nextRow();
	} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_LEFT)){
		gameMenu->keyb->prevCol();
	} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_RIGHT)){
		gameMenu->keyb->nextCol();
	}
}

static void popBackUtf8(std::string& s) {
    if (s.empty()) return;
    std::size_t pos = s.size() - 1;
    while (pos > 0 && (s[pos] & 0xC0) == 0x80)
        pos--;  // saltar bytes de continuacion
    s.erase(pos);
}

inline int getPressedButton(){
	int pressedButton = -1;

	// 1. OBTENER ESTADOS DE LOS BOTONES CARDINALES
	bool up    = gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_UP);
	bool down  = gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_DOWN);
	bool left  = gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_LEFT);
	bool right = gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_RIGHT);

	// 2. DETECTAR DIAGONALES PRIMERO (Combinación de dos ejes)
	if (up && left)          pressedButton = JOY_BUTTON_UPLEFT;
	else if (up && right)     pressedButton = JOY_BUTTON_UPRIGHT;
	else if (down && left)    pressedButton = JOY_BUTTON_DOWNLEFT;
	else if (down && right)   pressedButton = JOY_BUTTON_DOWNRIGHT;
    
	// 3. DETECTAR CARDINALES SI NO HUBO DIAGONAL (Un solo eje)
	else if (up)              pressedButton = JOY_BUTTON_UP;
	else if (down)            pressedButton = JOY_BUTTON_DOWN;
	else if (left)            pressedButton = JOY_BUTTON_LEFT;
	else if (right)           pressedButton = JOY_BUTTON_RIGHT;

	return pressedButton;
}

inline int procesarGeneralConfig(ListMenu &listMenu){
	bool changeInConf = false;
	const TipoOpcion type = gameMenu->configMenus->getMenuType();
	
	if (type == OPC_SHOW_IMG && !gameMenu->configMenus->imageFaq.isTamAuto()){
		//Handling FAQ image movement
		gameMenu->configMenus->imageFaq.softMove(gameMenu->gameTicks.dt, getPressedButton());
	} else if (type == OPC_FAQ_SEARCH || type == OPC_FAQ_SELECT || type == OPC_FAQ_TXT || type == OPC_SHOW_TXT || type == OPC_HISTORY){
		//Handling non modificable menu options
		if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_UP)){
			gameMenu->configMenus->prevPos();
		} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_DOWN)){
			gameMenu->configMenus->nextPos();
		} 
		if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_LEFT)){
			gameMenu->configMenus->prevPage();
		} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_RIGHT)){
			gameMenu->configMenus->nextPage();
		}
	} else {
		//Handling modificable menu options
		if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_UP)){
			gameMenu->configMenus->prevPos();
		} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_DOWN)){
			gameMenu->configMenus->nextPos();
		}

		if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_LEFT)){
			gameMenu->configMenus->cambiarValor(-1);
			changeInConf = true;
			gameMenu->configMenus->options_changed_flag = gameMenu->configMenus->isCoreOptions();
		} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_RIGHT)){
			gameMenu->configMenus->cambiarValor(1);
			changeInConf = true;
			gameMenu->configMenus->options_changed_flag = gameMenu->configMenus->isCoreOptions();
		}
	}

	if (gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_A)){
		t_option_action optionAction;
		std::string message = gameMenu->configMenus->confirmar(&optionAction);
		if (processActions(gameMenu, optionAction, listMenu)){
			return 1;
		}
		if (!message.empty()){
			gameMenu->showSystemMessage(message, 3000);
		}
		changeInConf = true;
	} else if (gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_B)){
		gameMenu->configMenus->volver();
	}

	int& retro_key = gameMenu->joystick->inputs.last_key_processed.key;
	if (retro_key != -1){
		t_key_input *keyInput = &gameMenu->joystick->inputs.keyboard_state[retro_key];
		LOG_DEBUG("keyInput->keyjoydown: %d, %d, %d->%c", keyInput->key, keyInput->keyMod, keyInput->unicode, keyInput->unicode);
		//Reset the last key pressed
		retro_key = -1;

		Menu* menuActual = gameMenu->configMenus->obtenerMenuActual();
		if ((int)menuActual->opciones.size() > menuActual->seleccionado && menuActual->opciones[menuActual->seleccionado]->tipo == OPC_SHOW_TXT_VAL){
			OpcionTxtAndValue *OptSel = static_cast<OpcionTxtAndValue *>(menuActual->opciones[menuActual->seleccionado]);

			if (!OptSel->editable){
				return 0;
			}
			
			if (keyInput->key == RETROK_RETURN){
				//Actualizamos el valor realmente en CFG::
				if (OptSel->cfgKey < cfg::MAIN_CFG_MAX){
					CfgLoader::configMain[OptSel->cfgKey].setPropValue(OptSel->tmpValue);
				} 
				//Volvemos a dejar el valor ofuscado si aplica
				if (OptSel->isPassword)
					OptSel->valor = PASS_MASK;
			} else if (keyInput->key == RETROK_DELETE){
				OptSel->tmpValue.clear();
				OptSel->valor = OptSel->tmpValue;
				LOG_DEBUG("Modificando valor del menu");
			} else if (keyInput->key == RETROK_BACKSPACE){
				if (!OptSel->valor.empty()){
					popBackUtf8(OptSel->tmpValue);
				}
				OptSel->valor = OptSel->tmpValue;
				LOG_DEBUG("Modificando valor del menu");
			} else if (keyInput->key >= RETROK_SPACE && keyInput->unicode > 0){
				OptSel->tmpValue += Constant::unicodeToUtf8String(keyInput->unicode);
				OptSel->valor = OptSel->tmpValue;
				LOG_DEBUG("Modificando valor del menu");
			}
		}
	}

	if (changeInConf || gameMenu->configMenus->options_changed_flag){
		gameMenu->processConfigChanges();
	}

	// Overscan del overlay: monitorea cambios en los valores de config
	// y actualiza el vertex buffer del overlay en caliente.
	if (gameMenu->configMenus->isOverscanmenu()){
		static int last_ovs_x = 0, last_ovs_y = 0;
		int cur_x = CfgLoader::configMain[cfg::overscan_x].valueInt;
		int cur_y = CfgLoader::configMain[cfg::overscan_y].valueInt;
		if (last_ovs_x != cur_x || last_ovs_y != cur_y){
			SDL_XBOX_SetOverscan(cur_x, cur_y);
			last_ovs_x = cur_x;
			last_ovs_y = cur_y;
		}
	}

	return 0;
}

void restoreHistory(ListMenu &listMenu){
	if (!historyNavigation.empty()){
		MenuStatus ms = historyNavigation.back();
		historyNavigation.pop_back();
		listMenu.iniPos = ms.iniPos;
		listMenu.endPos = ms.endPos;
		listMenu.curPos = ms.curPos;
	} else {
		listMenu.resetIndexPos();
	}
}

void setStatusFromListMenu(ListMenu &listMenu, struct ListStatus &status){
	status.emuLoaded = gameMenu->getCfgLoader()->emuCfgPos;
    status.iniPos = listMenu.iniPos;
    status.endPos = listMenu.endPos;
    status.curPos = listMenu.curPos;
    status.maxLines = listMenu.maxLines;
    status.layout = listMenu.layout;
    status.animateBkg = listMenu.animateBkg;
	status.posManufacturer = listMenu.gameDataFields.getPosManufacturer();
	status.posSystem = listMenu.gameDataFields.getPosSystem();
	status.posYear = listMenu.gameDataFields.getPosYear();
	status.onlyParents = listMenu.gameDataFields.isOnlyParents();
	status.onlyFavorites = listMenu.gameDataFields.isOnlyFavorites();
	//Guardando los datos si se ha seleccionado un fichero zip
	strcpy_s(status.zipname, sizeof(status.zipname), (listMenu.listZipped.dir + Constant::getFileSep() + listMenu.listZipped.file).c_str());
	strcpy_s(status.zippedPath, sizeof(status.zippedPath), listMenu.listZipped.getInternalDir().c_str());
	//Guardando los datos cuando se selecciona un directorio relativo al directorio de roms del emulador
	strcpy_s(status.relativePath, sizeof(status.relativePath), listMenu.listDir.getRelativePath().c_str());
}

void startSaveThread(ListMenu &listMenu, const std::string& romToLaunch, const FILE_STATUS& fs){
	GameFile *game = NULL;
	ConfigEmu* emu = gameMenu->getCfgLoader()->getCfgEmu();

	if (listMenu.curPos >= 0 && listMenu.curPos < (int)listMenu.filteredGames.size()){
		game = listMenu.filteredGames.at(listMenu.curPos);
	} else {
		return;
	}

	//Update the startPlaying counter
	game->startPlaying = SDL_GetTicks();

	t_save_status* saveStatus = new t_save_status();
	saveStatus->status = new ListStatus();
	setStatusFromListMenu(listMenu, *saveStatus->status);

	saveStatus->gh = new GameHistory();
	if (!game->gameTitle.empty()){
		saveStatus->gh->gameTitle = game->gameTitle;
	} else {
		saveStatus->gh->gameTitle = dirutil::getFileNameNoExt(romToLaunch);
	}

	if (fs == FS_DIR_ISFILE){
		saveStatus->gh->longFileName = romToLaunch;
	} else if (fs == FS_ZIP_FILE_EXTRACTED){
		saveStatus->gh->longFileName = listMenu.listZipped.dir + listMenu.listZipped.file + Constant::getFileSep() 
			+ listMenu.listZipped.getInternalDir() + dirutil::getFileName(romToLaunch);
	}
	saveStatus->gh->consoleName = emu->name;

	/**TODO: Do it properly in a thread*/
	//HANDLE hSaveToDiskThread = CreateThread(NULL, 0, saveToDiskThread, saveStatus, CREATE_SUSPENDED, NULL);
	//if (hSaveToDiskThread) {
	//	Constant::setup_and_run_thread(hSaveToDiskThread, IO_THREAD, true);
	//} else {
	//	delete saveStatus;
	//}
	saveToDiskThread(saveStatus);
}

void freeMenuMemory(ListMenu &listMenu){
	listMenu.clearCache();
	gameMenu->clearMenuImages();
}

int procesarAccionesMenu(ListMenu &listMenu){
	//Avanzamos uno a uno por el menu
	if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_UP)){
		listMenu.prevPos();
	} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_DOWN)){
		listMenu.nextPos();
	} 
			
	//Avanzamos pagina a pagina por el menu
	if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_LEFT)){
		listMenu.prevPage();
	} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_RIGHT)){
		listMenu.nextPage();
	} 
	
	//Navegamos a la siguiente letra
	if (gameMenu->joystick->inputs.getAnyTap(0, JOY_AXIS_R2)){
		listMenu.navigateLetter(1);
	}

	//Navegamos a la anterior letra
	if (gameMenu->joystick->inputs.getAnyTap(0, JOY_AXIS_L2)){
		listMenu.navigateLetter(-1);
	}

	//Boton volver
	if (gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_B)){
		if (listMenu.listZipped.cdBack()){
			gameMenu->listableZip(listMenu, FS_ZIP_CD_BACK, "");
		} else if (listMenu.listDir.cdBack()){
			gameMenu->listableDir(listMenu, FS_DIR_BACK);
		} else {
			gameMenu->loadEmuCfg(listMenu);
			listMenu.listZipped.clear();
			//Reseteamos el tamanyo de la lista para no mostrar la ruta relativa
			//en el caso de que estuviesemos mostrando el contenido de un directorio
			//o un fichero comprimido
			listMenu.setLayout(LAYBOXES, gameMenu->overlay->w, gameMenu->overlay->h);
		}
		//Cambiamos el tamanyo del listado para poder mostrar la ruta relativa de directorios
		restoreHistory(listMenu);
	}

	//Boton aceptar
	if (gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_A)){
		if ((std::size_t)listMenu.curPos >= listMenu.filteredGames.size()){
			LOG_ERROR("List is empty or position is wrong");
			return 1;
		}

		//Save the actual positions to the history to be able to step back and highlight the proper menu
		MenuStatus ms = {listMenu.iniPos, listMenu.endPos, listMenu.curPos, 0, 0, 0, NULL};

		std::string romToLaunch;
		bool deleteTmpDir = true;
		GameFile *game = NULL;
		ConfigEmu* emu = gameMenu->getCfgLoader()->getCfgEmu();

		if (listMenu.curPos >= 0 && listMenu.curPos < (int)listMenu.filteredGames.size()){
			game = listMenu.filteredGames.at(listMenu.curPos);
		} else {
			return 1;
		}

		Uint32 time = SDL_GetTicks();
		//Call to listableZip to load a zip with games inside. The name of the file 
		//should start with the character "@"
		FILE_STATUS fs = gameMenu->listableZip(listMenu, FS_ZIP_CD, listMenu.getSelectedFileName());
		
		if (fs == FS_ZIP_NAVIGATION){
			//Case navigating inside the zip structure	
			historyNavigation.push_back(ms);
			return 1;
		} else if (fs == FS_ZIP_EXTRACT_ERROR){
			//Case for extraction errors
			LOG_ERROR("Error extracting rom from zip file %s", listMenu.listZipped.file.c_str());
			return 1;
		} else if (fs == FS_ZIP_FILE_EXTRACTED){
			//Case when a file is succesfully extracted onto the filesystem
			LOG_DEBUG("Launching extracted rom %s", listMenu.listZipped.extractedFile.c_str());
			romToLaunch = listMenu.listZipped.extractedFile;
			deleteTmpDir = false;
		} else {
			//It's not a zip file. Try to list if it's a directory
			fs = gameMenu->listableDir(listMenu, FS_DIR_CD);
			if (fs == FS_DIR_ISFILE){
				if (emu->menu_directory_recursive){
					romToLaunch = listMenu.listDir.file;
				} else {
					romToLaunch = dirutil::getPathPrefix(listMenu.listDir.getRelativePath(), listMenu.listDir.dir);
					romToLaunch = dirutil::getPathPrefix(listMenu.listDir.file, romToLaunch);
				}
			} else {
				//Navigating the directory
				historyNavigation.push_back(ms);
				return 1;
			}
		}
		LOG_DEBUG("Tiempo de navegacion %d ms", SDL_GetTicks() - time);

		//Starting the thread to save the menu position and the history in the database
		startSaveThread(listMenu, romToLaunch, fs);

		if (launch(romToLaunch, deleteTmpDir, game->gameTitle) == 0){
			freeMenuMemory(listMenu);
			return 0;
		}
	}

	//Mostramos la primera imagen del art del juego
	const int sdlBtnModif = gameMenu->joystick->inputs.mapperHotkeys.getSdlBtn(0, HK_MODIFIER);
	if ((sdlBtnModif == -1 || !gameMenu->joystick->inputs.getSdlBtn(0, sdlBtnModif)) && gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_Y) && gameMenu->someImageLoaded()) {
		gameMenu->findFirstImage();
		gameMenu->setEmuStatus(EMU_MENU_IMAGE_VIEWER);
	}

	//Mostramos el filtro de juegos
	if (gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_L3)){
		gameMenu->setEmuStatus(EMU_MENU_FILTER);
	}

	//Marcamos el juego como favorito
	if (gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_R3) 
		 && listMenu.curPos >= 0 && (std::size_t)listMenu.curPos < listMenu.filteredGames.size()){
		if (gameMenu->getCfgLoader()->getCfgEmu()->use_rom_file){
			auto& game = listMenu.filteredGames.at(listMenu.curPos);
			game->isFavorite = listMenu.switchDbFavorite(*gameMenu->getCfgLoader()->getCfgEmu(), game->longFileName);
		} else {
			gameMenu->showLangSystemMessage("msg.favorite.notavailable", 3000);
		}
	}

	return 1;
}

int processInputs(GameMenu*& gameMenu, ListMenu &listMenu, bool generalConfig){
	int res = 1;

	if (gameMenu->configMenus->getStatus() == POLLING_INPUTS){
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			switch (event.type) {
				
				case SDL_QUIT:
					gameMenu->running = false;
					break;
				case SDL_JOYBUTTONDOWN:
					//LOG_INFO("Boton detectado: ID %d", (int)event.jbutton.button);
					gameMenu->configMenus->updateButton(event, KEY_JOY_BTN); //event.jbutton.button
					if (gameMenu->configMenus->isFrontendKeysMenu()){
						gameMenu->joystick->setInfoButtons();
					}
					break;
				case SDL_JOYHATMOTION:
					//LOG_INFO("hat detectado: ID %d", (int)event.jhat.value);
					if (event.jhat.value != 0){ //Solo en el momento del joydown
						gameMenu->configMenus->updateButton(event, KEY_JOY_HAT); //event.jhat.value
                    }
                    break;
				case SDL_JOYAXISMOTION:
					//LOG_INFO("axis detectado: value %d axis: %d", (int)event.jaxis.value, (int)event.jaxis.axis);
					/* El eje en la misma numeracion que ve pollKeys en el juego (perfil
					 * del mando): si no, lo asignado aqui no casaria con lo que llega. */
					gameMenu->joystick->remapAxisEvent(event);
					gameMenu->configMenus->updateAxis(event); //event.jaxis.value, event.jaxis.axis
					break;
				default:
					break;
			}
		}
		
	} else {
		gameMenu->joystick->pollKeys(gameMenu->getEmuStatus());
		/* Drenar tambien aqui los ratones extra: sus acumuladores viven en el
		 * plugin y siguen creciendo mientras no se lean, asi que sin esto la mira
		 * pegaria un salto al volver del menu. */
		{
			SDL_Surface* ms = gameMenu->getMouseSurface();
			gameMenu->joystick->updateMice(ms ? ms->w : 0, ms ? ms->h : 0);
		}

		if (gameMenu->isOnscreenKeybEnabled()){
			//Se procesan las acciones del teclado que se muestra en un overlay. Solo MSX y SPECTRUM
			procesarOverlayTeclado();
		} else if (generalConfig){
			//Se procesan las acciones del menu de configuracion general
			if (procesarGeneralConfig(listMenu) == 1)
				return 1;
		} else if (gameMenu->getEmuStatus() == EMU_MENU_FILTER){
			Menu *menuFilter = gameMenu->configMenus->menuGameFilter;
			ConfigEmu *cfgEmu = gameMenu->getCfgLoader()->getCfgEmu();
			
			if (gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_B) || gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_L3)) {
				//Boton L3 o B para cancelar
				gameMenu->setEmuStatus(gameMenu->getLastStatus());
			} else if (gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_A)) {
				//Boton A para cambiar las opciones de booleanos
				if ((std::size_t)menuFilter->seleccionado < menuFilter->opciones.size() && menuFilter->opciones[menuFilter->seleccionado]->tipo == OPC_BOOLEANA){
					OpcionBool* b = (OpcionBool*)menuFilter->opciones[menuFilter->seleccionado];
					*b->valor = !*b->valor;
				} 
				listMenu.checkFilter(cfgEmu);
			} else if (gameMenu->joystick->inputs.getBtnTap(0, JOY_BUTTON_X)) {
				//Boton X para resetear el filtro
				if (menuFilter->opciones[menuFilter->seleccionado]->tipo == OPC_LISTA_REF){
					OpcionListaRef* l = (OpcionListaRef*)menuFilter->opciones[menuFilter->seleccionado];
					*l->indice = -1;
				}
				listMenu.checkFilter(cfgEmu);
			} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_RIGHT)) {
				//Boton Derecho para cambiar las opciones de listas
				if (menuFilter->opciones[menuFilter->seleccionado]->tipo == OPC_LISTA_REF){
					OpcionListaRef* l = (OpcionListaRef*)menuFilter->opciones[menuFilter->seleccionado];
					auto items = *l->items;
					if (items.empty() || *l->indice == (int)items.size() - 1){
						*l->indice = -1;
						listMenu.checkFilter(cfgEmu);
					} else if (items.size() > 0){
						*l->indice = (*l->indice + 1) % (int)items.size();
						listMenu.checkFilter(cfgEmu);
					}
				}
			} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_LEFT)) {
				//Boton Izquierdo para cambiar las opciones de listas
				if (menuFilter->opciones[menuFilter->seleccionado]->tipo == OPC_LISTA_REF){
					OpcionListaRef* l = (OpcionListaRef*)menuFilter->opciones[menuFilter->seleccionado];
					auto items = *l->items;
					if (items.empty() || *l->indice == 0){
						*l->indice = -1;
						listMenu.checkFilter(cfgEmu);
					} else if (items.size() > 0){
						if (*l->indice == -1){
							*l->indice = items.size() - 1;
						} else {
							*l->indice = *l->indice - 1;
						}
						listMenu.checkFilter(cfgEmu);
					}
				}
			} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_DOWN) && !menuFilter->opciones.empty()) {
				menuFilter->seleccionado = (menuFilter->seleccionado + 1) % (int)menuFilter->opciones.size();
			} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_UP) && !menuFilter->opciones.empty()) {
				menuFilter->seleccionado = (menuFilter->seleccionado + (int)menuFilter->opciones.size() - 1)
										  % (int)menuFilter->opciones.size();
			} 
		} else if (gameMenu->getEmuStatus() == EMU_MENU_IMAGE_VIEWER){
			if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_Y) || gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_B)) {
				gameMenu->setEmuStatus(gameMenu->getLastStatus());
				gameMenu->selectedFsImage = 0;
				return 0;
			} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_RIGHT)) {
				gameMenu->nextImageLoaded();
			} else if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_LEFT)) {
				gameMenu->prevImageLoaded();
			}
			return 1;
		} else {
			//Acciones sobre listMenu
			if (procesarAccionesMenu(listMenu) == 0)
				return 0;
		}
	
		const bool showEmpty = CfgLoader::configMain[cfg::showEmptyEmulators].valueBool;
		CfgLoader *cfg = gameMenu->getCfgLoader();
		const int firstPos = cfg->emuCfgPos;

		if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_R) && gameMenu->getEmuStatus() == EMU_MENU){
			listMenu.listZipped.clear();
			listMenu.listDir.clear();
			listMenu.resizeMarginTop(0, gameMenu->overlay->h);

			do{
				cfg->getNextCfgEmu();
				gameMenu->loadEmuCfg(listMenu);
			} while (listMenu.getNumGames() == 0 && cfg->emuCfgPos != firstPos && !showEmpty && !cfg->getCfgEmu()->generalConfig);

			//Set the keyboard layout
			gameMenu->keyb->setKeyboardLayout(cfg->getCfgEmu()->keyboard_type, gameMenu->overlay->w, gameMenu->overlay->h);
		}

		if (gameMenu->joystick->inputs.getAnyTap(0, JOY_BUTTON_L) && gameMenu->getEmuStatus() == EMU_MENU){
			listMenu.listZipped.clear();
			listMenu.listDir.clear();
			listMenu.resizeMarginTop(0, gameMenu->overlay->h);
			
			do {
				cfg->getPrevCfgEmu();
				gameMenu->loadEmuCfg(listMenu);
			} while (listMenu.getNumGames() == 0 && cfg->emuCfgPos != firstPos && !showEmpty && !cfg->getCfgEmu()->generalConfig);

			//Set the keyboard layout
			gameMenu->keyb->setKeyboardLayout(cfg->getCfgEmu()->keyboard_type, gameMenu->overlay->w, gameMenu->overlay->h);
		}

		listMenu.updateAssets = gameMenu->joystick->inputs.getAnyReleased(0, JOY_BUTTON_UP) ||
				gameMenu->joystick->inputs.getAnyReleased(0, JOY_BUTTON_DOWN) ||
				gameMenu->joystick->inputs.getAnyReleased(0, JOY_BUTTON_LEFT) ||
				gameMenu->joystick->inputs.getAnyReleased(0, JOY_BUTTON_RIGHT)||
				gameMenu->joystick->inputs.getAnyReleased(0, JOY_BUTTON_L)    ||
				gameMenu->joystick->inputs.getAnyReleased(0, JOY_BUTTON_R)    ||
				gameMenu->gameTicks.ticks == 0;

		//Comprobamos si estando actualmente mostrando los menus, si hemos pulsado otra vez Select + Y
		//que es el hotkey por defecto para mostrar el overlay. Pero en este caso lo usamos para volver
		//al juego
		if (HK_VIEW_MENU == gameMenu->joystick->hotkeys->procesarHotkeys(&gameMenu->joystick->inputs)){
			if (gameMenu->getLastStatus() == EMU_STARTED){
				//Si ya habiamos iniciado el juego, limpiamos el overlay
				gameMenu->clearOverlay();
				//Volvemos al juego
				gameMenu->setEmuStatus(gameMenu->getLastStatus());
				//Make some space freeing some memory used by the menu
				freeMenuMemory(listMenu);
				//Update the startPlaying counter
				if (listMenu.curPos >= 0 && listMenu.curPos < (int)listMenu.filteredGames.size()){
					auto& game = listMenu.filteredGames.at(listMenu.curPos);
					game->startPlaying = SDL_GetTicks();
				}
			}
			return 0;
		}
		gameMenu->running = !gameMenu->joystick->evento.quit && gameMenu->running;
	}
	return res;
}

/**
 * Shows the background and all the menu elements
 */
void updateMenuScreen(TileMap*& tileMap, GameMenu*& gameMenu, ListMenu &listMenu){
	static uint32_t lastTime = SDL_GetTicks();
	cfg::t_cfg_props* cfg = gameMenu->getCfgLoader()->configMain;
	ConfigEmu *emu = gameMenu->getCfgLoader()->getCfgEmu();

	ANIM_BACKGROUNDS bgType = static_cast<ANIM_BACKGROUNDS>(gameMenu->getCfgLoader()->configMain[cfg::animBG].valueInt);

	if (processInputs(gameMenu, listMenu, emu->generalConfig) == 1 && gameMenu->getEmuStatus() != EMU_STARTED){
		//Draw the background
		if (listMenu.animateBkg && bgType >= BG_HLSL && bgType < BG_NONE){
			//El flag del fondo HLSL es estado retenido (se fija en setEmuStatus/
			//arranque/callback del menu); aqui solo limpiamos el overlay para
			//redibujar el menu con transparencia sobre el fondo GPU.
			gameMenu->clearOverlay();
		} else if (listMenu.animateBkg && bgType == BG_TILES){
			tileMap->draw(gameMenu->overlay);
			if (SDL_GetTicks() - lastTime > bkgFrameTimeTick && (lastTime = SDL_GetTicks()) > 0){
				tileMap->incSpeed();
			}
		} else if (bgType == BG_IMAGE && gameMenu->bg_image.hasImage()){
			gameMenu->bg_image.printImage(gameMenu->overlay);
		} else if ((cfg[cfg::enableAchievements].valueBool && cfg[cfg::hardcoreRA].valueBool) || !gameMenu->bg_screenshot){
			gameMenu->fillOverlay(clBackground);
		} else if (gameMenu->bg_screenshot){
			SDL_BlitSurface(gameMenu->bg_screenshot, NULL, gameMenu->overlay, NULL);
		} else {
			gameMenu->fillOverlay(clBackground);
		}

		//Draw the menu
		gameMenu->refreshScreen(listMenu);
	}
}

/**
* Shows a menu to edit the options while being ingame
*/
void updateMenuOverlay(GameMenu*& gameMenu, ListMenu &listMenu){
	processInputs(gameMenu, listMenu, true);
	if (gameMenu->getEmuStatus() == EMU_MENU_OVERLAY){
		cfg::t_cfg_props* cfg = gameMenu->getCfgLoader()->configMain;
		//Si el modo hardcore esta activado, o no hay captura de pantalla, mostramos el menu en negro
		if ((cfg[cfg::enableAchievements].valueBool && cfg[cfg::hardcoreRA].valueBool) || !gameMenu->bg_screenshot){
			gameMenu->fillOverlay(clBackground);
		} else if (gameMenu->bg_screenshot){
			SDL_BlitSurface(gameMenu->bg_screenshot, NULL, gameMenu->overlay, NULL);
		} 
		gameMenu->configMenus->draw(gameMenu->overlay);
		gameMenu->showScrapProcess(listMenu);
		gameMenu->showUpdateDbProcess(listMenu);
	}
}	
