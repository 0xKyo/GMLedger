#include "map/HexMap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>

namespace dw {

// ------------------------------------------------------------------------------------------ estilos

namespace {

// Elementos añadidos después de los 27 originales: los de la carpeta features/ sin equivalente en la tabla principal. El código es un byte
// de 0xA1 a 0xFF (en el JSON del mapa se guarda como el carácter Latin-1 correspondiente).
struct ExtraFeature {
  char code;
  const char* file;
  const char* label;
  bool landmark;
};
const ExtraFeature kExtraFeatures[] = {
      {'\xC0', "canyon", "Cañón", false},
      {'\xC1', "dune", "Duna", false},
      {'\xC2', "sand-clearing", "Claro de arena", false},
      {'\xC3', "stone-circle", "Círculo de piedras", false},
      {'\xC4', "desert_06_cactus", "Desierto: cactus", false},
      {'\xC5', "desert_07_dry", "Desierto: tierra seca", false},
      {'\xC6', "desert_08_barrier", "Desierto: barrera", false},
      {'\xC7', "desert_09_oasis", "Desierto: oasis", false},
      {'\xC8', "desert_10_hole", "Desierto: hoyo", true},
      {'\xC9', "desert_11_cave", "Desierto: cueva", true},
      {'\xCA', "desert_12_hillsAndTrees", "Desierto: colinas y árboles", false},
      {'\xCB', "desert_13_floatingIsland", "Desierto: isla flotante", true},
      {'\xCC', "desert_14_house", "Desierto: casa", true},
      {'\xCD', "desert_15_village", "Desierto: aldea", true},
      {'\xCE', "desert_16_watchTower", "Desierto: torre de vigía", true},
      {'\xCF', "desert_17_ruins", "Desierto: ruinas", true},
      {'\xD0', "desert_18_blast", "Desierto: cráter", false},
      {'\xD1', "desert_19_road", "Desierto: camino", false},
      {'\xD2', "desert_20_temple", "Desierto: templo", true},
      {'\xD3', "forest_01_full", "Bosque: bosque denso", false},
      {'\xD4', "forest_02_fewTrees", "Bosque: árboles dispersos", false},
      {'\xD5', "forest_03_clearing", "Bosque: claro", false},
      {'\xD6', "forest_04_dead", "Bosque: bosque muerto", false},
      {'\xD7', "forest_05_rift", "Bosque: grieta", false},
      {'\xD8', "forest_06_wildBushes", "Bosque: arbustos", false},
      {'\xD9', "forest_07_spikes", "Bosque: espinas", false},
      {'\xDA', "forest_08_spider", "Bosque: nido de arañas", false},
      {'\xDB', "forest_09_tree", "Bosque: árbol", false},
      {'\xDC', "forest_10_mushroom", "Bosque: hongos", false},
      {'\xDD', "forest_11_cave", "Bosque: cueva", true},
      {'\xDE', "forest_12_hill", "Bosque: colina", false},
      {'\xDF', "forest_14_house", "Bosque: casa", true},
      {'\xE0', "forest_15_village", "Bosque: aldea", true},
      {'\xE1', "forest_16_watchTower", "Bosque: torre de vigía", true},
      {'\xE2', "forest_17_ruins", "Bosque: ruinas", true},
      {'\xE3', "forest_18_blast", "Bosque: cráter", false},
      {'\xE4', "forest_19_road", "Bosque: camino", false},
      {'\xE5', "forest_20_temple", "Bosque: templo", true},
      {'\xE6', "mountain_01_full", "Montaña: montañas", false},
      {'\xE7', "mountain_02_fewMount", "Montaña: montañas dispersas", false},
      {'\xE8', "mountain_03_plateau", "Montaña: meseta", false},
      {'\xE9', "mountain_04_vulcano", "Montaña: volcán", false},
      {'\xEA', "mountain_05_rift", "Montaña: grieta", false},
      {'\xEB', "mountain_06_hills", "Montaña: colinas", false},
      {'\xEC', "mountain_07_spikes", "Montaña: picos", false},
      {'\xED', "mountain_08_gates", "Montaña: puertas", false},
      {'\xEE', "mountain_09_peak", "Montaña: pico", false},
      {'\xEF', "mountain_10_bridge", "Montaña: puente", false},
      {'\xF0', "mountain_11_cave", "Montaña: cueva", true},
      {'\xF1', "mountain_12_forest", "Montaña: montaña con bosque", false},
      {'\xF2', "mountain_13_obelisk", "Montaña: obelisco", true},
      {'\xF3', "mountain_14_house", "Montaña: casa", true},
      {'\xF4', "mountain_15_village", "Montaña: aldea", true},
      {'\xF5', "mountain_16_watchTower", "Montaña: torre de vigía", true},
      {'\xF6', "mountain_17_ruins", "Montaña: ruinas", true},
      {'\xF7', "mountain_18_blast", "Montaña: cráter", false},
      {'\xF8', "mountain_19_road", "Montaña: camino", false},
      {'\xF9', "mountain_20_temple", "Montaña: templo", true},
      {'\xFA', "tundra_01_full", "Tundra: hielo", false},
      {'\xFB', "tundra_02_few", "Tundra: hielo disperso", false},
      {'\xFC', "tundra_04_snowStorm", "Tundra: tormenta de nieve", false},
      {'\xFD', "tundra_05_rift", "Tundra: grieta", false},
      {'\xFE', "tundra_06_forest", "Tundra: bosque helado", false},
      {'\xFF', "tundra_07_shatteredLand", "Tundra: tierra quebrada", false},
      {'\xA1', "tundra_08_barrier", "Tundra: barrera", false},
      {'\xA2', "tundra_09_summit", "Tundra: cumbre", false},
      {'\xA3', "tundra_10_iceBridge", "Tundra: puente de hielo", false},
      {'\xA4', "tundra_11_cave", "Tundra: cueva", true},
      {'\xA5', "tundra_12_shards", "Tundra: cristales de hielo", false},
      {'\xA6', "tundra_13_iceblock", "Tundra: bloque de hielo", false},
      {'\xA7', "tundra_14_house", "Tundra: casa", true},
      {'\xA8', "tundra_15_village", "Tundra: aldea", true},
      {'\xA9', "tundra_16_tower", "Tundra: torre", true},
      {'\xAA', "tundra_17_ruins", "Tundra: ruinas", true},
      {'\xAB', "tundra_18_blast", "Tundra: cráter", false},
      {'\xAC', "tundra_19_road", "Tundra: camino", false},
      {'\xAD', "tundra_20_temple", "Tundra: templo", true},
};

HexStyle makeClassic() {
  HexStyle s;
  s.id = "classic";
  s.label = "Clásico (11 biomas × 27 elementos)";
  s.pointy = false;
  s.tileW = 238;
  s.tileH = 207;
  s.biomes = {
      {'g', "Verdes", "greenlands", 0x8cc63f}, {'r', "Secos", "drylands", 0xb5714b}, {'s', "Arenas", "sandlands", 0xf6d070},
      {'d', "Muertos", "deadlands", 0x4a4f3c}, {'i', "Hielos", "icelands", 0xc9dde6}, {'f', "Fundación", "foundation", 0x2b2b2b},
      // fondos de color sólido con la forma de classic, a partir de los colores de martins
      {'D', "Desierto", "desert", 0xf2c364}, {'B', "Bosque", "forest", 0x6b8955}, {'M', "Montaña", "mountain", 0x9d837d},
      {'T', "Tundra", "tundra", 0xa3bccc}, {'W', "Agua", "water", 0x7ab1be},
  };
  s.features = {
      {'V', 1, "vulcano", "Volcán", 0x8c3a22},        {'F', 2, "forest", "Bosque", 0x2f7a30},
      {'.', 3, "tundra", "Llanura", 0},               {'t', 4, "trees", "Árboles", 0},
      {'~', 5, "water", "Agua", 0x4f9fc4},            {'h', 6, "hills", "Colinas", 0xc2ad78},
      {'=', 7, "river", "Río", 0x4f9fc4},             {'P', 8, "portal", "Portal", 0xd98fcf},
      {'M', 9, "mountains", "Montañas", 0x8a7b6c},    {'o', 10, "lake", "Lago", 0x4f9fc4},
      {'v', 11, "village", "Aldea", 0},               {'C', 12, "city", "Ciudad", 0},
      {'T', 13, "tower", "Torre", 0},                 {'c', 14, "community", "Cabaña", 0},
      {'A', 15, "cave", "Cueva", 0},                  {'H', 16, "hole", "Hoyo", 0},
      {'x', 17, "dead-trees", "Árboles muertos", 0},  {'R', 18, "ruins", "Ruinas", 0},
      {'G', 19, "graveyard", "Cementerio", 0},        {'w', 20, "swamp", "Pantano", 0x4a7f6e},
      {'I', 21, "floating-Island", "Isla flotante", 0}, {'K', 22, "keep", "Fortaleza", 0},
      {'W', 23, "wonder", "Maravilla", 0},            {'Y', 24, "cristals", "Cristales", 0},
      {'S', 25, "stones", "Piedras", 0},              {'a', 26, "farms", "Granjas", 0},
      {'z', 27, "fog", "Niebla", 0xdfe6ea},
  };
  int n = static_cast<int>(s.features.size());
  for (const ExtraFeature& e : kExtraFeatures) s.features.push_back({e.code, ++n, e.file, e.label, 0, e.landmark});
  s.sea = HexCell{'W', '~', '0'};
  for (char code : std::string("PKCTvcAHRGIWYS")) s.features[static_cast<std::size_t>(s.featureIndex(code))].landmark = true;
  s.features.reserve(256);  // la lista puede crecer al leer la carpeta de tiles; sin reasignar, las referencias a elementos siguen valiendo
  return s;
}

HexStyle makeMartins() {
  static const char* const names[20] = {"Variante 1",  "Variante 2",  "Variante 3",  "Variante 4",  "Variante 5",
                                        "Variante 6",  "Variante 7",  "Variante 8",  "Variante 9",  "Variante 10",
                                        "Variante 11", "Variante 12", "Variante 13", "Variante 14", "Variante 15",
                                        "Variante 16", "Variante 17", "Variante 18", "Variante 19", "Variante 20"};
  HexStyle s;
  s.id = "martins";
  s.label = "C. Martins (4 familias × 20 variantes, punta arriba)";
  s.pointy = true;
  s.tileW = 222;
  s.tileH = 255;
  s.biomes = {
      {'d', "Desierto", "desert", 0xf2c14e}, {'f', "Bosque", "forest", 0x6aa84f}, {'m', "Montaña", "mountain", 0xa07858},
      {'t', "Tundra", "tundra", 0xb5c9d6},   {'s', "Mar", "", 0x4f9fc4},
  };
  const char* codes = "123456789abcdefghijk";
  for (int i = 0; i < 20; ++i) s.features.push_back({codes[i], i + 1, "", names[i], 0});
  s.sea = HexCell{'s', '1', '0'};
  for (int v : {11, 14, 15, 16, 17, 20}) s.features[static_cast<std::size_t>(v - 1)].landmark = true;  // cueva, casa, aldea, torre, ruinas, templo
  return s;
}

// Nombre en español de cada variante de martins, por familia (el orden es el del número de archivo).
const char* const* martinsNames(char family) {
  static const char* const desert[20] = {"dunas", "dunas dispersas", "claro", "cementerio", "grieta", "cactus", "tierra seca", "barrera", "oasis", "hoyo",
                                         "cueva", "colinas y árboles", "isla flotante", "casa", "aldea", "torre de vigía", "ruinas", "cráter", "camino", "templo"};
  static const char* const forest[20] = {"bosque denso", "árboles dispersos", "claro", "bosque muerto", "grieta", "arbustos", "espinas", "nido de arañas", "árbol",
                                         "hongos", "cueva", "colina", "piedras", "casa", "aldea", "torre de vigía", "ruinas", "cráter", "camino", "templo"};
  static const char* const mountain[20] = {"montañas", "montañas dispersas", "meseta", "volcán", "grieta", "colinas", "picos", "puertas", "pico", "puente",
                                           "cueva", "montaña con bosque", "obelisco", "casa", "aldea", "torre de vigía", "ruinas", "cráter", "camino", "templo"};
  static const char* const tundra[20] = {"hielo", "hielo disperso", "claro", "tormenta de nieve", "grieta", "bosque helado", "tierra quebrada", "barrera", "cumbre",
                                         "puente de hielo", "cueva", "cristales de hielo", "bloque de hielo", "casa", "aldea", "torre", "ruinas", "cráter", "camino", "templo"};
  switch (family) {
    case 'd': return desert;
    case 'f': return forest;
    case 'm': return mountain;
    case 't': return tundra;
    default: return nullptr;
  }
}

}  // namespace

const std::vector<const HexStyle*>& hexStyles() {
  static const HexStyle classic = makeClassic();
  static const HexStyle martins = makeMartins();
  static const std::vector<const HexStyle*> all = {&classic, &martins};
  return all;
}

HexStyle& hexStyleMutable(const std::string& id) { return const_cast<HexStyle&>(hexStyleById(id)); }

const char* hexInternLabel(const std::string& text) {
  static std::deque<std::string> pool;  // un deque no mueve los elementos al crecer
  for (const std::string& s : pool)
    if (s == text) return s.c_str();
  pool.push_back(text);
  return pool.back().c_str();
}

const HexStyle& hexStyleById(const std::string& id) {
  for (const HexStyle* s : hexStyles())
    if (id == s->id) return *s;
  return *hexStyles().front();
}

int HexStyle::biomeIndex(char code) const {
  for (std::size_t i = 0; i < biomes.size(); ++i)
    if (biomes[i].code == code) return static_cast<int>(i);
  return -1;
}

int HexStyle::featureIndex(char code) const {
  for (std::size_t i = 0; i < features.size(); ++i)
    if (features[i].code == code) return static_cast<int>(i);
  return -1;
}

std::string HexStyle::describe(const HexCell& cell) const {
  const int b = biomeIndex(cell.biome), f = featureIndex(cell.feature);
  if (b < 0 || f < 0) return {};
  const HexFeature& ft = features[static_cast<std::size_t>(f)];
  if (!pointy) return ft.label;
  if (const char* const* names = martinsNames(cell.biome)) return std::string(biomes[static_cast<std::size_t>(b)].label) + ": " + names[ft.number - 1];
  return biomes[static_cast<std::size_t>(b)].label;  // el mar
}

bool HexStyle::landmark(const HexCell& cell) const {
  const int b = biomeIndex(cell.biome), f = featureIndex(cell.feature);
  if (b < 0 || f < 0) return false;
  if (pointy && cell.biome == 's') return false;
  bool lm = features[static_cast<std::size_t>(f)].landmark;
  if (pointy) {  // algunas variantes singulares son propias de una sola familia
    const int n = features[static_cast<std::size_t>(f)].number;
    if (cell.biome == 'd' && (n == 4 || n == 10 || n == 13)) lm = true;
    if (cell.biome == 'm' && n == 13) lm = true;
  }
  return lm;
}

std::size_t HexStyle::tileIndex(const HexCell& cell) const {
  const int b = biomeIndex(cell.biome), f = featureIndex(cell.feature);
  if (b < 0 || f < 0) return static_cast<std::size_t>(-1);
  return static_cast<std::size_t>(b) * features.size() + static_cast<std::size_t>(f);
}

std::vector<std::string> HexStyle::layerPatterns(const HexCell& cell) const {
  const int b = biomeIndex(cell.biome), f = featureIndex(cell.feature);
  if (b < 0 || f < 0) return {};
  const HexBiome& bi = biomes[static_cast<std::size_t>(b)];
  const HexFeature& ft = features[static_cast<std::size_t>(f)];
  if (!pointy) return {std::string("terrain/") + bi.file + ".png", std::string("features/") + ft.file + ".png"};
  if (bi.file[0] == '\0') return {};  // el mar no tiene tile
  char buf[96];
  std::snprintf(buf, sizeof buf, "features/%s_%02d_*", bi.file, ft.number);
  return {std::string("terrain/martins-") + bi.file + ".png", buf};
}

unsigned HexStyle::cellColor(const HexCell& cell) const {
  const int b = biomeIndex(cell.biome), f = featureIndex(cell.feature);
  if (f >= 0 && features[static_cast<std::size_t>(f)].rgb != 0) return features[static_cast<std::size_t>(f)].rgb;
  if (b >= 0) return biomes[static_cast<std::size_t>(b)].rgb;
  const int sb = biomeIndex(sea.biome);
  return sb >= 0 ? biomes[static_cast<std::size_t>(sb)].rgb : 0x4f9fc4;
}

// ------------------------------------------------------------------------------------------ geometría

namespace {

constexpr int kDirs[6][2] = {{1, 0}, {1, -1}, {0, -1}, {-1, 0}, {-1, 1}, {0, 1}};

// Offset ↔ axial. flat: odd-q (columnas impares bajan); pointy: odd-r (filas impares corren a la derecha).
inline void toAxial(bool pointy, int c, int r, int& q, int& ar) {
  if (pointy) {
    q = c - (r - (r & 1)) / 2;
    ar = r;
  } else {
    q = c;
    ar = r - (c - (c & 1)) / 2;
  }
}
inline void fromAxial(bool pointy, int q, int ar, int& c, int& r) {
  if (pointy) {
    c = q + (ar - (ar & 1)) / 2;
    r = ar;
  } else {
    c = q;
    r = ar + (q - (q & 1)) / 2;
  }
}

// Las celdas son bytes; los de 0x80 en adelante se guardan en el JSON como el carácter Latin-1 de ese valor (UTF-8 de 2 bytes).
std::string bytesToJsonText(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (const char ch : s) {
    const unsigned char u = static_cast<unsigned char>(ch);
    if (u < 0x80) {
      out.push_back(ch);
    } else {
      out.push_back(static_cast<char>(0xC0 | (u >> 6)));
      out.push_back(static_cast<char>(0x80 | (u & 0x3F)));
    }
  }
  return out;
}

std::string jsonTextToBytes(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i) {
    const unsigned char u = static_cast<unsigned char>(s[i]);
    if ((u == 0xC2 || u == 0xC3) && i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xC0) == 0x80) {
      out.push_back(static_cast<char>(((u & 0x03) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F)));
      ++i;
    } else {
      out.push_back(s[i]);
    }
  }
  return out;
}

