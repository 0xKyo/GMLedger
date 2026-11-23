#pragma once
#include "core/NpcGen.h"
#include <array>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/Settings.h"
#include "core/Project.h"
#include "doc/Document.h"
#include "imgui.h"
#include "ui/HexTiles.h"
#include "ui/ImageCache.h"
#include "ui/MarkdownView.h"
#include "ui/RichEdit.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

struct SDL_Window;

namespace dw {

// Opciones de línea de comandos (útiles para pruebas y capturas)
struct Cli {
  std::string project;      // --project <carpeta>
  std::string screenshot;   // --screenshot <archivo.png>
  std::string select;       // --select <nombre de entidad>
  std::string map;          // --map <nombre de mapa>
  std::string show;         // --show graph,party,player,initiative,settings,palette
  std::string theme;        // --theme oscuro|claro|pergamino
  std::string exportKind;   // --export md|pdf  (exporta el libro y sale)
  std::string script;       // --script <archivo>: entrada simulada para pruebas
  std::string userData;     // --user-data <carpeta>: ajustes/layout aislados (tests)
  std::string lang;         // --lang es|en: idioma de esta ejecución
  std::string notesMode;    // --notes edit|preview|split
  int frames = 0;           // --frames N (con --screenshot: frames antes de capturar)
  bool exitAfter = false;   // --exit
  bool resetLayout = false; // --reset-layout
};

enum class DialogPurpose { OpenProject, NewProject, PickPortrait, NewMapImage, ExportBook, ExportPdf, InsertImage };

// ------------------------------------------------------------------------------------------ estados de paneles

struct MapViewState {
  enum class Tool { Select, Pan, Pen, Erase, Pin, Token, Measure, FogReveal, FogHide, FogRectReveal, FogRectHide, Terrain, Fill, Zone, Road, River, RouteErase };
  enum class SelKind { None, Pin, Token, Route };

  float panX = 0, panY = 0, zoom = 1.0f;
  bool needFit = true;
  int fitFrames = 0;
  int focusCol = -1, focusRow = -1;  // hexágono resaltado por «Ver en el mapa» (hasta Esc o hasta pedir otro)
  int focusFrames = 0;               // frames que quedan para centrar la vista en él (el tamaño del lienzo se asienta tras abrir el panel)
  ImVec2 canvasPos{}, canvasSize{};
  Tool tool = Tool::Select;
  SelKind selKind = SelKind::None;
  std::string selId;

  bool drawing = false;
  std::vector<std::array<float, 2>> stroke;
  bool dragging = false;
  ImVec2 dragGrab{};
  bool measuring = false;
  ImVec2 measA{}, measB{};
  float lastMeasurePx = 0;
  bool rectDragging = false;
  ImVec2 rectA{};
  std::array<float, 2> lastFog{-1e9f, -1e9f};

  float brush = 90;
  std::string penColor = "#ff5050";
  float penWidth = 3;
  bool snap = true;
  bool showGrid = true, showStrokes = true, showTokens = true, showPins = true, showFog = true;
  float calibrateValue = 10;
  std::string newPinIcon = "pin";

