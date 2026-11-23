#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/Json.h"

// Generador de mazmorras: de una descripción (salas con nombre, tamaño, mobiliario y enemigos) saca un plano sobre una grilla cuadrada
// (suelos, muros, puertas, objetos). Es determinista: la misma descripción y la misma semilla dan siempre el mismo plano.
// El dibujo con los tiles de «Tiles/Dungeon/» lo hace aparte la parte de interfaz (ui/DungeonRender).
namespace dw {

struct MapDoc;

struct DungeonRoomSpec {
  std::string name;                // «Muelle de carga»
  std::string note;                // qué hay en la sala (para la leyenda de la ficha)
  std::string size = "m";          // s | m | l | xl | hall (ignorado si w y h están dados)
  int w = 0, h = 0;                // celdas; 0 = según `size`
  std::string shape = "rect";      // rect | round
  std::string floor;               // "" (el del tema) | plain | grid | center | cracked | deco | wood | water | grass
  std::string layout;              // "" | pews | aisle | longtable | bridge | cauldron
  std::vector<std::string> props;  // «barrel:3», «chest», «table:2», «coffin:4»… (ver Dungeon.cpp)
  std::vector<std::string> foes;   // rótulos de las fichas de enemigos (ocultas para los jugadores)
  std::string door;                // tipo de puerta del pasillo que llega a esta sala: closed | open | doorway | secret | "" (al azar)
  int from = 0;                    // 1-based: se conecta a esa sala en vez de a la anterior; 0 = la anterior
  bool flooded = false;            // todo el suelo es agua
  bool stairs = false;             // lleva unas escaleras de bajada contra un muro
  bool operator==(const DungeonRoomSpec&) const = default;
};

struct DungeonLink {
  int a = 0, b = 0;             // 1-based
  std::string door = "secret";  // closed | open | doorway | secret
  bool operator==(const DungeonLink&) const = default;
};

struct DungeonSpec {
  std::string name;
  std::string theme = "stone";  // stone | mine | crypt | temple | swamp | tides | forge | prison | wood
  std::uint32_t seed = 1;
  int cols = 0, rows = 0;          // tamaño del terreno de trabajo; 0 = automático
  std::vector<DungeonRoomSpec> rooms;
  std::vector<DungeonLink> extra;  // conexiones adicionales (secretas, atajos…)
  int loops = 0;                   // pasillos extra al azar entre salas cercanas
  std::string entrance = "door";   // door | gate | none
  bool operator==(const DungeonSpec&) const = default;

  Json toJson() const;
  static DungeonSpec fromJson(const Json& j);
};

enum class DFloor : std::uint8_t { Void = 0, Plain, Grid, Center, Cracked, Deco, Wood, Water, Grass };

struct DungeonRoom {
  int x = 0, y = 0, w = 0, h = 0;
  bool round = false;
};
struct DungeonDoor {
  int c = 0, r = 0;  // celda que lleva el marco (dentro de la sala)
  int side = 0;      // 0 N, 1 E, 2 S, 3 O: hacia dónde da la puerta
  char kind = 'a';   // c cerrada · o abierta · a vano · s secreta
};
struct DungeonObj {
  int c = 0, r = 0, rot = 0;  // rot: cuartos de vuelta en sentido horario
  std::string tile;           // nombre del PNG de «Tiles/Dungeon» sin extensión
};
struct DungeonFoe {
  int room = 0, c = 0, r = 0;
  std::string label;
};

struct DungeonPlan {
  bool ok = false;
  int cols = 0, rows = 0;
  std::vector<DFloor> floor;       // cols*rows
  std::vector<std::int16_t> zone;  // cols*rows: 0 = pasillo, n = sala n (1-based), -1 = vacío
  std::vector<DungeonRoom> rooms;
  std::vector<DungeonDoor> doors;
  std::vector<DungeonObj> objs;
  std::vector<DungeonFoe> foes;
  std::vector<std::pair<int, int>> party;  // celdas de inicio de los personajes
  std::uint32_t usedSeed = 0;              // semilla efectiva (puede diferir si hubo que reintentar)
  int workCols = 0, workRows = 0;          // terreno de trabajo con el que salió (para reproducirlo exacto)