HexCell sanitize(const HexStyle& st, char b, char f, char rot) {
  HexCell c = st.sea;
  // un elemento desconocido se conserva si parece un código válido (puede aparecer cuando se reconcilia la carpeta de tiles)
  const unsigned char fu = static_cast<unsigned char>(f);
  const bool plausible = !st.pointy && fu >= 0x21 && fu != 0x7F && (fu < 0x80 || fu >= 0xA1);
  if (st.biomeIndex(b) >= 0 && (st.featureIndex(f) >= 0 || plausible)) {
    c.biome = b;
    c.feature = f;
  }
  c.rot = (rot >= '0' && rot <= '5') ? rot : '0';
  return c;
}

}  // namespace

void MapHex::init(int c, int r, float s, const std::string& styleId) {
  enabled = true;
  style = hexStyleById(styleId).id;
  cols = std::max(1, c);
  rows = std::max(1, r);
  size = std::max(2.0f, s);
  const HexCell sea = st().sea;
  cells.resize(static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows) * 2);
  for (std::size_t i = 0; i < cells.size(); i += 2) {
    cells[i] = sea.biome;
    cells[i + 1] = sea.feature;
  }
  rots.assign(static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows), '0');
}

void MapHex::resize(int newCols, int newRows) {
  newCols = std::max(1, newCols);
  newRows = std::max(1, newRows);
  MapHex out;
  out.init(newCols, newRows, size, style);
  for (int r = 0; r < std::min(rows, newRows); ++r)
    for (int c = 0; c < std::min(cols, newCols); ++c) out.set(c, r, at(c, r));
  for (MapZone& z : zones) {
    std::string lv(static_cast<std::size_t>(newCols) * static_cast<std::size_t>(newRows), '0');
    for (int r = 0; r < std::min(rows, newRows); ++r)
      for (int c = 0; c < std::min(cols, newCols); ++c)
        if (z.levels.size() == cells.size() / 2) lv[static_cast<std::size_t>(r * newCols + c)] = z.levels[static_cast<std::size_t>(r * cols + c)];
    z.levels = std::move(lv);
  }
  cols = newCols;
  rows = newRows;
  cells = std::move(out.cells);
  rots = std::move(out.rots);
  pruneRoutes();
}