  // mapa hexagonal (herramientas Terrain y Fill)
  char hexBiome = 'g', hexFeature = '.';  // tile activo del pincel
  char hexRot = '0';                      // rotación del tile del pincel ('0'..'5' = × 60°)
  bool hexUseBiome = true, hexUseFeature = true;
  float hexIconScale = 1.0f;  // tamaño de los íconos de la paleta de elementos (×)
  int hexBrush = 0;        // radio del pincel en hexágonos (0 = una celda)
  bool showHexLines = true;
  bool showZones = false;                 // overlay de zonas de influencia
  int testHoverCol = -1, testHoverRow = -1;  // `ui map.hover`: fuerza el hexágono bajo el cursor (pruebas)
  float zoneAlpha = 1.0f;
  std::string zonePaint;                  // herramienta Zona: id de la zona que se pinta
  int zonePaintLevel = 2;                 // 1 = presencia, 2 = influencia fuerte, 3 = dominio directo
  bool zoneFillMode = false;              // rellenar la región contigua en vez de pintar con pincel
  std::set<std::string> zoneOn;           // zonas visibles
  std::string zoneMap;                    // mapa al que corresponde zoneOn
  bool hexPainting = false;  // hay una pincelada en curso (se sella al soltar); también la usa el editor de mazmorras
  // editor de planos de mazmorra (herramientas Terreno y Rellenar sobre un mapa generado; reutilizan el radio del pincel y la rotación)
  enum class DgMode { Floor, Erase, Door, Object, RemoveObject };
  DgMode dgMode = DgMode::Floor;
  int dgFloor = 1;                 // DFloor del pincel (1 = suelo liso)
  std::string dgObj = "barrel";    // objeto que se coloca (nombre del PNG)
  int dgRot = 0;                   // cuartos de vuelta del objeto
  bool dgNewRoom = false;          // lo que se pinta forma una sala nueva (con muro hacia las demás)
  int dgStrokeZone = -1;           // zona nueva de la pincelada en curso
  int dgExpand = 4;                // casillas que agrega «Ampliar»
  int dgCols = 0, dgRows = 0;      // tamaño del plano del mapa activo (0 = el mapa no tiene plano editable)
  std::string routeActive;   // id del camino o río que se está trazando (herramientas Camino y Río)
  int hoverCol = -1, hoverRow = -1;

  // niebla
  FogMask mask;
  std::string maskMap;
  std::size_t maskOps = 0;
  bool maskInitial = true, maskEnabled = false;
  unsigned fogTex = 0;
  int fogTexW = 0, fogTexH = 0;
  bool fogDirty = true;
  float fogAlpha = 0.55f;
};

// Generador de NPC: opciones, rasgos actuales y cuáles están fijados (no cambian al generar).
struct NpcGenState {
  NpcRng rng{1};
  bool seeded = false, has = false;
  NpcGenOptions opts;
  NpcTraits t;
  bool lock[13] = {};
  std::string location;  // nombre del lugar donde vive (opcional)
};

// Generador de mazmorras: parámetros del plano al azar que se crea como mapa nuevo.
struct DungeonGenState {
  std::string name = "Mazmorra";
  int theme = 0;
  int seed = 1;
  int rooms = 7;
  std::string status;
};

struct NavState {
  std::string filter, type, tag, newName;
  int newType = 0;
  int groupCmd = 0;  // 1 = colapsar todos los grupos, 2 = expandirlos (se aplica en el siguiente cuadro)
};

struct NotesState {
  int mode = 1;  // 0 Markdown, 1 lectura (por defecto), 2 dividido, 3 visual (WYSIWYG por bloques)
  int editMode = 3;  // modo al que vuelve el botón Editar
  bool acActive = false;
  std::string acQuery;
  int acStart = 0, acCursor = 0;
  std::string pendingTab;  // texto a insertar al pulsar Tab (lo aplica el callback)
  int pendingCursor = -1;
  bool refocus = false;
  std::string forId;

  // ---- editor visual
  doc::Document doc;
  std::string docSource;   // texto con el que se sincronizó `doc` (si el cuerpo cambia por fuera, se vuelve a parsear)
  std::string docFor;
  bool docValid = false;
  int active = -1;         // bloque que se está editando
  int version = 0;         // cambia el ID del control de texto para reiniciar su estado interno
  bool focus = false;      // dar el foco de teclado al bloque activo
  bool activeSeen = false; // el control ya estuvo activo en esta sesión de edición
  bool scrollToActive = false;
  int pendingSelA = -1, pendingSelB = -1;
  int lastCursor = 0, lastSelA = 0, lastSelB = 0;
  int tabAction = 0;       // +1 sangrar / -1 quitar sangría (lo pide el callback con Tab)
  bool linkClicked = false;
  double lastTypeTime = 0;
  std::vector<std::array<float, 4>> rects;  // rectángulos de cada bloque en el frame anterior (hover)
  ui::RichEditState ed;                     // editor WYSIWYG del bloque activo
  std::vector<std::string> pasteLines;      // pegado multilínea pendiente

