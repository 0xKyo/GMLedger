#include <doctest/doctest.h>

#include "TestUtil.h"
#include "core/Project.h"
#include "map/HexMap.h"
#include "map/MapDoc.h"

using namespace dw;
namespace fs = std::filesystem;

namespace {
const char* const kStyles[] = {"classic", "martins"};
}

TEST_CASE("hex: tablas de los dos juegos de tiles") {
  const HexStyle& c = hexStyleById("classic");
  CHECK(c.biomes.size() == 11);
  CHECK(c.features.size() == 27 + 77);  // los 27 originales + los de la carpeta features/
  CHECK_FALSE(c.pointy);
  for (std::size_t i = 0; i < c.biomes.size(); ++i) CHECK(c.biomeIndex(c.biomes[i].code) == static_cast<int>(i));
  for (std::size_t i = 0; i < c.features.size(); ++i) {
    CHECK(c.featureIndex(c.features[i].code) == static_cast<int>(i));
    CHECK(c.features[i].number == static_cast<int>(i) + 1);
    CHECK(std::string(c.features[i].file).size() > 0);
  }
  CHECK(c.features.back().landmark);  // «Tundra: templo»
  using Layers = std::vector<std::string>;  // fondo + dibujo con transparencia
  CHECK(c.layerPatterns(HexCell{'g', 'F', '0'}) == Layers{"terrain/greenlands.png", "features/forest.png"});
  CHECK(c.layerPatterns(c.sea) == Layers{"terrain/water.png", "features/water.png"});
  CHECK(c.layerPatterns(HexCell{'i', 'V', '0'}) == Layers{"terrain/icelands.png", "features/vulcano.png"});
  CHECK(c.layerPatterns(HexCell{'x', 'F', '0'}).empty());
  CHECK(c.cellColor(c.sea) == c.features[static_cast<std::size_t>(c.featureIndex('~'))].rgb);
  CHECK(c.cellColor(HexCell{'s', '.', '0'}) == c.biomes[static_cast<std::size_t>(c.biomeIndex('s'))].rgb);  // llanura: color del bioma

  const HexStyle& m = hexStyleById("martins");
  CHECK(m.pointy);
  CHECK(m.biomes.size() == 5);
  CHECK(m.features.size() == 20);
  CHECK(m.layerPatterns(HexCell{'d', '1', '0'}) == Layers{"terrain/martins-desert.png", "features/desert_01_*"});
  CHECK(m.layerPatterns(HexCell{'t', 'k', '0'}) == Layers{"terrain/martins-tundra.png", "features/tundra_20_*"});  // la variante 20 se escribe «k»
  CHECK(m.layerPatterns(m.sea).empty());                            // el mar no tiene tile: color plano
  CHECK(m.valid(m.sea));
  CHECK(&hexStyleById("no-existe") == &hexStyleById("classic"));
  CHECK(hexStyles().size() == 2);
}

TEST_CASE("hex: el centro de cada celda vuelve a su celda (los dos estilos)") {
  for (const char* style : kStyles) {
    MapHex h;
    h.init(13, 9, 20.0f, style);
    for (int r = 0; r < h.rows; ++r)
      for (int c = 0; c < h.cols; ++c) {
        const auto ctr = h.center(c, r);
        int cc = -1, rr = -1;
        REQUIRE_MESSAGE(h.pixelToCell(ctr.first, ctr.second, cc, rr), style);
        CHECK(cc == c);
        CHECK(rr == r);
        // un punto cerca del centro (dentro del círculo inscrito) sigue siendo la misma celda
        int c2 = -1, r2 = -1;
        REQUIRE(h.pixelToCell(ctr.first + h.size * 0.4f, ctr.second - h.size * 0.3f, c2, r2));
        CHECK(c2 == c);
        CHECK(r2 == r);
      }
    int c = 0, r = 0;
    CHECK_FALSE(h.pixelToCell(-5.0f, -5.0f, c, r));
    CHECK_FALSE(h.pixelToCell(h.pixelWidth() + 50.0f, 10.0f, c, r));
    // el tamaño cubre hasta el borde del último hexágono
    const auto last = h.center(h.cols - 1, h.rows - 1);
    const auto box = h.tileBox();
    CHECK(last.first + box.first * 0.5f <= h.pixelWidth() + 0.01f);
    CHECK(last.second + box.second * 0.5f <= h.pixelHeight() + 0.01f);
  }
}