  DFloor at(int c, int r) const { return c >= 0 && r >= 0 && c < cols && r < rows ? floor[static_cast<std::size_t>(r * cols + c)] : DFloor::Void; }
  bool isFloor(int c, int r) const { return at(c, r) != DFloor::Void; }
  int zoneAt(int c, int r) const { return c >= 0 && r >= 0 && c < cols && r < rows ? zone[static_cast<std::size_t>(r * cols + c)] : -1; }
  const DungeonDoor* doorAt(int c, int r, int side) const;
};

// ---- edición a mano del plano (se guarda en el mapa, en `dungeon.plan`)
Json dungeonPlanToJson(const DungeonPlan& plan);
DungeonPlan dungeonPlanFromJson(const Json& j);  // ok = false si el JSON no es un plano

// Operaciones sobre el plano; todas devuelven true si cambió algo. Los muros no se dibujan a mano: salen solos entre suelo y vacío
// y entre zonas distintas (cada sala es una zona), y las puertas solo existen donde hay un muro entre dos casillas de suelo.
// `zone` < 0: la casilla toma la zona de una vecina (sin vecinas, el pasillo).
bool dungeonPaintFloor(DungeonPlan& plan, int c, int r, DFloor floor, int zone = -1);
bool dungeonEraseCell(DungeonPlan& plan, int c, int r);  // vuelve la casilla vacío (y quita sus objetos y puertas)
bool dungeonFillFloor(DungeonPlan& plan, int c, int r, DFloor floor);  // región contigua del mismo suelo y zona
int dungeonNewZone(const DungeonPlan& plan);                          // una zona que todavía no se usa
// Pone, cambia (cerrada → abierta → vano → secreta) o quita la puerta del lado `side` de la casilla; false si ahí no hay muro entre dos suelos.
bool dungeonCycleDoor(DungeonPlan& plan, int c, int r, int side);
bool dungeonPlaceObj(DungeonPlan& plan, int c, int r, int rot, const std::string& tile);  // uno por casilla: reemplaza al que hubiera
bool dungeonRemoveObjAt(DungeonPlan& plan, int c, int r);
// Quita las puertas que ya no tienen muro y los objetos que quedaron sobre el vacío.
void dungeonPrune(DungeonPlan& plan);
// Agrega casillas vacías por cada lado y corre todo lo que ya hay (las fichas y chinchetas las corre quien llama).
void dungeonExpand(DungeonPlan& plan, int left, int top, int right, int bottom);

// Colores del tema (RRGGBB): suelo, muros, vacío.
struct DungeonTheme {
  const char* id;
  const char* label;
  unsigned floorTint, wallTint, voidColor;
};
const DungeonTheme& dungeonTheme(const std::string& id);
const std::vector<DungeonTheme>& dungeonThemes();

DungeonPlan generateDungeon(const DungeonSpec& spec);

// Descripción al azar (salas genéricas con tamaños y mobiliario variados) para generar sin escribir cada sala.
DungeonSpec randomDungeonSpec(const std::string& name, const std::string& theme, std::uint32_t seed, int rooms);

// Nombre del PNG de «Tiles/Dungeon» para un suelo.
const char* dungeonFloorTile(DFloor f);

// Cuántos píxeles mide una celda en la imagen.
constexpr int kDungeonCellPx = 64;

// Documento de mapa listo para guardar: imagen `imageRel` (cols*64 × rows*64 px), grilla de 1,5 m, una chincheta numerada por sala y
// fichas de los personajes (visibles) y los enemigos (ocultas). `spec` se guarda para poder regenerar.
MapDoc dungeonMapDoc(const DungeonSpec& spec, const DungeonPlan& plan, const std::string& imageRel);

}  // namespace dw
