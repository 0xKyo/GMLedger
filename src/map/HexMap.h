#pragma once
#include <string>
#include <utility>
#include <vector>

#include "core/Json.h"

// Capa hexagonal de un mapa: una grilla de celdas, cada una con un TILE (bioma + elemento + rotación), pensada para
// diseñar el mundo de forma esquemática (mar, bosques, montañas, ciudades…) usando las imágenes de la carpeta de tiles.
//
// Hay dos juegos de tiles («estilos»):
//   · classic: fondos «terrain/<bioma>.png» (11: color sólido + borde, incluida el agua) + dibujos con transparencia «features/<elemento>.png» (27), compuestos al
//     cargar: 33 archivos en vez de 162 (hexágonos con los lados horizontales).
//   · martins: «<familia>_<NN>_<nombre>.png» (4 familias × 20 variantes; hexágonos con la punta hacia arriba, de C. Martins,
//     CC BY). No trae mar: el agua se dibuja como color plano.
// Cada celda guarda 2 caracteres (bioma, elemento) y una rotación 0–5 (múltiplos de 60°; sirve sobre todo para los ríos).
//
// Geometría: classic = «flat-top» con columnas impares bajadas media celda (odd-q); martins = «pointy-top» con filas
// impares corridas media celda (odd-r). Las coordenadas del mapa son píxeles de «imagen virtual»: (0,0) arriba a la izquierda
// y pixelWidth() × pixelHeight() de tamaño, igual que un mapa de imagen, así que pins, trazos y reglas funcionan igual.
namespace dw {

struct HexBiome {
  char code;
  const char* label;  // texto en español (se traduce con TR al mostrarlo)
  const char* file;   // parte del nombre del archivo del tile («greenlands», «desert»)
  unsigned rgb;       // color plano (muestra y guía de composición)
};

struct HexFeature {
  char code;
  int number;         // prefijo numérico del archivo del tile (classic) / número de variante (martins)
  std::string file;   // nombre del archivo sin «.png» (classic); puede cambiar si se renombra el archivo (ver features.json)
  const char* label;  // español
  unsigned rgb;       // color plano de la guía; 0 = el del bioma
  bool landmark = false;  // lugar singular (torre, ciudad, ruinas…): debería tener una entidad del mundo vinculada
};

struct HexCell {
  char biome = 'g';
  char feature = '~';
  char rot = '0';  // '0'..'5'
  bool operator==(const HexCell&) const = default;
};

// Un juego de tiles: tablas de biomas/elementos y cómo se llaman sus archivos.
struct HexStyle {
  const char* id;     // «classic» | «martins»
  const char* label;  // español, para la interfaz
  bool pointy;        // hexágonos con la punta hacia arriba
  int tileW, tileH;   // tamaño de los PNG originales
  std::vector<HexBiome> biomes;
  std::vector<HexFeature> features;
  HexCell sea;        // celda por defecto (mar)