TEST_CASE("hex: vecindad, disco, pincel y relleno (los dos estilos)") {
  for (const char* style : kStyles) {
    CAPTURE(style);
    MapHex h;
    h.init(11, 11, 10.0f, style);
    CHECK(h.neighbors(5, 5).size() == 6);
    CHECK(h.neighbors(0, 0).size() < 6);
    CHECK(h.disk(5, 5, 0).size() == 1);
    CHECK(h.disk(5, 5, 1).size() == 7);
    CHECK(h.disk(5, 5, 2).size() == 19);
    CHECK(h.disk(0, 0, 2).size() < 19);  // recortado por el borde
    for (const auto& nb : h.neighbors(5, 5)) {
      const auto a = h.center(5, 5), b = h.center(nb.first, nb.second);
      CHECK(std::hypot(b.first - a.first, b.second - a.second) == doctest::Approx(MapHex::kSqrt3 * h.size).epsilon(0.001));
    }
    // el vecino de un vecino que vuelve es la celda original (la relación es simétrica)
    for (const auto& nb : h.neighbors(4, 4)) {
      bool back = false;
      for (const auto& n2 : h.neighbors(nb.first, nb.second)) back |= (n2.first == 4 && n2.second == 4);
      CHECK(back);
    }

    const HexStyle& st = h.st();
    const char b1 = st.biomes[0].code, b2 = st.biomes[1].code;
    const char f1 = st.features[1].code, f2 = st.features[2].code;
    HexBrush brush;
    brush.biome = b1;
    brush.feature = f1;
    CHECK(h.paint(2, 2, brush));
    CHECK(h.at(2, 2) == HexCell{b1, f1, '0'});
    CHECK_FALSE(h.paint(2, 2, brush));  // ya valía eso
    HexBrush onlyBiome = brush;
    onlyBiome.biome = b2;
    onlyBiome.useFeature = false;
    CHECK(h.paint(2, 2, onlyBiome));
    CHECK(h.at(2, 2) == HexCell{b2, f1, '0'});  // el elemento se conservó
    HexBrush onlyFeature = brush;
    onlyFeature.feature = f2;
    onlyFeature.useBiome = false;
    CHECK(h.paint(2, 2, onlyFeature));
    CHECK(h.at(2, 2) == HexCell{b2, f2, '0'});  // el bioma se conservó
    CHECK(h.at(-1, 0).biome == '\0');
    CHECK_FALSE(h.paint(99, 99, brush));

    // un muro de f1 en la columna 5 separa dos zonas de mar
    HexBrush wall;
    wall.feature = f1;
    wall.biome = st.sea.biome;
    for (int r = 0; r < h.rows; ++r) h.paint(5, r, wall);
    HexBrush other;
    other.feature = f2;
    other.biome = st.sea.biome;
    CHECK(h.floodFill(0, 0, other) > 0);
    CHECK(h.at(0, 0).feature == f2);
    CHECK(h.at(4, 5).feature == f2);
    CHECK(h.at(6, 5) == st.sea);  // el otro lado no se tocó
    CHECK(h.at(5, 5).feature == f1);
    CHECK(h.floodFill(0, 0, other) == 0);  // ya valía eso

    // resize conserva el contenido anclado arriba a la izquierda
    h.resize(14, 8);
    CHECK(h.cols == 14);
    CHECK(h.rows == 8);
    CHECK(h.at(0, 0).feature == f2);
    CHECK(h.at(5, 5).feature == f1);
    CHECK(h.at(13, 7) == st.sea);
    CHECK(h.cells.size() == 14u * 8u * 2u);
    CHECK(h.rots.size() == 14u * 8u);
    int total = 0;
    for (const auto& cnt : h.featureCounts()) total += cnt.second;
    CHECK(total == 14 * 8);
  }
}