float MapHex::pixelWidth() const {
  if (cols <= 0) return 0.0f;
  if (pointy()) return kSqrt3 * size * (static_cast<float>(cols) + (rows > 1 ? 0.5f : 0.0f));
  return size * (2.0f + 1.5f * static_cast<float>(cols - 1));
}

float MapHex::pixelHeight() const {
  if (rows <= 0) return 0.0f;
  if (pointy()) return size * (1.5f * static_cast<float>(rows - 1) + 2.0f);
  return kSqrt3 * size * (static_cast<float>(rows) + (cols > 1 ? 0.5f : 0.0f));
}

std::pair<float, float> MapHex::tileBox() const {
  return pointy() ? std::make_pair(kSqrt3 * size, 2.0f * size) : std::make_pair(2.0f * size, kSqrt3 * size);
}

HexCell MapHex::at(int c, int r) const {
  if (!inBounds(c, r)) return HexCell{'\0', '\0', '0'};
  const std::size_t n = static_cast<std::size_t>(r * cols + c);
  return HexCell{cells[n * 2], cells[n * 2 + 1], n < rots.size() ? rots[n] : '0'};
}

bool MapHex::set(int c, int r, HexCell cell) {
  if (!inBounds(c, r)) return false;
  const std::size_t n = static_cast<std::size_t>(r * cols + c);
  if (rots.size() != cells.size() / 2) rots.assign(cells.size() / 2, '0');
  if (cells[n * 2] == cell.biome && cells[n * 2 + 1] == cell.feature && rots[n] == cell.rot) return false;
  cells[n * 2] = cell.biome;
  cells[n * 2 + 1] = cell.feature;
  rots[n] = cell.rot;
  return true;
}