  int biomeIndex(char code) const;    // -1 si no existe
  int featureIndex(char code) const;  // -1 si no existe
  // Capas de imagen del tile, de abajo hacia arriba. classic: «terrain/<bioma>.png» (fondo) y «features/<elemento>.png» (dibujo con
  // transparencia), que se componen al cargar. martins: «terrain/martins-<familia>.png» y «features/desert_01_*» (prefijo terminado en '*'; recorte aproximado, propio de cada familia).
  // Vacío si esa combinación no tiene archivo (p. ej. el mar de martins).
  std::vector<std::string> layerPatterns(const HexCell& cell) const;
  unsigned cellColor(const HexCell& cell) const;  // 0xRRGGBB plano
  std::string describe(const HexCell& cell) const;  // «Llanura», «Desierto: oasis»… (español, para el hover)
  bool landmark(const HexCell& cell) const;         // ¿es un lugar singular que debe estar vinculado a una entidad?
  std::size_t tileIndex(const HexCell& cell) const;  // biomeIndex * features + featureIndex (o npos)
  std::size_t tileCount() const { return biomes.size() * features.size(); }
  bool valid(const HexCell& cell) const { return biomeIndex(cell.biome) >= 0 && featureIndex(cell.feature) >= 0; }
};

const HexStyle& hexStyleById(const std::string& id);  // cae en classic si no existe
// Para quien reconcilia la lista de elementos de classic con la carpeta de tiles (solo desde el hilo de la interfaz).
HexStyle& hexStyleMutable(const std::string& id);
// Texto con vida de programa (para etiquetas generadas en tiempo de ejecución).
const char* hexInternLabel(const std::string& text);
const std::vector<const HexStyle*>& hexStyles();
inline const HexStyle& hexClassic() { return hexStyleById("classic"); }

// Qué aplicar al pintar: el bioma (el color de fondo), el elemento (el dibujo), o ambos. La rotación va con el elemento.
struct HexBrush {
  char biome = 'g';
  char feature = '.';
  char rot = '0';
  bool useBiome = true, useFeature = true;
  HexCell applyTo(HexCell old) const {
    if (useBiome) old.biome = biome;
    if (useFeature) {
      old.feature = feature;
      old.rot = rot;
    }
    return old;
  }
};

// Zona de influencia (overlay): un nivel por celda, '0' = nada … '3' = dominio directo. Sirve para ver hasta dónde llega
// cada Soberano, facción o reino; se muestra y oculta desde el inspector.
struct MapZone {
  std::string id;
  std::string name;
  std::string color = "#ffffff";  // #rrggbb
  std::string entity;             // id de la entidad dueña (opcional)
  std::string levels;             // cols*rows caracteres '0'..'3', por filas
  bool operator==(const MapZone&) const = default;
};

// Camino o río: una secuencia de celdas contiguas. Se dibuja como una línea quebrada y suave entre el terreno y los dibujos
// (features). Tiene nombre propio y se puede seleccionar y borrar entero. Los caminos nunca cruzan celdas de agua.
struct MapRoute {
  std::string id;
  std::string kind = "road";  // "road" | "river"
  std::string name;
  std::string entity;         // id de la entidad vinculada (opcional)
  std::vector<std::pair<int, int>> cells;  // (columna, fila), cada una contigua a la anterior
  bool river() const { return kind == "river"; }
  bool operator==(const MapRoute&) const = default;
};

struct MapHex {
  bool enabled = false;
  std::string style = "classic";   // id del juego de tiles
  int cols = 0, rows = 0;
  float size = 36.0f;              // radio del hexágono (centro → vértice) en píxeles del mapa
  std::string tiles = "../Tiles";  // carpeta de tiles, relativa a la raíz del proyecto
  std::string cells;               // 2 caracteres por celda (bioma, elemento), por filas
  std::string rots;                // 1 carácter por celda ('0'..'5'), por filas
  std::vector<MapZone> zones;      // zonas de influencia (overlay)
  std::vector<MapRoute> routes;    // caminos y ríos
  bool operator==(const MapHex&) const = default;

  static constexpr float kSqrt3 = 1.7320508f;

  const HexStyle& st() const { return hexStyleById(style); }
  bool pointy() const { return st().pointy; }

  void init(int cols, int rows, float size, const std::string& styleId = "classic");
  // Cambia el tamaño conservando lo dibujado (anclado arriba a la izquierda); lo nuevo se rellena con mar.
  void resize(int newCols, int newRows);

  float pixelWidth() const;
  float pixelHeight() const;
  // Caja del dibujo de un tile (ancho, alto) en píxeles del mapa.
  std::pair<float, float> tileBox() const;
  bool inBounds(int c, int r) const { return c >= 0 && r >= 0 && c < cols && r < rows; }
  HexCell at(int c, int r) const;  // fuera de la grilla: {'\0','\0','0'}
  bool set(int c, int r, HexCell cell);  // false si estaba fuera o ya valía lo mismo
  bool paint(int c, int r, const HexBrush& brush);

  std::pair<float, float> center(int c, int r) const;
  // Celda que contiene el punto. false si cae fuera de la grilla.
  bool pixelToCell(float x, float y, int& c, int& r) const;
  // Celdas dentro de la grilla a distancia ≤ radius (en hexágonos) de (c, r); radius 0 = solo la celda.
  std::vector<std::pair<int, int>> disk(int c, int r, int radius) const;
  // Vecinas contiguas (hasta 6) dentro de la grilla.
  std::vector<std::pair<int, int>> neighbors(int c, int r) const;
  // Pinta la zona contigua de celdas iguales a la de (c, r). Devuelve la cantidad de celdas cambiadas.
  int floodFill(int c, int r, const HexBrush& brush);
  // Cuenta de celdas por elemento (solo los presentes, en el orden de la tabla).
  std::vector<std::pair<char, int>> featureCounts() const;

