#include <doctest/doctest.h>

#include <cctype>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>

#include "TestUtil.h"
#include "core/Project.h"
#include "map/MapDoc.h"
#include "party/Encounter.h"
#include "tools/Exporter.h"
#include "tools/Markdown.h"

using namespace dw;
namespace fs = std::filesystem;

namespace {
std::unique_ptr<Project> makeProject(const fs::path& root) {
  std::string err;
  auto p = Project::create(root, "Prueba", err);
  REQUIRE_MESSAGE(p != nullptr, err);
  return p;
}
}  // namespace

TEST_CASE("markdown: secciones y tablas") {
  const char* src =
      "# Titulo\n\ntexto\n\n## A\n\n| Col1 | Col2 |\n|---|---|\n| **x** | y |\n| z | w |\n\n```\n## no es encabezado\n```\n\n### B\nfin\n";
  auto secs = md::splitSections(src);
  REQUIRE(secs.size() == 4);
  CHECK(secs[1].title == "Titulo");
  CHECK(secs[2].title == "A");
  CHECK(secs[3].title == "B");
  auto tables = md::extractTables(secs[2].lines);
  REQUIRE(tables.size() == 1);
  CHECK(tables[0].rows.size() == 2);
  CHECK(tables[0].rows[0][0] == "**x**");
  CHECK(md::flattenFileLinks("ver [Idioma.md](Idioma.md) y [la guía](Guia.md) y [web](http://x.y)") ==
        "ver Idioma y la guía y [web](http://x.y)");
}

TEST_CASE("mapa: JSON roundtrip y niebla") {
  MapDoc d;
  d.image = "assets/mapa.png";
  d.imageW = 4000;
  d.imageH = 3000;
  d.grid.type = "square";
  d.grid.size = 50;
  d.pins.push_back({"p1", 10, 20, "city", "Capital", "ent-1", "#ffffff", true});
  d.tokens.push_back({"t1", 5, 6, "Orco", "#ff0000", 2.0f, "orco-1", false});
  d.strokes.push_back({"#00ff00", 4.0f, {{0, 0}, {10, 10}, {20, 5}}, false});
  d.fog.enabled = true;
  FogOp op;
  op.shape = FogOp::Shape::Circle;
  op.x = 1000;
  op.y = 1000;
  op.r = 300;
  d.fog.ops.push_back(op);

  const MapDoc back = MapDoc::fromJson(Json::parse(d.toJson().dump()));
  CHECK(back == d);

  FogMask mask;
  mask.rebuild(d.fog, d.imageW, d.imageH);
  CHECK(mask.revealedAt(1000, 1000));
  CHECK_FALSE(mask.revealedAt(3500, 2500));
  FogOp hide = op;
  hide.reveal = false;
  mask.apply(hide);
  CHECK_FALSE(mask.revealedAt(1000, 1000));
}

TEST_CASE("encuentro: iniciativa y turnos") {
  Encounter e;
  e.combatants = {{"c1", "", "A", 10, 10, 10, 12, 0, {}, true},
                  {"c2", "", "B", 18, 8, 8, 14, 0, {}, false},
                  {"c3", "", "C", 14, 5, 5, 10, 0, {}, false}};
  e.sortByInitiative();
  e.active = 0;
  CHECK(e.combatants[0].name == "B");
  CHECK(e.combatants[2].name == "A");
  e.nextTurn();
  e.nextTurn();
  CHECK(e.round == 1);
  e.nextTurn();
  CHECK(e.round == 2);
  CHECK(e.active == 0);
  e.prevTurn();
  CHECK(e.round == 1);
  CHECK(e.newCombatantId() == "c4");
  const Encounter back = Encounter::fromJson(Json::parse(e.toJson().dump()));
  CHECK(back.combatants == e.combatants);
  CHECK(back.round == e.round);
  e.rollAll(42);
  CHECK(e.active == 0);
}

