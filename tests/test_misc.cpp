// Cobertura de piezas sueltas: rutas, ajustes, campos configurables, mapas, encuentros, store y exportación.
#include <doctest/doctest.h>

#include <chrono>
#include <fstream>
#include <thread>

#include "TestUtil.h"
#include "app/Settings.h"
#include "core/FieldDefs.h"
#include "core/Project.h"
#include "map/MapDoc.h"
#include "party/Encounter.h"
#include "store/Store.h"
#include "store/Yaml.h"
#include "tools/Exporter.h"
#include "util/Paths.h"
#include "util/Text.h"

using namespace dw;
namespace fs = std::filesystem;

TEST_CASE("rutas: UTF-8 ida y vuelta y separadores genéricos") {
  const std::string s = "carpeta/Dûrgak/ñandú.md";
  const fs::path p = paths::fromUtf8(s);
  CHECK(paths::toGenericUtf8(p) == s);
  CHECK(paths::toUtf8(paths::fromUtf8("Ilī-Rabum.md")) == "Ilī-Rabum.md");
  CHECK(paths::toGenericUtf8(fs::path("a") / "b" / "c.md") == "a/b/c.md");
}

TEST_CASE("ajustes: guardar y cargar sin tocar la carpeta del usuario") {
  TempDir dir;
  Settings s;
  s.theme = "pergamino";
  s.uiScale = 1.25f;
  s.shortcuts["save"] = "Ctrl+Shift+S";
  for (int i = 0; i < 12; ++i) s.addRecent("proj" + std::to_string(i % 10));
  REQUIRE(s.saveTo(dir.path / "settings.json"));
  const Settings b = Settings::loadFrom(dir.path / "settings.json");
  CHECK(b.theme == "pergamino");
  CHECK(b.uiScale == doctest::Approx(1.25f));
  CHECK(b.shortcut("save") == "Ctrl+Shift+S");
  CHECK(b.shortcut("undo") == "Ctrl+Z");  // atajo por defecto
  CHECK(b.recent.size() <= 8);
  CHECK(b.recent.front() == "proj1");     // el último agregado va primero y sin duplicados

  // archivo inexistente o roto: valores por defecto, sin excepción
  CHECK(Settings::loadFrom(dir.path / "no-existe.json").theme == "oscuro");
  {
    std::ofstream(dir.path / "roto.json") << "{ esto no es json";
  }
  CHECK(Settings::loadFrom(dir.path / "roto.json").theme == "oscuro");
}

TEST_CASE("campos y tipos de enlace configurables desde campaign.yaml") {
  const auto cfg = yaml::parse(
      "types:\n"
      "  npc:\n"
      "    fields:\n"
      "      - key: faith\n"
      "        label: Fe\n"
      "        kind: choice\n"
      "        options: [Luz, Sombra]\n"
      "      - key: patron\n"
      "        kind: entity\n"
      "        entity_type: npc\n"
      "link_kinds:\n"
      "  betrays: Traiciona a\n");
  REQUIRE(cfg.ok());
  const auto defs = fieldDefsFor(cfg.value, "npc");
  REQUIRE(defs.size() == 2);
  CHECK(defs[0].key == "faith");
  CHECK(defs[0].label == "Fe");
  CHECK(defs[0].options == std::vector<std::string>{"Luz", "Sombra"});
  CHECK(defs[1].label == "patron");  // sin label: usa la clave
  CHECK(defs[1].entityType == "npc");
  CHECK(fieldDefsFor(cfg.value, "location").size() == defaultFieldDefs("location").size());  // sin override
  const auto kinds = linkKindsFor(cfg.value);
  REQUIRE(kinds.size() == 1);
  CHECK(linkKindLabel(kinds, "betrays") == "Traiciona a");
  CHECK(linkKindLabel(defaultLinkKinds(), "mention") == "Mención");
  CHECK(fieldDefsFor(Json::object(), "npc").size() == defaultFieldDefs("npc").size());
}

TEST_CASE("mapas: JSON raro no revienta y la niebla tolera coordenadas fuera de rango") {
  const MapDoc d = MapDoc::fromJson(Json::parse(R"({"grid":{"size":"grande"},"pins":[{"x":"a"},5,null],"tokens":"no","strokes":[{"points":[[1],[1,2,3],"x"]}],"fog":{"ops":[{"shape":"circle","r":"?"}]}})"));
  CHECK(d.grid.size == doctest::Approx(70.0f));  // valor por defecto cuando el dato no sirve
  CHECK(MapDoc::fromJson(Json::array()).pins.empty());
  CHECK(MapDoc::fromJson(Json()).image.empty());

  FogMask m;
  m.rebuild(MapFog{}, 0, 0);  // imagen vacía
  m.apply(FogOp{});
  (void)m.revealedAt(5, 5);  // solo debe poder consultarse sin fallar
  MapFog fog;
  fog.enabled = true;
  m.rebuild(fog, 1000, 500);
  FogOp op;
  op.shape = FogOp::Shape::Circle;
  op.x = -500;
  op.y = 9000;
  op.r = 400;
  m.apply(op);                      // totalmente fuera
  op.r = 0;
  m.apply(op);                      // radio cero
  op.shape = FogOp::Shape::Rect;
  op.x = 900;
  op.y = 400;
  op.w = -300;                      // ancho negativo (se normaliza)
  op.h = 5000;
  m.apply(op);
  CHECK(m.revealedAt(800, 450));
  CHECK_FALSE(m.revealedAt(10, 10));
}