TEST_CASE("hex: rotación de las celdas") {
  MapHex h;
  h.init(6, 6, 20.0f);
  HexBrush river;
  river.feature = '=';
  river.rot = '2';
  CHECK(h.paint(1, 1, river));
  CHECK(h.at(1, 1).rot == '2');
  river.rot = '3';
  CHECK(h.paint(1, 1, river));  // solo cambió la rotación
  CHECK(h.at(1, 1) == HexCell{'g', '=', '3'});
  HexBrush biomeOnly;
  biomeOnly.biome = 'r';
  biomeOnly.useFeature = false;
  biomeOnly.rot = '5';
  CHECK(h.paint(1, 1, biomeOnly));
  CHECK(h.at(1, 1) == HexCell{'r', '=', '3'});  // pintar solo el bioma no toca la rotación
  // la rotación sobrevive al JSON; sin rotaciones no se escribe la clave
  MapDoc d;
  d.hex = h;
  d.syncHexExtent();
  const MapDoc back = MapDoc::fromJson(Json::parse(d.toJson().dump()));
  CHECK(back.hex.at(1, 1) == HexCell{'r', '=', '3'});
  CHECK(back == d);
  MapHex flat;
  flat.init(3, 3, 10.0f);
  CHECK_FALSE(flat.toJson().contains("rot"));
  // una rotación inválida se corrige
  Json j = d.toJson();
  j["hex"]["rot"][1] = "0x9000";
  CHECK(MapDoc::fromJson(j).hex.at(1, 1).rot == '0');
}

TEST_CASE("hex: nombres de celda tipo planilla") {
  CHECK(MapHex::colName(0) == "A");
  CHECK(MapHex::colName(25) == "Z");
  CHECK(MapHex::colName(26) == "AA");
  CHECK(MapHex::colName(63) == "BL");
  MapHex h;
  h.init(64, 44, 10.0f);
  for (int c : {0, 7, 25, 26, 63})
    for (int r : {0, 9, 43}) {
      int cc = -1, rr = -1;
      REQUIRE(h.parseCellName(h.cellName(c, r), cc, rr));
      CHECK(cc == c);
      CHECK(rr == r);
    }
  int c = 0, r = 0;
  CHECK(h.cellName(2, 0) == "C1");
  CHECK_FALSE(h.parseCellName("A0", c, r));
  CHECK_FALSE(h.parseCellName("A45", c, r));
  CHECK_FALSE(h.parseCellName("BM1", c, r));
  CHECK_FALSE(h.parseCellName("12", c, r));
  CHECK_FALSE(h.parseCellName("A", c, r));
}

TEST_CASE("hex: JSON del mapa hace ida y vuelta y se sincroniza el tamaño") {
  for (const char* style : kStyles) {
    MapDoc d;
    d.hex.init(7, 5, 24.0f, style);
    const HexStyle& st = d.hex.st();
    d.hex.set(3, 2, HexCell{st.biomes[0].code, st.features[3].code, '0'});
    d.hex.set(0, 0, HexCell{st.biomes[1].code, st.features[1].code, '0'});
    d.pins.push_back({"p1", 10, 20, "capital", "Capital", "", "#e0b84a", false});
    d.scale.unit = "km";
    d.syncHexExtent();
    CHECK(d.imageW == static_cast<int>(d.hex.pixelWidth() + 0.999f));
    CHECK(d.imageH == static_cast<int>(d.hex.pixelHeight() + 0.999f));
    const MapDoc back = MapDoc::fromJson(Json::parse(d.toJson().dump()));
    CHECK(back == d);
    CHECK(back.hex.style == style);
    CHECK(back.hex.at(3, 2) == d.hex.at(3, 2));
  }

  // caracteres desconocidos y filas cortas no rompen la carga
  MapDoc d;
  d.hex.init(7, 5, 24.0f);
  Json j = d.toJson();
  j["hex"]["cells"][0] = "gFqZ~";
  const MapDoc dirty = MapDoc::fromJson(j);
  CHECK(dirty.hex.cols == 7);
  CHECK(dirty.hex.at(0, 0) == HexCell{'g', 'F', '0'});
  CHECK(dirty.hex.at(1, 0) == dirty.hex.st().sea);  // «qZ» no es un tile válido
  CHECK(dirty.hex.at(6, 0) == dirty.hex.st().sea);  // fila corta: lo que falta es mar

  // sin capa hexagonal no se escribe la clave (los mapas de imagen no cambian)
  MapDoc plain;
  plain.image = "assets/x.png";
  CHECK_FALSE(plain.toJson().contains("hex"));
}