  // ---- documento único (selección entre bloques, estilo Google Docs)
  struct Range {
    bool on = false;  // selección que cruza bloques (mientras tanto no hay bloque activo)
    doc::DocPos anchor, focus;
    float prefX = -1.0f;  // columna de pantalla deseada al mover el extremo con ↑/↓
  } rng;
  bool readOnly = false;    // vista de Lectura: el mismo documento, solo seleccionar/copiar y seguir enlaces
  bool dragOn = false;      // arrastre del ratón en curso
  doc::DocPos dragAnchor;
  doc::DocPos lastFocus;
  // arrastrar y soltar el texto seleccionado (mover; con Ctrl, copiar)
  struct Dnd {
    bool pending = false;  // botón pulsado dentro de la selección, aún sin moverse
    bool active = false;   // se está arrastrando
    float sx = 0, sy = 0;  // dónde se pulsó
    bool valid = false;    // `drop` apunta a un bloque de texto
    doc::DocPos drop;
  } dnd;
  doc::Clip clip;          // portapapeles interno (conserva bloques y estilos)
  std::string pendingText;  // texto escrito con una selección entre bloques (reemplaza la selección)
  struct InlCache {
    std::string raw;
    doc::Inline inl;
    ui::RichGeom geom;  // layout reutilizable mientras no cambien el texto, el ancho ni la fuente
  };
  std::unordered_map<std::uint32_t, InlCache> inls;  // modelo en línea de cada bloque de texto (por uid)
  std::vector<ui::RichGeom> geoms;                   // dónde se dibujó cada bloque en este frame

};

struct SheetState {
  std::string syncedId;
  std::string tagsText, aliasesText, nameText;
  bool tagsActive = false, aliasesActive = false, nameActive = false;
};

struct PaletteState {
  bool open = false;
  bool justOpened = false;
  std::string query;
  int sel = 0;
};

struct EncounterState {
  Encounter enc;
  bool dirty = false;
  double lastEdit = 0;
  std::vector<std::string> saved;
  bool refresh = true;
  bool autoLoaded = false;
  int monsterIdx = 0, monsterCount = 1;
  std::string manualName = "Enemigo";
  int manualHp = 10, manualAc = 12, manualBonus = 0;
  std::unordered_map<std::string, int> amount;  // daño/curación por combatiente
};

struct GraphEdge {
  std::string from, to, kind;
};

struct GraphNode {
  float x = 0, y = 0, vx = 0, vy = 0;
  bool pinned = false;
};

struct GraphState {
  std::unordered_map<std::string, GraphNode> nodes;
  float panX = 0, panY = 0, zoom = 1.0f;
  bool fit = true;
  std::map<std::string, bool> typeOn;      // tipos visibles
  std::map<std::string, bool> kindOn;      // tipos de enlace visibles
  bool showMentions = true;
  bool onlyNeighborhood = false;
  int hops = 2;
  bool simulate = true;
  float energy = 1e9f;
  std::string drag;
  std::string search;
  std::size_t lastSignature = 0;
  std::vector<std::string> visible;
  // caché de aristas (se recalcula al cambiar el índice o los filtros)
  std::vector<GraphEdge> edges;
  std::set<std::string> visibleSet;
  std::uint64_t edgesRev = ~0ull;
  std::size_t edgesSig = 0;
  bool edgesStale = true;
};

// ------------------------------------------------------------------------------------------ espacio de trabajo

class Workspace {
 public:
  Workspace(SDL_Window* window, Settings settings, bool defaultLayout, const Cli& cli);
  ~Workspace();