bool MapHex::paint(int c, int r, const HexBrush& brush) {
  if (!inBounds(c, r)) return false;
  return set(c, r, brush.applyTo(at(c, r)));
}

std::pair<float, float> MapHex::center(int c, int r) const {
  if (pointy()) {
    const float w = kSqrt3 * size;
    return {w * (static_cast<float>(c) + 0.5f + ((r & 1) ? 0.5f : 0.0f)), size * (1.5f * static_cast<float>(r) + 1.0f)};
  }
  return {size * (1.0f + 1.5f * static_cast<float>(c)), kSqrt3 * size * (0.5f + static_cast<float>(r) + ((c & 1) ? 0.5f : 0.0f))};
}

bool MapHex::pixelToCell(float x, float y, int& c, int& r) const {
  float qf, rf;
  if (pointy()) {
    const float px = x - kSqrt3 * size * 0.5f, py = y - size;
    qf = (kSqrt3 / 3.0f * px - 1.0f / 3.0f * py) / size;
    rf = (2.0f / 3.0f * py) / size;
  } else {
    const float px = x - size, py = y - kSqrt3 * size * 0.5f;
    qf = (2.0f / 3.0f * px) / size;
    rf = (-1.0f / 3.0f * px + kSqrt3 / 3.0f * py) / size;
  }
  const float sf = -qf - rf;
  int q = static_cast<int>(std::lround(qf)), rr = static_cast<int>(std::lround(rf)), s = static_cast<int>(std::lround(sf));
  const float dq = std::fabs(static_cast<float>(q) - qf), dr = std::fabs(static_cast<float>(rr) - rf),
              ds = std::fabs(static_cast<float>(s) - sf);
  if (dq > dr && dq > ds) q = -rr - s;
  else if (dr > ds) rr = -q - s;
  fromAxial(pointy(), q, rr, c, r);
  return inBounds(c, r);
}