TEST_CASE("hex: exportar a imagen (colores planos y con tiles)") {
  for (const char* style : kStyles) {
    CAPTURE(style);
    MapHex h;
    h.init(4, 3, 10.0f, style);
    const HexStyle& st = h.st();
    const HexCell target{st.biomes[0].code, st.features[1].code, '0'};
    h.set(1, 1, target);
    const HexImage img = renderHexImage(h, 2.0f, false);
    REQUIRE(img.w > 0);
    CHECK(img.w == static_cast<int>(std::ceil(h.pixelWidth() * 2.0f)));
    CHECK(img.h == static_cast<int>(std::ceil(h.pixelHeight() * 2.0f)));
    CHECK(img.rgba.size() == static_cast<std::size_t>(img.w) * static_cast<std::size_t>(img.h) * 4);
    const auto ctr = h.center(1, 1);
    const int x = static_cast<int>(ctr.first * 2.0f), y = static_cast<int>(ctr.second * 2.0f);
    const unsigned char* p = &img.rgba[static_cast<std::size_t>(y * img.w + x) * 4];
    const unsigned want = st.cellColor(target);
    CHECK(p[0] == ((want >> 16) & 255));
    CHECK(p[1] == ((want >> 8) & 255));
    CHECK(p[2] == (want & 255));
    CHECK(renderHexImage(h, 2.0f, true).rgba != img.rgba);  // con líneas hay píxeles de borde más oscuros
    CHECK_FALSE(renderHexImage(MapHex{}, 1.0f, false).w > 0);

    // con tiles: un tile de 8×8 todo rojo opaco reemplaza el color plano de esa celda y de ninguna otra
    HexTileSet set;
    set.style = &st;
    set.w = 8;
    set.h = 8;
    set.rgba.resize(st.tileCount());
    const std::size_t idx = st.tileIndex(target);
    set.rgba[idx].assign(8u * 8u * 4u, 0);
    for (std::size_t i = 0; i < set.rgba[idx].size(); i += 4) {
      set.rgba[idx][i] = 255;
      set.rgba[idx][i + 3] = 255;
    }
    CHECK(set.has(target));
    CHECK_FALSE(set.has(st.sea));
    const HexImage tiled = renderHexImageTiles(h, 2.0f, set);
    REQUIRE(tiled.w == img.w);
    const unsigned char* q = &tiled.rgba[static_cast<std::size_t>(y * tiled.w + x) * 4];
    CHECK(q[0] == 255);
    CHECK(q[1] == 0);
    CHECK(q[2] == 0);
    const auto sea = h.center(3, 2);
    const std::size_t si = static_cast<std::size_t>(static_cast<int>(sea.second * 2.0f) * img.w + static_cast<int>(sea.first * 2.0f)) * 4;
    CHECK(tiled.rgba[si] == img.rgba[si]);  // el mar sin tile conserva el color plano

    // rotado 180° (3 × 60°) el tile uniforme se ve igual en el centro
    h.set(1, 1, HexCell{target.biome, target.feature, '3'});
    const HexImage rot = renderHexImageTiles(h, 2.0f, set);
    CHECK(rot.rgba[static_cast<std::size_t>(y * rot.w + x) * 4] == 255);
  }
}