TEST_CASE("proyecto: mapas (crear, editar con undo, persistir)") {
  TempDir dir;
  std::string id;
  {
    auto p = makeProject(dir.path);
    id = p->createMap("Tierra Baja", "assets/tierra.png", 2000, 1000);
    const MapDoc* d = p->mapDoc(id);
    REQUIRE(d);
    MapDoc edit = *d;
    edit.pins.push_back({"p1", 1, 2, "pin", "Aquí", "", "#e0b84a", false});
    p->editMap(id, edit, "Agregar pin");
    CHECK(p->mapDoc(id)->pins.size() == 1);
    p->undo();
    CHECK(p->mapDoc(id)->pins.empty());
    p->redo();
    p->flush(true);
  }
  CHECK(fs::exists(dir.path / "maps" / "tierra-baja.map.json"));
  auto p2 = makeProject(dir.path);
  const MapDoc* d = p2->mapDoc(id);
  REQUIRE(d);
  CHECK(d->pins.size() == 1);
  CHECK(d->imageW == 2000);
}

TEST_CASE("proyecto: encuentros se guardan como JSON") {
  TempDir dir;
  auto p = makeProject(dir.path);
  Encounter e;
  e.name = "Emboscada en el puente";
  e.combatants.push_back({"c1", "", "Orco", 12, 15, 15, 13, 1, {"asustado"}, false});
  p->saveEncounter(e);
  p->flush(true);
  const auto names = p->encounterNames();
  REQUIRE(names.size() == 1);
  CHECK(names[0] == "emboscada-en-el-puente");
  auto back = p->loadEncounter(names[0]);
  REQUIRE(back);
  CHECK(back->combatants[0].conditions[0] == "asustado");
}

TEST_CASE("autolink y exportación") {
  TempDir dir;
  auto p = makeProject(dir.path);
  Entity a;
  a.id = "durgak-1";
  a.type = "npc";
  a.name = "Durgak";
  a.summary = "Herrero";
  a.body = "# Durgak\n\nTrabaja en [[Karak-Zul]]. Odia a Mahirum.\n";
  Entity b;
  b.id = "karak-1";
  b.type = "location";
  b.name = "Karak-Zul";
  b.body = "# Karak-Zul\n\nCiudad donde vive [[Durgak]].\n\n## Historia\n\nAntigua.\n";
  std::vector<Entity> v{a, b};
  p->bulkAdd(v, false);

  const std::string book = buildBookMarkdown(*p);
  CHECK(book.find("## NPC") != std::string::npos);
  CHECK(book.find("### Durgak") != std::string::npos);
  CHECK(book.find("Trabaja en Karak-Zul.") != std::string::npos);  // [[ ]] aplanado
  CHECK(book.find("[[") == std::string::npos);
  CHECK(book.find("#### Historia") != std::string::npos);          // encabezados bajados 2 niveles
}