TEST_CASE("encuentros: datos mínimos, índices fuera de rango y semilla reproducible") {
  const Encounter empty = Encounter::fromJson(Json::object());
  CHECK(empty.combatants.empty());
  CHECK(empty.active == 0);
  Encounter e = Encounter::fromJson(Json::parse(R"({"active":99,"combatants":[{"name":"A"},{"id":"c2","name":"B","hp":"x"}]})"));
  CHECK(e.active == 0);
  CHECK(e.combatants.size() == 2);
  e.nextTurn();
  e.prevTurn();
  Encounter a = e, b = e;
  a.rollAll(7);
  b.rollAll(7);
  CHECK(a.toJson() == b.toJson());  // misma semilla, misma tirada
  Encounter none;
  none.nextTurn();                  // sin combatientes: no hace nada
  none.prevTurn();
  none.sortByInitiative();
  CHECK(none.round == 1);
}

TEST_CASE("store: archivos propios no generan eventos y la baja externa se detecta") {
  TempDir dir;
  std::string err;
  StoreOptions o;
  o.autoBackup = false;
  o.pollInterval = std::chrono::milliseconds(40);
  auto p = Project::create(dir.path, "T", err);
  p.reset();
  p = Project::open(dir.path, err, o);
  REQUIRE(p);
  const std::string id = p->createEntity("note", "Efimera");
  p->flush(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  p->update();
  REQUIRE(p->index().find(id));
  CHECK(p->conflicts().empty());                                  // nuestra propia escritura no es un cambio externo
  CHECK_FALSE(fs::exists(dir.path / "notes" / "efimera.md.tmp"));  // la escritura atómica no deja temporales

  fs::remove(dir.path / "notes" / "efimera.md");
  for (int i = 0; i < 40 && p->index().find(id); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    p->update();
  }
  CHECK(p->index().find(id) == nullptr);
}

TEST_CASE("proyecto: 'conservar la mía' sobrescribe lo externo") {
  TempDir dir;
  std::string err;
  StoreOptions o;
  o.autoBackup = false;
  o.pollInterval = std::chrono::milliseconds(40);
  auto p = Project::create(dir.path, "T", err);
  p.reset();
  p = Project::open(dir.path, err, o);
  const std::string id = p->createEntity("note", "Disputa");
  p->flush(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  p->update();

  Entity e = *p->index().find(id);
  e.summary = "mi versión";
  p->editEntity(e);
  {
    std::ofstream out(dir.path / "notes" / "disputa.md", std::ios::binary | std::ios::app);
    out << "\nLínea externa.\n";
  }
  for (int i = 0; i < 20 && p->conflicts().empty(); ++i) {
    p->update();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  REQUIRE(!p->conflicts().empty());
  p->resolveConflictKeepMine(id);
  p->flush(true);
  CHECK(p->conflicts().empty());
  const auto txt = Store::readText(dir.path / "notes" / "disputa.md");
  REQUIRE(txt);
  CHECK(txt->find("mi versión") != std::string::npos);
  CHECK(txt->find("Línea externa") == std::string::npos);
}

TEST_CASE("exportación: filtro por tipo y sin restos de wikilinks") {
  TempDir dir;
  std::string err;
  auto p = Project::create(dir.path, "Libro", err);
  REQUIRE(p);
  const std::string a = p->createEntity("npc", "Ana");
  p->createEntity("location", "Bosque");
  Entity ea = *p->index().find(a);
  ea.body = "# Ana\n\nVive en [[Bosque|el bosque]] y conoce a [[Nadie]].\n";
  p->editEntity(ea);

  BookOptions opt;
  opt.types = {"npc"};
  const std::string only = buildBookMarkdown(*p, opt);
  CHECK(only.find("### Ana") != std::string::npos);
  CHECK(only.find("### Bosque") == std::string::npos);
  CHECK(only.find("[[") == std::string::npos);
  CHECK(only.find("el bosque") != std::string::npos);
  CHECK(buildBookMarkdown(*p).find("### Bosque") != std::string::npos);
}

TEST_CASE("importAsset: nombres únicos y reutiliza archivos que ya están en assets/") {
  TempDir dir;
  std::string err;
  auto p = Project::create(dir.path, "A", err);
  REQUIRE(p);
  const fs::path src = dir.path / "imagen original.png";
  {
    std::ofstream(src, std::ios::binary) << "fake";
  }
  const std::string r1 = p->importAsset(src, err);
  const std::string r2 = p->importAsset(src, err);
  CHECK(r1 == "assets/imagen-original.png");
  CHECK(r2 == "assets/imagen-original-2.png");
  CHECK(p->importAsset(dir.path / "assets" / "imagen-original.png", err) == r1);  // ya está dentro: no se duplica
  CHECK(p->importAsset(dir.path / "no-existe.png", err).empty());
  CHECK_FALSE(err.empty());
}