TEST_CASE("proyecto: mapa hexagonal (crear, pintar con undo, persistir)") {
  for (const char* style : kStyles) {
    CAPTURE(style);
    TempDir dir;
    std::string id;
    HexCell painted;
    {
      std::string err;
      auto p = Project::create(dir.path, "Prueba", err);
      REQUIRE_MESSAGE(p != nullptr, err);
      id = p->createHexMap("Mundo", 30, 20, 28.0f, style);
      const MapDoc* d = p->mapDoc(id);
      REQUIRE(d);
      CHECK(d->hex.enabled);
      CHECK(d->hex.style == style);
      CHECK(d->image.empty());
      CHECK(d->imageW > 0);
      const HexStyle& st = d->hex.st();
      painted = HexCell{st.biomes[0].code, st.features[1].code, '4'};
      MapDoc edit = *d;
      edit.hex.set(4, 4, painted);
      edit.pins.push_back({"p1", 5, 6, "port", "Puerto", "", "#e0b84a", false});
      p->editMap(id, edit, "Pintar terreno", "hexpaint");
      p->sealMerge();
      CHECK(p->mapDoc(id)->hex.at(4, 4) == painted);
      p->undo();
      CHECK(p->mapDoc(id)->hex.at(4, 4) == st.sea);
      p->redo();
      p->flush(true);
    }
    std::string err;
    auto p2 = Project::open(dir.path, err);
    REQUIRE_MESSAGE(p2 != nullptr, err);
    const MapDoc* d = p2->mapDoc(id);
    REQUIRE(d);
    CHECK(d->hex.enabled);
    CHECK(d->hex.style == style);
    CHECK(d->hex.cols == 30);
    CHECK(d->hex.rows == 20);
    CHECK(d->hex.at(4, 4) == painted);
    CHECK(d->pins.size() == 1);
    CHECK(d->imageW > 0);
  }
}

TEST_CASE("hex: descripción de cada tile y lugares singulares") {
  const HexStyle& c = hexStyleById("classic");
  CHECK(c.describe(HexCell{'g', '.', '0'}) == "Llanura");
  CHECK(c.describe(HexCell{'d', 'w', '0'}) == "Pantano");
  CHECK(c.describe(HexCell{'r', 'M', '0'}) == "Montañas");
  CHECK(c.describe(c.sea) == "Agua");
  CHECK(c.describe(HexCell{'x', 'M', '0'}).empty());
  // singulares: lo que debe estar vinculado a una entidad; el terreno corriente no
  for (char f : std::string("PKCTvcAHRGIWYS")) CHECK_MESSAGE(c.landmark(HexCell{'g', f, '0'}), f);
  for (char f : std::string(".tFhMVwo=a~xz")) CHECK_FALSE_MESSAGE(c.landmark(HexCell{'g', f, '0'}), f);
  const HexStyle& m = hexStyleById("martins");
  CHECK(m.describe(HexCell{'d', '9', '0'}) == "Desierto: oasis");
  CHECK(m.describe(HexCell{'m', '4', '0'}) == "Montaña: volcán");
  CHECK(m.describe(m.sea) == "Mar");
  CHECK(m.landmark(HexCell{'f', 'f', '0'}));    // variante 15 del bosque: aldea
  CHECK(m.landmark(HexCell{'d', '4', '0'}));    // cementerio del desierto
  CHECK_FALSE(m.landmark(HexCell{'f', '1', '0'}));
  CHECK_FALSE(m.landmark(m.sea));
}