  bool openProject(const std::filesystem::path& root, std::string& error);
  bool createProject(const std::filesystem::path& root, std::string& error);
  void frame();                // dibuja toda la UI (entre NewFrame y Render)
  bool wantsQuit() const { return quit_; }
  // Comandos de alto nivel para pruebas automáticas (los inyecta `ui <comando>` del script):
  //   select <entidad> · mode visual|markdown|split|read
  //   rich.activate N [start] · rich.format bold|italic|code|link|h1|h2|h3|para|list|olist|quote|code-block|rule|table
  void enqueueTestCommand(std::string cmd) { testCmds_.push_back(std::move(cmd)); }
  bool screenshotDone() const { return screenshotDone_; }
  Settings& settings() { return settings_; }
  std::string windowTitleSuffix() const { return project_ ? " — " + project_->name() : std::string{}; }
  bool takeScreenshotRequest(std::string& path);  // true una vez cuando hay que capturar

  // Resultados de diálogos del sistema (pueden llegar desde otro hilo)
  void postDialogResult(DialogPurpose purpose, std::string path);

 private:
  // ---- ciclo de vida / menús (Workspace.cpp)
  void update();
  void applyCli();
  void drawMenuBar();
  void drawStatusBar();
  void drawDockHost();
  void buildDefaultLayout(unsigned dockId, const ImVec2& size);
  void drawWelcome();
  void drawSettingsWindow();
  void drawAboutWindow();
  void drawDiagnostics();
  void drawPalette();
  void handleShortcuts();
  bool chordPressed(const std::string& action) const;
  void pollDialogs();
  void handleDialog(DialogPurpose purpose, const std::string& path);
  void requestFolder(DialogPurpose purpose, const char* title);
  void requestImage(DialogPurpose purpose);
  void setStatus(const std::string& msg, bool error = false);
  bool beginPanel(const char* name, bool* open, ImGuiWindowFlags flags = 0);
  void exportBook(bool pdf);
  void closeProject();
  void applyTheme();
  void applyLanguage();

  // ---- selección y navegación
  void select(const std::string& id, bool pushHistory = true);
  void open(const std::string& id);  // selecciona y lleva al frente el panel adecuado
  void goBack();
  void goForward();
  const Entity* selectedEntity() const;
  ui::MarkdownCtx markdownCtx();
  void createEntityPrompt(const std::string& name);

  // ---- entidades (WorkspaceEntities.cpp)
  void drawNavigator();
  void drawSheet();
  void drawNotes();
  void drawRelations();
  bool entityPicker(const char* label, std::string& value, const std::string& typeFilter = {});
  void entityChip(const std::string& id);
  void drawPortraitBlock(const Entity& e);
  static int notesCallback(struct ImGuiInputTextCallbackData* data);
  static int richCallback(struct ImGuiInputTextCallbackData* data);
  void drawRichEditor(const Entity& e, Entity& d);
  void richInsertImage(const std::string& relPath);

  // ---- mapas (WorkspaceMap.cpp)
  void drawMapPanel();
  void drawPlayerView();
  void drawMapCanvas(const std::string& mapId, MapViewState& view, bool player);
  void drawMapInspector(const std::string& mapId, const MapDoc& doc);
  void fitMap(MapViewState& view, const MapDoc& doc);
  void ensureFog(MapViewState& view, const MapDoc& doc);
  void createMapFromImage(const std::string& absImage);
  void addPartyTokens(const std::string& mapId);
  bool hexApplyTool(const std::string& mapId, int col, int row);
  // Editor de planos de mazmorra: aplica la herramienta en la casilla (col, fila); (fx, fy) = posición dentro de la casilla (0..1), para elegir el lado de una puerta.
  bool dungeonApplyTool(const std::string& mapId, int col, int row, float fx, float fy, bool clicked);
  // Mantiene la textura en vivo del plano del mapa (se redibuja al editar) y guarda el PNG cuando se suelta el ratón. false si el mapa no tiene plano.
  bool dungeonLiveSync(const std::string& mapId, const MapDoc& doc, bool player);
  void expandDungeon(const std::string& mapId, int left, int top, int right, int bottom);
  void drawDungeonPalette(const std::string& mapId, MapViewState& v);
  // Abre el mapa hexagonal, centra la vista en la casilla (fields.cell) de la entidad y la resalta. false si no tiene casilla válida.
  bool showOnMap(const std::string& entityId);
  void exportHexImage(const std::string& mapId, int mode);  // 0 guía plana, 1 plana con líneas, 2 con los tiles
  void pushToPlayers(bool fullscreen);