std::vector<std::pair<int, int>> MapHex::disk(int c, int r, int radius) const {
  std::vector<std::pair<int, int>> out;
  radius = std::max(0, radius);
  int q0 = 0, r0 = 0;
  toAxial(pointy(), c, r, q0, r0);
  for (int dq = -radius; dq <= radius; ++dq)
    for (int dr = std::max(-radius, -dq - radius); dr <= std::min(radius, -dq + radius); ++dr) {
      int col = 0, row = 0;
      fromAxial(pointy(), q0 + dq, r0 + dr, col, row);
      if (inBounds(col, row)) out.emplace_back(col, row);
    }
  return out;
}

std::vector<std::pair<int, int>> MapHex::neighbors(int c, int r) const {
  std::vector<std::pair<int, int>> out;
  int q0 = 0, r0 = 0;
  toAxial(pointy(), c, r, q0, r0);
  for (const auto& d : kDirs) {
    int col = 0, row = 0;
    fromAxial(pointy(), q0 + d[0], r0 + d[1], col, row);
    if (inBounds(col, row)) out.emplace_back(col, row);
  }
  return out;
}

int MapHex::floodFill(int c, int r, const HexBrush& brush) {
  if (!inBounds(c, r)) return 0;
  const HexCell from = at(c, r);
  const HexCell to = brush.applyTo(from);
  if (from == to) return 0;
  std::vector<std::pair<int, int>> stack{{c, r}};
  std::vector<char> seen(static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows), 0);
  seen[static_cast<std::size_t>(r * cols + c)] = 1;
  int n = 0;
  while (!stack.empty()) {
    const auto cur = stack.back();
    stack.pop_back();
    set(cur.first, cur.second, to);
    ++n;
    for (const auto& nb : neighbors(cur.first, cur.second)) {
      char& s = seen[static_cast<std::size_t>(nb.second * cols + nb.first)];
      if (!s && at(nb.first, nb.second) == from) {
        s = 1;
        stack.push_back(nb);
      }
    }
  }
  return n;
}

// ------------------------------------------------------------------------------------------ caminos y ríos

bool MapHex::adjacent(int c1, int r1, int c2, int r2) const {
  for (const auto& nb : neighbors(c1, r1))
    if (nb.first == c2 && nb.second == r2) return true;
  return false;
}

std::vector<std::pair<int, int>> MapHex::cellLine(int c1, int r1, int c2, int r2) const {
  int q1 = 0, a1 = 0, q2 = 0, a2 = 0;
  toAxial(pointy(), c1, r1, q1, a1);
  toAxial(pointy(), c2, r2, q2, a2);
  const int dist = std::max({std::abs(q2 - q1), std::abs(a2 - a1), std::abs((q2 + a2) - (q1 + a1))});
  std::vector<std::pair<int, int>> out;
  for (int i = 0; i <= dist; ++i) {
    const float t = dist == 0 ? 0.0f : static_cast<float>(i) / static_cast<float>(dist);
    // el 1e-3 evita que los empates caigan siempre del mismo lado
    const float qf = static_cast<float>(q1) + (static_cast<float>(q2 - q1)) * t + 1e-3f, rf = static_cast<float>(a1) + (static_cast<float>(a2 - a1)) * t + 1e-3f;
    const float sf = -qf - rf;
    int q = static_cast<int>(std::lround(qf)), rr = static_cast<int>(std::lround(rf)), s = static_cast<int>(std::lround(sf));
    const float dq = std::fabs(static_cast<float>(q) - qf), dr = std::fabs(static_cast<float>(rr) - rf), ds = std::fabs(static_cast<float>(s) - sf);
    if (dq > dr && dq > ds) q = -rr - s;
    else if (dr > ds) rr = -q - s;
    int c = 0, r = 0;
    fromAxial(pointy(), q, rr, c, r);
    out.emplace_back(c, r);
  }
  return out;
}

int MapHex::routeAt(int c, int r, const std::string& kind) const {
  for (int i = static_cast<int>(routes.size()) - 1; i >= 0; --i) {
    const MapRoute& ro = routes[static_cast<std::size_t>(i)];
    if (!kind.empty() && ro.kind != kind) continue;
    for (const auto& p : ro.cells)
      if (p.first == c && p.second == r) return i;
  }
  return -1;
}

bool MapHex::routeAppend(std::size_t idx, int c, int r) {
  if (idx >= routes.size() || !inBounds(c, r)) return false;
  MapRoute& ro = routes[idx];
  if (ro.cells.empty()) return false;
  const auto last = ro.cells.back();
  if (last.first == c && last.second == r) return false;
  const std::pair<int, int> target{c, r};
  if (ro.cells.size() >= 2 && ro.cells[ro.cells.size() - 2] == target) {  // volver atrás deshace el último paso
    ro.cells.pop_back();
    return true;
  }
  bool changed = false;
  const auto line = cellLine(last.first, last.second, c, r);
  for (std::size_t i = 1; i < line.size(); ++i) {
    if (!ro.river() && isWater(at(line[i].first, line[i].second))) break;
    if (std::find(ro.cells.begin(), ro.cells.end(), line[i]) != ro.cells.end()) break;
    ro.cells.push_back(line[i]);
    changed = true;
  }
  return changed;
}

