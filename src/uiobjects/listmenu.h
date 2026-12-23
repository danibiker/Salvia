#pragma once 

#include <fstream>
#include <string>
#include <cmath>
#include <memory>
#include <unordered_map>

#include <uiobjects/object.h>
#include <io/fileprops.h>
#include <image/icons.h>
#include <menus/mameparser.h>
#include <db/romdatabase.h>

using namespace std;


// Estructura para pasar multiples datos al hilo secundario
struct DatosDestruccion {
    std::unordered_map<std::string, GameData> *vectorVacio;
};

class ListMenu : public Object{
    private:
        void clearSelectedText();
		static const int waitTitleMove = 2000;
		static const int textFps = 20;
		static const int frameTimeText = (int)(1000 / textFps);
		// El diccionario principal para mame: <nombre_zip, datos>
		std::unordered_map<std::string, GameData> mameDatabase;
		void loadMameDatabase(ConfigEmu& emu);

		SDL_Surface *selecAlphaRec;
		void drawIconListElem(SDL_Surface *video_page, GameFile *game, SDL_Rect& dstRectIcon);
		void drawNavBar(SDL_Surface *video_page, const SDL_Color& txtColor, TTF_Font *fontMenu, const int& face_h);
		std::string lastTxtNav;
		SDL_Surface *navPath;
		int face_h_big;
		int face_h_small;
		vector<unique_ptr<GameFile>> listGames;
		string lastXmlRoute;

		static void appendSegment(std::string& path, const std::string& seg) {
			if (seg.empty()) return;
			if (!path.empty()) path += " > ";
			path += seg;
		}

    public:
        ListMenu(int screenw, int screenh);
        ~ListMenu();
        
        int marginX;
        int marginY;
        int iniPos;
        int endPos;
        int curPos;
        int listSize;
        int maxLines;
        int layout;
		bool showBottomInfo;
        bool animateBkg;
        bool centerText;
        bool updateAssets;
        int lastSel;
        float pixelShift;

		//To filter games from sqlite
		GameDbFilter gamesDbFilter;

		// Vista filtrada (punteros no propietarios)
		vector<GameFile*> filteredGames;

		t_zipped_file_paths listZipped;
		t_dir_file_paths listDir;
		void zippedToList(int system);
		_inline std::string extractSystem(const std::string &sourceFile);

		GameDataFields gameDataFields;
        static SDL_Surface* imgText;
        
        void clear();
		void clearCache();
        std::size_t getNumGames();
        int getScreenNumLines();
        void setLayout(int layout, int screenw, int screenh);
        void draw(SDL_Surface *video_page, bool haveFocus = true);
        void mapFileToList(const ConfigEmu &emu);
        static bool compareUniquePtrs(const std::unique_ptr<GameFile>& a,
                                const std::unique_ptr<GameFile>& b);
		static bool compareUniquePtrsFast(const std::unique_ptr<GameFile>&,
                                 const std::unique_ptr<GameFile>&);

		static int getCartForSystem(int systemid);
        void filesToList(vector<unique_ptr<FileProps>> &files, ConfigEmu emu);
		void checkFilter(const ConfigEmu *emu);
		void updateDbFilters();
		void applyFilter(const ConfigEmu &emu);
		void resetFilter();
		void sortFilters();

		/** Genera las roms filtradas en filteredGames para que se puedan
		* Mostrar en el listado*/
		void applyDbFilter(const ConfigEmu &emu);

		/** Da valor a los indices de los filtros seleccionados despues de que se haya seleccionado alguno
		* y recargado sus valores */
		void reselectDbFilters();

		/**Updates the db property favorite*/
		bool switchDbFavorite(const ConfigEmu &, const std::string &);
		bool updateGameTime(const ConfigEmu &, const std::string &);

        void resetIndexPos();
        /* Coloca el cursor en newPos y recoloca la ventana visible en un solo
         * paso.  Lo comparten nextPos/prevPos/nextPage/prevPage, que solo se
         * diferencian en el destino que calculan. */
        void moveTo(int newPos);
        void nextPos();
        void prevPos();
        void nextPage();
        void prevPage();
		void navigateLetter(int direction);
		void resizeMarginTop(int addedMargin, int screenH);

		std::string getSelectedFileName();
};