  // ---- party / iniciativa (WorkspaceParty.cpp)
  void drawParty();
  void drawNpcGen();
  void drawDungeonGen();
  // Vuelve a generar el plano de un mapa de mazmorra con otra semilla (conserva el resto de lo que haya en el mapa).
  void regenerateDungeon(const std::string& mapId, std::uint32_t seed, bool keepTerrain = false);
  void drawInitiative();
  void touchEncounter();
  void addCombatantFromEntity(const std::string& id, int count);

  // ---- grafo (WorkspaceGraph.cpp)
  void drawGraph();

  // ---- datos
  SDL_Window* window_;
  Settings settings_;
  Cli cli_;
  bool defaultLayoutPending_;
  bool quit_ = false;
  bool screenshotDone_ = false;
  bool screenshotRequested_ = false;
  int frameCounter_ = 0;
  std::vector<std::function<void()>> deferredActions_;  // acciones de enlaces: se ejecutan al inicio del siguiente frame
  bool cliApplied_ = false;

  std::unique_ptr<Project> project_;
  ImageCache images_;
  std::deque<std::string> testCmds_;  // comandos de prueba pendientes (ver enqueueTestCommand)

  std::string selected_;
  std::string activeMap_;
  std::vector<std::string> history_;
  int histPos_ = -1;
  std::string focusRequest_;

  // mensajes
  std::string status_;
  double statusUntil_ = 0;
  bool statusError_ = false;
  std::string openError_;

  // visibilidad
  bool showNavigator_ = true, showSheet_ = true, showNotes_ = true, showRelations_ = true, showMap_ = true,
       showParty_ = true, showNpcGen_ = false, showDungeonGen_ = false, showInitiative_ = true, showGraph_ = true, showPlayer_ = false, showDiag_ = false,
       showDemo_ = false, showSettings_ = false, showAbout_ = false;

  NavState nav_;
  NotesState notes_;
  SheetState sheet_;
  PaletteState palette_;
  MapViewState mapView_, playerView_;
  HexTileAtlas hexAtlas_;
  struct DungeonLive {
    std::string map;
    std::size_t hash = 0, pngHash = 0;  // del plano dibujado / del que está guardado en el PNG
    unsigned tex = 0;
    int w = 0, h = 0;
    bool forceWrite = false;  // el plano se acaba de crear al editar un mapa anterior al editor: el PNG hay que escribirlo
  } dgLive_;
  EncounterState encounter_;
  GraphState graph_;

  // player view
  int playerMode_ = 0;  // 0 mapa, 1 imagen (handout), 2 pausa
  std::string playerImage_;
  bool playerSync_ = true;
  bool playerFullscreenRequest_ = false;

  // diálogos
  std::string pendingCreateName_;
  bool openCreatePopup_ = false;
  NpcGenState npcGen_;
  DungeonGenState dungeonGen_;
  struct HexNewState {
    std::string name = "Mapa del mundo";
    int cols = 60, rows = 40;
    float size = 28.0f;
    std::string style = "classic";
  } hexNew_;
  bool openHexPopup_ = false;
  std::string pendingDeleteId_;
  bool openDeletePopup_ = false;
  std::future<std::string> exportFuture_;

  // entity picker
  ImGuiID pickerHoverId_ = 0;
};

}  // namespace dw