TEST_CASE("hex: zonas de influencia (JSON, redimensionado, niveles)") {
  MapDoc d;
  d.hex.init(8, 6, 20.0f);
  MapZone z;
  z.id = "mahirum";
  z.name = "Mahirum";
  z.color = "#1f9d94";
  z.entity = "mahirum-1";
  z.levels.assign(8u * 6u, '0');
  z.levels[static_cast<std::size_t>(2 * 8 + 3)] = '3';
  z.levels[static_cast<std::size_t>(5 * 8 + 7)] = '1';
  d.hex.zones.push_back(z);
  d.syncHexExtent();
  CHECK(d.hex.zoneLevel(d.hex.zones[0], 3, 2) == 3);
  CHECK(d.hex.zoneLevel(d.hex.zones[0], 7, 5) == 1);
  CHECK(d.hex.zoneLevel(d.hex.zones[0], 0, 0) == 0);
  CHECK(d.hex.zoneLevel(d.hex.zones[0], 99, 99) == 0);
  const MapDoc back = MapDoc::fromJson(Json::parse(d.toJson().dump()));
  CHECK(back == d);
  CHECK(back.hex.zones.size() == 1);
  CHECK(back.hex.zones[0].entity == "mahirum-1");
  // sin zonas no se escribe la clave
  MapHex none;
  none.init(3, 3, 10.0f);
  CHECK_FALSE(none.toJson().contains("zones"));
  // niveles inválidos se ignoran
  Json j = d.toJson();
  j["hex"]["zones"][0]["levels"][2] = "000X9000";
  CHECK(MapDoc::fromJson(j).hex.zoneLevel(MapDoc::fromJson(j).hex.zones[0], 3, 2) == 0);
  // al agrandar el mapa las zonas conservan su contenido anclado arriba a la izquierda; al achicarlo recortan
  MapHex h = d.hex;
  h.resize(10, 8);
  REQUIRE(h.zones[0].levels.size() == 80u);
  CHECK(h.zoneLevel(h.zones[0], 3, 2) == 3);
  CHECK(h.zoneLevel(h.zones[0], 9, 7) == 0);
  h.resize(4, 3);
  CHECK(h.zones[0].levels.size() == 12u);
  CHECK(h.zoneLevel(h.zones[0], 3, 2) == 3);
}

TEST_CASE("hex: pintar y rellenar zonas sin solapamientos") {
  MapHex h;
  h.init(8, 6, 36.0f);
  for (const char* id : {"a", "b"}) {
    MapZone z;
    z.id = id;
    h.zones.push_back(z);  // levels vacío: se crea al pintar
  }
  CHECK(h.paintZone(0, 2, 2, 3));
  CHECK_FALSE(h.paintZone(0, 2, 2, 3));
  CHECK(h.zoneOwner(2, 2) == 0);
  CHECK(h.paintZone(1, 2, 2, 1));  // se la quita a la zona 0
  int lv = 0;
  CHECK(h.zoneOwner(2, 2, &lv) == 1);
  CHECK(lv == 1);
  CHECK(h.zoneLevel(h.zones[0], 2, 2) == 0);
  CHECK(h.zoneOwner(0, 0) == -1);
  CHECK_FALSE(h.paintZone(0, 99, 99, 2));
  // el relleno cubre la región contigua con el mismo dueño y nivel (todo el mapa sin dueño menos la celda ya pintada)
  CHECK(h.fillZone(0, 0, 0, 2) == 8 * 6 - 1);
  CHECK(h.zoneOwner(2, 2) == 1);
  CHECK(h.zoneOwner(7, 5, &lv) == 0);
  CHECK(lv == 2);
  CHECK(h.fillZone(0, 0, 0, 2) == 0);
}

TEST_CASE("hex: los elementos con código de 0x80 en adelante sobreviven al JSON") {
  MapHex h;
  h.init(4, 3, 36.0f);
  const HexStyle& st = h.st();
  const char hi = st.features.back().code;  // 0xA1..0xFF
  REQUIRE(static_cast<unsigned char>(hi) >= 0xA1);
  CHECK(h.set(1, 1, HexCell{'g', hi, '2'}));
  const MapHex back = MapHex::fromJson(h.toJson());
  CHECK(back.at(1, 1).feature == hi);
  CHECK(back.at(1, 1).rot == '2');
  CHECK(back.at(0, 0) == h.at(0, 0));
  CHECK(back.cells == h.cells);
  const std::string text = h.toJson().dump();
  const std::size_t at = text.find(std::string(1, hi));  // en el JSON va como UTF-8 de 2 bytes (0xC2/0xC3 + continuación), no como byte suelto
  REQUIRE(at != std::string::npos);
  REQUIRE(at > 0);
  CHECK((static_cast<unsigned char>(text[at - 1]) == 0xC2 || static_cast<unsigned char>(text[at - 1]) == 0xC3));
}