namespace {
// Parte cada ruta en los tramos de celdas que no cumplen `bad`; los tramos de menos de 2 celdas se descartan. El primer tramo conserva
// el id y el nombre de la ruta; los demás reciben un id nuevo derivado del suyo.
template <class Pred>
bool splitRoutesWhere(std::vector<MapRoute>& routes, Pred bad) {
  bool changed = false;
  std::vector<MapRoute> out;
  auto idTaken = [&](const std::string& id) {
    for (const auto& r : routes)
      if (r.id == id) return true;
    for (const auto& r : out)
      if (r.id == id) return true;
    return false;
  };
  for (const MapRoute& ro : routes) {
    std::vector<std::vector<std::pair<int, int>>> pieces(1);
    bool cut = false;
    for (const auto& p : ro.cells) {
      if (bad(ro, p)) {
        cut = true;
        if (!pieces.back().empty()) pieces.emplace_back();
      } else {
        pieces.back().push_back(p);
      }
    }
    if (!cut) {
      out.push_back(ro);
      continue;
    }
    changed = true;
    bool first = true;
    int n = 1;
    for (auto& pc : pieces) {
      if (pc.size() < 2) continue;
      MapRoute piece = ro;
      piece.cells = std::move(pc);
      if (!first) {
        std::string id;
        do id = ro.id + "-" + std::to_string(++n);
        while (idTaken(id));
        piece.id = id;
      }
      first = false;
      out.push_back(std::move(piece));
    }
  }
  if (changed) routes = std::move(out);
  return changed;
}
}  // namespace

bool MapHex::removeFromRoutes(int c, int r) {
  return splitRoutesWhere(routes, [&](const MapRoute&, const std::pair<int, int>& p) { return p.first == c && p.second == r; });
}

void MapHex::pruneRoutes() {
  splitRoutesWhere(routes, [&](const MapRoute& ro, const std::pair<int, int>& p) {
    return !inBounds(p.first, p.second) || (!ro.river() && isWater(at(p.first, p.second)));
  });
  routes.erase(std::remove_if(routes.begin(), routes.end(), [](const MapRoute& ro) { return ro.cells.size() < 2; }), routes.end());
}

int MapHex::zoneOwner(int c, int r, int* level) const {
  int best = -1, bestLv = 0;
  for (std::size_t k = 0; k < zones.size(); ++k) {
    const int lv = zoneLevel(zones[k], c, r);
    if (lv > bestLv) {
      best = static_cast<int>(k);
      bestLv = lv;
    }
  }
  if (level) *level = bestLv;
  return best;
}

bool MapHex::paintZone(int zone, int c, int r, int level) {
  if (!inBounds(c, r) || zone < 0 || zone >= static_cast<int>(zones.size())) return false;
  const std::size_t n = static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows);
  const std::size_t idx = static_cast<std::size_t>(r * cols + c);
  level = std::clamp(level, 0, 3);
  bool changed = false;
  for (std::size_t k = 0; k < zones.size(); ++k) {  // un hexágono es de un solo dueño: pintarlo se lo quita a los demás
    MapZone& z = zones[k];
    if (z.levels.size() != n) z.levels.assign(n, '0');
    const char want = static_cast<int>(k) == zone ? static_cast<char>('0' + level) : '0';
    if (z.levels[idx] != want) {
      z.levels[idx] = want;
      changed = true;
    }
  }
  return changed;
}

int MapHex::fillZone(int zone, int c, int r, int level) {
  if (!inBounds(c, r) || zone < 0 || zone >= static_cast<int>(zones.size())) return 0;
  int fromLv = 0;
  const int fromOwner = zoneOwner(c, r, &fromLv);
  if (fromOwner == zone && fromLv == level) return 0;
  std::vector<std::pair<int, int>> stack{{c, r}};
  std::vector<char> seen(static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows), 0);
  seen[static_cast<std::size_t>(r * cols + c)] = 1;
  int n = 0;
  while (!stack.empty()) {
    const auto cur = stack.back();
    stack.pop_back();
    paintZone(zone, cur.first, cur.second, level);
    ++n;
    for (const auto& nb : neighbors(cur.first, cur.second)) {
      char& s = seen[static_cast<std::size_t>(nb.second * cols + nb.first)];
      int lv = 0;
      if (!s && zoneOwner(nb.first, nb.second, &lv) == fromOwner && lv == fromLv) {
        s = 1;
        stack.push_back(nb);
      }
    }
  }
  return n;
}

std::vector<std::pair<char, int>> MapHex::featureCounts() const {
  const HexStyle& s = st();
  std::vector<int> n(s.features.size(), 0);
  for (std::size_t i = 1; i < cells.size(); i += 2) {
    const int f = s.featureIndex(cells[i]);
    if (f >= 0) ++n[static_cast<std::size_t>(f)];
  }
  std::vector<std::pair<char, int>> out;
  for (std::size_t f = 0; f < n.size(); ++f)
    if (n[f] > 0) out.emplace_back(s.features[f].code, n[f]);
  return out;
}

std::string MapHex::colName(int c) {
  std::string s;
  int n = std::max(0, c);
  do {
    s.insert(s.begin(), static_cast<char>('A' + n % 26));
    n = n / 26 - 1;
  } while (n >= 0);
  return s;
}

bool MapHex::parseCellName(const std::string& s, int& c, int& r) const {
  std::size_t i = 0;
  int col = 0;
  while (i < s.size() && s[i] >= 'A' && s[i] <= 'Z') col = col * 26 + (s[i++] - 'A' + 1);
  if (i == 0 || i >= s.size()) return false;
  int row = 0;
  for (; i < s.size(); ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
    row = row * 10 + (s[i] - '0');
  }
  c = col - 1;
  r = row - 1;
  return inBounds(c, r);
}

// ------------------------------------------------------------------------------------------ JSON