TEST_CASE("mundo real: data/world abre sin avisos y las aventuras son consistentes (si está disponible)") {
  const fs::path world = fs::path(CM_WORLD_DIR) / "world";
  if (!fs::exists(world / "campaign.yaml")) {
    MESSAGE("data/world no encontrado; se omite");
    return;
  }
  TempDir dir;
  fs::copy(world, dir.path, fs::copy_options::recursive);  // abrir crea .backups: se trabaja sobre una copia
  std::string err;
  auto p = Project::open(dir.path, err);
  REQUIRE_MESSAGE(p != nullptr, err);
  for (const auto& w : p->warnings()) MESSAGE("aviso: " << w);
  CHECK(p->warnings().empty());
  CHECK(p->index().size() > 400);
  CHECK(p->index().idsByType("session").empty());  // las sesiones viven dentro de cada aventura

  // cada aventura se divide en escenas «### <orden>.<n>. Título» numeradas de corrido (1..K)
  int totalScenes = 0;
  for (const auto& id : p->index().idsByType("adventure")) {
    const Entity* a = p->index().find(id);
    REQUIRE(a != nullptr);
    const int order = a->fields.value("order", 0);
    if (order == 0) continue;  // el «Adventure Overview» es la guía de la campaña (orden 0), no una aventura con escenas
    const std::string prefix = "\n### " + std::to_string(order) + ".";
    int expected = 1;
    std::size_t pos = 0;
    while ((pos = a->body.find(prefix, pos)) != std::string::npos) {
      pos += prefix.size();
      const int scene = std::atoi(a->body.c_str() + pos);
      CHECK_MESSAGE(scene == expected, a->name << ": escena " << order << "." << scene << " fuera de orden (se esperaba " << expected << ")");
      expected = scene + 1;
    }
    CHECK_MESSAGE(expected > 6, a->name << " tiene muy pocas escenas");
    totalScenes += expected - 1;
  }
  CHECK(totalScenes >= 200);

  // los monstruos usan la escala agnóstica de sistema: todos tienen rol y nivel de poder
  for (const auto& id : p->index().idsByType("monster")) {
    const Entity* m = p->index().find(id);
    REQUIRE(m != nullptr);
    CHECK_MESSAGE(m->fields.contains("role"), m->name << " sin rol");
    CHECK_MESSAGE(m->fields.contains("power"), m->name << " sin nivel de poder");
  }

  // las dependencias entre aventuras resuelven y no forman ciclos
  std::map<std::string, std::vector<std::string>> requires_;
  std::set<int> orders;
  for (const auto& id : p->index().idsByType("adventure")) {
    const Entity* a = p->index().find(id);
    REQUIRE(a != nullptr);
    orders.insert(a->fields.value("order", 0));
    for (const auto& l : a->links) {
      if (l.kind != "requires") continue;
      const auto r = p->index().resolve(l.target);
      REQUIRE_MESSAGE(r.kind == Resolution::Kind::Unique, (a->name + " -> " + l.target).c_str());
      requires_[id].push_back(r.id);
    }
  }
  CHECK(p->index().idsByType("adventure").size() == 16);  // 15 aventuras + el Adventure Overview (orden 0)
  CHECK(orders.size() == 16);
  int prevOrder = -1;  // la lista de aventuras sale ordenada por «order»
  for (const auto& id : p->index().idsByType("adventure")) {
    const int o = p->index().find(id)->fields.value("order", 0);
    CHECK_MESSAGE(o > prevOrder, "aventura fuera de orden: " << id);
    prevOrder = o;
  }
  std::map<std::string, int> state;  // 1 = en curso, 2 = listo
  std::function<bool(const std::string&)> acyclic = [&](const std::string& id) {
    if (state[id] == 2) return true;
    if (state[id] == 1) return false;
    state[id] = 1;
    for (const auto& d : requires_[id])
      if (!acyclic(d)) return false;
    state[id] = 2;
    return true;
  };
  for (const auto& id : p->index().idsByType("adventure")) CHECK(acyclic(id));
}

TEST_CASE("rendimiento: abrir una campaña de 3000 entidades") {
  TempDir dir;
  {
    auto p = makeProject(dir.path);
    std::vector<Entity> many;
    for (int i = 0; i < 3000; ++i) {
      Entity e;
      e.type = i % 3 == 0 ? "npc" : i % 3 == 1 ? "location" : "note";
      e.name = "Entidad " + std::to_string(i);
      e.id = text::slugify(e.name) + "-" + std::to_string(i);
      e.summary = "Resumen de la entidad " + std::to_string(i);
      e.body = "# " + e.name + "\n\nTexto largo con [[Entidad " + std::to_string((i + 1) % 3000) + "]] y más. " +
               std::string(600, 'x') + "\n";
      many.push_back(std::move(e));
    }
    p->bulkAdd(std::move(many), false);
    p->flush(true);
  }
  const auto t0 = std::chrono::steady_clock::now();
  auto p = makeProject(dir.path);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  MESSAGE("apertura de 3000 entidades: " << ms << " ms");
  CHECK(p->index().size() == 3000);
  CHECK(p->index().backlinks(p->index().resolve("Entidad 5").id).size() == 1);
#ifdef NDEBUG
  CHECK(ms < 3000);
#else
  CHECK(ms < 15000);  // Debug sin optimizar: solo detecta regresiones grandes
#endif
}