  // Nombre de las columnas como en una planilla (A…Z, AA…) y de las filas (1…): «AB12».
  static std::string colName(int c);
  std::string cellName(int c, int r) const { return colName(c) + std::to_string(r + 1); }
  // Inversa de cellName; false si no es una coordenada de la grilla.
  bool parseCellName(const std::string& s, int& c, int& r) const;

  // Nivel de influencia (0..3) de la zona en esa celda; 0 fuera de la grilla.
  int zoneLevel(const MapZone& z, int c, int r) const {
    return inBounds(c, r) && z.levels.size() == cells.size() / 2 ? z.levels[static_cast<std::size_t>(r * cols + c)] - '0' : 0;
  }

  // Índice de la zona que manda en la celda (la de mayor nivel) o -1; `level` recibe su nivel.
  int zoneOwner(int c, int r, int* level = nullptr) const;
  // Asigna la celda a `zone` con ese nivel (0..3) y se la quita a las demás: sin zonas en disputa. false si no cambió nada.
  bool paintZone(int zone, int c, int r, int level);
  // Igual, sobre la región contigua con el mismo dueño y nivel. Devuelve las celdas cambiadas.
  int fillZone(int zone, int c, int r, int level);

  // ---- caminos y ríos
  // Celda de agua (bioma agua, o elemento mar/lago): ahí no pasan los caminos.
  static bool isWater(const HexCell& cell) { return cell.biome == 'W' || cell.feature == '~' || cell.feature == 'o'; }
  bool adjacent(int c1, int r1, int c2, int r2) const;
  // Celdas de la línea recta entre dos celdas, ambas incluidas.
  std::vector<std::pair<int, int>> cellLine(int c1, int r1, int c2, int r2) const;
  // Índice del camino o río que pasa por la celda (el último si hay varios); -1 si no hay. `kind` vacío = cualquiera.
  int routeAt(int c, int r, const std::string& kind = {}) const;
  // Extiende la ruta desde su último extremo hasta (c, r), siguiendo la línea de celdas. Volver sobre la celda anterior deshace el
  // último paso. Los caminos se detienen antes del agua y ninguna ruta se cruza consigo misma. true si cambió algo.
  bool routeAppend(std::size_t idx, int c, int r);
  // Quita la celda de todas las rutas (parte las rutas en dos si estaba en el medio; los tramos de una sola celda desaparecen).
  bool removeFromRoutes(int c, int r);
  // Quita de las rutas las celdas fuera de la grilla y las de agua en los caminos; borra las que quedan con menos de 2 celdas.
  void pruneRoutes();

  Json toJson() const;
  static MapHex fromJson(const Json& j);
};

// Imagen RGBA (4 bytes por píxel) de la grilla.
struct HexImage {
  int w = 0, h = 0;
  std::vector<unsigned char> rgba;
};
// Colores planos por celda, útil como guía de composición. `scale` = píxeles de la imagen por píxel del mapa.
// `lines`: borde fino oscuro entre celdas.
HexImage renderHexImage(const MapHex& hex, float scale, bool lines);

// Tiles ya decodificados (RGBA, todos del mismo tamaño w×h); índice = style.tileIndex(). Un tile vacío (sin píxeles)
// se dibuja con el color plano.
struct HexTileSet {
  const HexStyle* style = nullptr;
  int w = 0, h = 0;
  std::vector<std::vector<unsigned char>> rgba;
  bool has(const HexCell& cell) const { return get(cell) != nullptr; }
  const std::vector<unsigned char>* get(const HexCell& cell) const;
};
// Igual que renderHexImage pero con los dibujos de los tiles (muestreo bilineal, con la rotación de cada celda).
HexImage renderHexImageTiles(const MapHex& hex, float scale, const HexTileSet& tiles);

}  // namespace dw