Json MapHex::toJson() const {
  Json j = Json::object();
  j["style"] = style;
  j["cols"] = cols;
  j["rows"] = rows;
  j["size"] = std::round(size * 100.0f) / 100.0f;
  j["tiles"] = tiles;
  Json rowsJ = Json::array();
  for (int r = 0; r < rows; ++r)
    rowsJ.push_back(bytesToJsonText(cells.substr(static_cast<std::size_t>(r * cols) * 2, static_cast<std::size_t>(cols) * 2)));
  j["cells"] = std::move(rowsJ);
  if (rots.find_first_not_of('0') != std::string::npos) {  // sin rotaciones no se escribe la clave
    Json rj = Json::array();
    for (int r = 0; r < rows; ++r) rj.push_back(rots.substr(static_cast<std::size_t>(r * cols), static_cast<std::size_t>(cols)));
    j["rot"] = std::move(rj);
  }
  if (!zones.empty()) {
    Json zj = Json::array();
    for (const MapZone& z : zones) {
      Json o = Json::object({{"id", z.id}, {"name", z.name}, {"color", z.color}});
      if (!z.entity.empty()) o["entity"] = z.entity;
      Json lv = Json::array();
      for (int r = 0; r < rows; ++r) lv.push_back(z.levels.substr(static_cast<std::size_t>(r * cols), static_cast<std::size_t>(cols)));
      o["levels"] = std::move(lv);
      zj.push_back(std::move(o));
    }
    j["zones"] = std::move(zj);
  }
  if (!routes.empty()) {
    Json rj = Json::array();
    for (const MapRoute& ro : routes) {
      Json o = Json::object({{"id", ro.id}, {"kind", ro.kind}, {"name", ro.name}});
      if (!ro.entity.empty()) o["entity"] = ro.entity;
      Json cj = Json::array();
      for (const auto& p : ro.cells) cj.push_back(cellName(p.first, p.second));
      o["cells"] = std::move(cj);
      rj.push_back(std::move(o));
    }
    j["routes"] = std::move(rj);
  }
  return j;
}

MapHex MapHex::fromJson(const Json& j) {
  MapHex h;
  if (!j.is_object()) return h;
  const Json* cellsJ = j.contains("cells") && j["cells"].is_array() ? &j["cells"] : nullptr;
  int c = j.value("cols", 0), r = j.value("rows", 0);
  if (cellsJ) {
    if (r <= 0) r = static_cast<int>(cellsJ->size());
    if (c <= 0)
      for (const auto& row : *cellsJ)
        if (row.is_string()) c = std::max(c, static_cast<int>(jsonTextToBytes(row.get<std::string>()).size() / 2));
  }
  if (c <= 0 || r <= 0) return h;
  h.init(c, r, j.value("size", 36.0f), j.value("style", std::string("classic")));
  h.tiles = j.value("tiles", std::string("../Tiles"));
  const HexStyle& st = h.st();
  const Json* rotJ = j.contains("rot") && j["rot"].is_array() ? &j["rot"] : nullptr;
  for (int y = 0; y < r; ++y) {
    std::string row, rrow;
    if (cellsJ && y < static_cast<int>(cellsJ->size()) && (*cellsJ)[static_cast<std::size_t>(y)].is_string())
      row = jsonTextToBytes((*cellsJ)[static_cast<std::size_t>(y)].get<std::string>());
    if (rotJ && y < static_cast<int>(rotJ->size()) && (*rotJ)[static_cast<std::size_t>(y)].is_string())
      rrow = (*rotJ)[static_cast<std::size_t>(y)].get<std::string>();
    for (int x = 0; x < c && static_cast<std::size_t>(x) * 2 + 1 < row.size(); ++x)
      h.set(x, y, sanitize(st, row[static_cast<std::size_t>(x) * 2], row[static_cast<std::size_t>(x) * 2 + 1],
                           static_cast<std::size_t>(x) < rrow.size() ? rrow[static_cast<std::size_t>(x)] : '0'));
  }
  if (j.contains("zones") && j["zones"].is_array())
    for (const auto& zo : j["zones"]) {
      if (!zo.is_object()) continue;
      MapZone z;
      z.id = zo.value("id", std::string());
      z.name = zo.value("name", z.id);
      z.color = zo.value("color", std::string("#ffffff"));
      z.entity = zo.value("entity", std::string());
      z.levels.assign(static_cast<std::size_t>(c) * static_cast<std::size_t>(r), '0');
      if (zo.contains("levels") && zo["levels"].is_array())
        for (int y = 0; y < r && y < static_cast<int>(zo["levels"].size()); ++y) {
          if (!zo["levels"][static_cast<std::size_t>(y)].is_string()) continue;
          const std::string row = zo["levels"][static_cast<std::size_t>(y)].get<std::string>();
          for (int x = 0; x < c && x < static_cast<int>(row.size()); ++x)
            if (row[static_cast<std::size_t>(x)] >= '0' && row[static_cast<std::size_t>(x)] <= '3') z.levels[static_cast<std::size_t>(y * c + x)] = row[static_cast<std::size_t>(x)];
        }
      h.zones.push_back(std::move(z));
    }
  if (j.contains("routes") && j["routes"].is_array())
    for (const auto& ro : j["routes"]) {
      if (!ro.is_object()) continue;
      MapRoute m;
      m.id = ro.value("id", std::string());
      m.kind = ro.value("kind", std::string("road")) == "river" ? "river" : "road";
      m.name = ro.value("name", std::string());
      m.entity = ro.value("entity", std::string());
      if (ro.contains("cells") && ro["cells"].is_array())
        for (const auto& cn : ro["cells"]) {
          int cc = 0, rr = 0;
          if (cn.is_string() && h.parseCellName(cn.get<std::string>(), cc, rr)) m.cells.emplace_back(cc, rr);
        }
      if (m.id.empty()) m.id = "rt" + std::to_string(h.routes.size() + 1);
      if (m.cells.size() >= 2) h.routes.push_back(std::move(m));
    }
  return h;
}

// ------------------------------------------------------------------------------------------ imágenes