TEST_CASE("hex: caminos y ríos (trazado, agua, borrado y JSON)") {
  MapHex h;
  h.init(10, 8, 36.0f);
  for (int r = 0; r < 8; ++r)
    for (int c = 0; c < 10; ++c) h.set(c, r, HexCell{'g', '.', '0'});
  CHECK(h.adjacent(2, 2, 3, 2));
  CHECK_FALSE(h.adjacent(2, 2, 5, 5));
  const auto line = h.cellLine(0, 3, 6, 3);
  CHECK(line.front() == std::make_pair(0, 3));
  CHECK(line.back() == std::make_pair(6, 3));
  for (std::size_t i = 1; i < line.size(); ++i) CHECK(h.adjacent(line[i - 1].first, line[i - 1].second, line[i].first, line[i].second));

  MapRoute road;
  road.id = "rt1";
  road.kind = "road";
  road.name = "Camino Real";
  road.cells = {{0, 3}};
  h.routes.push_back(road);
  CHECK(h.routeAppend(0, 6, 3));  // sigue la línea de celdas hasta el destino
  CHECK(h.routes[0].cells.size() >= 7);
  CHECK(h.routes[0].cells.back() == std::make_pair(6, 3));
  // volver sobre la celda anterior deshace el último paso
  const std::size_t n = h.routes[0].cells.size();
  const auto prev = h.routes[0].cells[n - 2];
  CHECK(h.routeAppend(0, prev.first, prev.second));
  CHECK(h.routes[0].cells.size() == n - 1);

  // un camino se detiene antes del agua; un río no
  h.set(8, 3, HexCell{'W', '~', '0'});
  CHECK(h.routeAppend(0, 9, 3));
  CHECK_FALSE(MapHex::isWater(h.at(h.routes[0].cells.back().first, h.routes[0].cells.back().second)));
  MapRoute river;
  river.id = "rt2";
  river.kind = "river";
  river.cells = {{7, 0}};
  h.routes.push_back(river);
  CHECK(h.routeAppend(1, 7, 5));
  CHECK(h.routes[1].cells.back() == std::make_pair(7, 5));

  // routeAt distingue el tipo
  CHECK(h.routeAt(0, 3) == 0);
  CHECK(h.routeAt(0, 3, "river") == -1);
  CHECK(h.routeAt(9, 7) == -1);

  // JSON
  const MapHex back = MapHex::fromJson(h.toJson());
  REQUIRE(back.routes.size() == 2);
  CHECK(back.routes[0].name == "Camino Real");
  CHECK(back.routes[0].cells == h.routes[0].cells);
  CHECK(back.routes[1].river());

  // borrar una celda del medio parte la ruta en dos (los tramos de 1 celda desaparecen)
  MapHex g = back;
  const auto mid = g.routes[1].cells[2];
  CHECK(g.removeFromRoutes(mid.first, mid.second));
  CHECK(g.routes.size() >= 2);
  CHECK(g.routeAt(mid.first, mid.second) == -1);

  // pintar agua sobre un camino y limpiar: el camino se parte; las rutas fuera de la grilla se descartan
  MapHex w = back;
  const auto wc = w.routes[0].cells[3];
  w.set(wc.first, wc.second, HexCell{'W', '~', '0'});
  w.pruneRoutes();
  CHECK(w.routeAt(wc.first, wc.second, "road") == -1);
  w.resize(3, 3);
  for (const auto& ro : w.routes)
    for (const auto& p : ro.cells) CHECK(w.inBounds(p.first, p.second));
}