namespace {

inline unsigned char channel(unsigned rgb, int shift, float k) {
  return static_cast<unsigned char>(static_cast<float>((rgb >> shift) & 255) * k);
}

}  // namespace

HexImage renderHexImage(const MapHex& hex, float scale, bool lines) {
  HexImage img;
  if (!hex.enabled || hex.cols <= 0 || hex.rows <= 0 || scale <= 0.0f) return img;
  const HexStyle& st = hex.st();
  img.w = std::max(1, static_cast<int>(std::ceil(hex.pixelWidth() * scale)));
  img.h = std::max(1, static_cast<int>(std::ceil(hex.pixelHeight() * scale)));
  img.rgba.assign(static_cast<std::size_t>(img.w) * static_cast<std::size_t>(img.h) * 4, 255);
  const unsigned sea = st.cellColor(st.sea);
  std::vector<int> cellId(static_cast<std::size_t>(img.w) * static_cast<std::size_t>(img.h), -1);
  for (int y = 0; y < img.h; ++y)
    for (int x = 0; x < img.w; ++x) {
      int c = 0, r = 0;
      if (hex.pixelToCell((static_cast<float>(x) + 0.5f) / scale, (static_cast<float>(y) + 0.5f) / scale, c, r))
        cellId[static_cast<std::size_t>(y * img.w + x)] = r * hex.cols + c;
    }
  for (int y = 0; y < img.h; ++y)
    for (int x = 0; x < img.w; ++x) {
      const int id = cellId[static_cast<std::size_t>(y * img.w + x)];
      unsigned rgb = sea;
      if (id >= 0) rgb = st.cellColor(hex.at(id % hex.cols, id / hex.cols));
      bool edge = false;
      if (lines) {
        const int right = x + 1 < img.w ? cellId[static_cast<std::size_t>(y * img.w + x + 1)] : id;
        const int down = y + 1 < img.h ? cellId[static_cast<std::size_t>((y + 1) * img.w + x)] : id;
        edge = right != id || down != id;
      }
      unsigned char* p = &img.rgba[static_cast<std::size_t>(y * img.w + x) * 4];
      const float k = edge ? 0.55f : 1.0f;
      p[0] = channel(rgb, 16, k);
      p[1] = channel(rgb, 8, k);
      p[2] = channel(rgb, 0, k);
      p[3] = 255;
    }
  return img;
}

const std::vector<unsigned char>* HexTileSet::get(const HexCell& cell) const {
  if (!style || w <= 0 || h <= 0) return nullptr;
  const std::size_t i = style->tileIndex(cell);
  if (i >= rgba.size() || rgba[i].size() != static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4) return nullptr;
  return &rgba[i];
}

HexImage renderHexImageTiles(const MapHex& hex, float scale, const HexTileSet& tiles) {
  HexImage img = renderHexImage(hex, scale, false);  // base de colores planos (cubre huecos y tiles que faltan)
  if (img.w <= 0 || tiles.w <= 0 || tiles.h <= 0) return img;
  const auto box = hex.tileBox();
  for (int y = 0; y < img.h; ++y)
    for (int x = 0; x < img.w; ++x) {
      const float mx = (static_cast<float>(x) + 0.5f) / scale, my = (static_cast<float>(y) + 0.5f) / scale;
      int c = 0, r = 0;
      if (!hex.pixelToCell(mx, my, c, r)) continue;
      const HexCell cell = hex.at(c, r);
      const std::vector<unsigned char>* tile = tiles.get(cell);
      if (!tile) continue;
      const auto ctr = hex.center(c, r);
      float dx = mx - ctr.first, dy = my - ctr.second;
      if (cell.rot > '0' && cell.rot <= '5') {  // deshacer la rotación de la celda
        const float a = -1.0471976f * static_cast<float>(cell.rot - '0');
        const float ca = std::cos(a), sa = std::sin(a);
        const float rx = dx * ca - dy * sa, ry = dx * sa + dy * ca;
        dx = rx;
        dy = ry;
      }
      // posición dentro del tile: su caja está centrada en el centro del hexágono
      const float u = (dx + box.first * 0.5f) / box.first * static_cast<float>(tiles.w) - 0.5f;
      const float v = (dy + box.second * 0.5f) / box.second * static_cast<float>(tiles.h) - 0.5f;
      const int x0 = static_cast<int>(std::floor(u)), y0 = static_cast<int>(std::floor(v));
      const float fx = u - static_cast<float>(x0), fy = v - static_cast<float>(y0);
      float acc[4] = {0, 0, 0, 0};
      for (int ddy = 0; ddy < 2; ++ddy)
        for (int ddx = 0; ddx < 2; ++ddx) {
          const int sx = std::clamp(x0 + ddx, 0, tiles.w - 1), sy = std::clamp(y0 + ddy, 0, tiles.h - 1);
          const float wgt = (ddx ? fx : 1.0f - fx) * (ddy ? fy : 1.0f - fy);
          const unsigned char* s = &(*tile)[static_cast<std::size_t>(sy * tiles.w + sx) * 4];
          const float a = static_cast<float>(s[3]) / 255.0f;  // alfa premultiplicado para no sangrar color en los bordes
          acc[0] += wgt * a * static_cast<float>(s[0]);
          acc[1] += wgt * a * static_cast<float>(s[1]);
          acc[2] += wgt * a * static_cast<float>(s[2]);
          acc[3] += wgt * a;
        }
      unsigned char* p = &img.rgba[static_cast<std::size_t>(y * img.w + x) * 4];
      const float a = std::clamp(acc[3], 0.0f, 1.0f);
      for (int k = 0; k < 3; ++k) {
        const float src = acc[3] > 1e-4f ? acc[k] / acc[3] : 0.0f;
        p[k] = static_cast<unsigned char>(std::clamp(src * a + static_cast<float>(p[k]) * (1.0f - a), 0.0f, 255.0f));
      }
      p[3] = 255;
    }
  return img;
}

}  // namespace dw
