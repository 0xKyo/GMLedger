#include <doctest/doctest.h>

#include <chrono>
#include <fstream>
#include <thread>

#include "TestUtil.h"
#include "core/Project.h"
#include "index/Index.h"
#include "store/EntityFile.h"

using namespace dw;
namespace fs = std::filesystem;

namespace {

StoreOptions quietOptions() {
  StoreOptions o;
  o.autoBackup = false;
  o.pollInterval = std::chrono::milliseconds(50);
  return o;
}

std::unique_ptr<Project> makeProject(const fs::path& root) {
  std::string err;
  auto p = Project::create(root, "Prueba", err);
  REQUIRE_MESSAGE(p != nullptr, err);
  return p;
}

}  // namespace

TEST_CASE("menciones: parseo, bloques de código y reescritura") {
  const std::string body =
      "Hola [[Durgak]] y [[Karak-Zul|la ciudad]] y [[Mahirum#Historia]].\n"
      "`[[ignorado]]`\n"
      "```\n[[tampoco]]\n```\n"
      "Fin [[Durgak]].\n";
  auto m = parseMentions(body);
  REQUIRE(m.size() == 4);
  CHECK(m[0].target == "Durgak");
  CHECK(m[1].target == "Karak-Zul");
  CHECK(m[1].alias == "la ciudad");
  CHECK(m[2].target == "Mahirum");

  const std::string out = rewriteMentions(body, [](const std::string& t) -> std::optional<std::string> {
    if (t == "Karak-Zul") return "Karak Zul";
    return std::nullopt;
  });
  CHECK(out.find("[[Karak Zul|la ciudad]]") != std::string::npos);
  CHECK(out.find("[[Mahirum#Historia]]") != std::string::npos);
  CHECK(out.find("[[ignorado]]") != std::string::npos);
}

TEST_CASE("índice: resolución, backlinks y búsqueda") {
  Index idx;
  Entity a;
  a.id = "durgak-1";
  a.type = "npc";
  a.name = "Durgak";
  a.aliases = {"El Herrero"};
  a.path = "npcs/durgak.md";
  a.body = "Vive en [[Karak-Zul]] y odia a [[Mahirum]].";
  a.links = {{"enemy", "Mahirum"}};
  Entity b;
  b.id = "karak-1";
  b.type = "location";
  b.name = "Karak-Zul";
  b.path = "locations/karak-zul.md";
  b.body = "Ciudad enana.";
  Entity c;
  c.id = "mahirum-1";
  c.type = "npc";
  c.name = "Mahirum";
  c.summary = "Soberano de las Sombras";
  c.path = "npcs/mahirum.md";
  idx.upsert(a);
  idx.upsert(b);
  idx.upsert(c);

  CHECK(idx.resolve("durgak").id == "durgak-1");
  CHECK(idx.resolve("el herrero").id == "durgak-1");  // alias
  CHECK(idx.resolve("durgak-1").id == "durgak-1");    // por id
  CHECK(idx.resolve("nadie").kind == Resolution::Kind::None);

  const auto& back = idx.backlinks("karak-1");
  REQUIRE(back.size() == 1);
  CHECK(back[0].from == "durgak-1");
  CHECK(idx.backlinks("mahirum-1").size() == 2);  // mención + enemy

  auto hits = idx.search("sombras");
  REQUIRE(hits.size() == 1);
  CHECK(hits[0].id == "mahirum-1");
  CHECK(idx.search("dur").front().id == "durgak-1");  // prefijo
  CHECK(idx.search("ciudad enana").front().id == "karak-1");
  CHECK(idx.search("zzz").empty());

  // ambigüedad
  Entity d = c;
  d.id = "mahirum-2";
  d.path = "npcs/mahirum-2.md";
  idx.upsert(d);
  CHECK(idx.resolve("Mahirum").kind == Resolution::Kind::Ambiguous);
  CHECK(idx.resolve("mahirum-2").id == "mahirum-2");
}

TEST_CASE("proyecto: crear, editar, deshacer/rehacer, guardar y reabrir") {
  TempDir dir;
  std::string id;
  {
    auto p = makeProject(dir.path);
    id = p->createEntity("npc", "Durgak");
    REQUIRE(p->index().find(id));
    CHECK(p->index().find(id)->path == "npcs/durgak.md");

    Entity e = *p->index().find(id);
    e.summary = "Herrero";
    p->editEntity(e, "summary");
    e.summary = "Herrero enano";
    p->editEntity(e, "summary");  // se fusiona con la anterior
    CHECK(p->index().find(id)->summary == "Herrero enano");

    p->undo();
    CHECK(p->index().find(id)->summary.empty());  // un solo undo revierte las dos
    p->redo();
    CHECK(p->index().find(id)->summary == "Herrero enano");
    p->flush(true);
  }
  CHECK(fs::exists(dir.path / "npcs" / "durgak.md"));

  auto p2 = makeProject(dir.path);
  REQUIRE(p2->index().find(id));
  CHECK(p2->index().find(id)->summary == "Herrero enano");
  CHECK(p2->warnings().empty());
}

TEST_CASE("proyecto: renombrar reescribe menciones y mueve el archivo") {
  TempDir dir;
  auto p = makeProject(dir.path);
  const std::string a = p->createEntity("npc", "Durgak");
  const std::string b = p->createEntity("location", "Karak-Zul");
  Entity ea = *p->index().find(a);
  ea.body = "Huyó de [[Karak-Zul]] (ver [[karak-zul|la ciudad]]).\n";
  ea.links = {{"located_in", "Karak-Zul"}};
  p->editEntity(ea);
  p->flush(true);
  CHECK(fs::exists(dir.path / "locations" / "karak-zul.md"));

  REQUIRE(p->renameEntity(b, "Karak Zul"));
  const std::string newPath = p->index().find(b)->path;
  const bool pathOk = newPath == "locations/karak-zul-2.md" || newPath == "locations/karak-zul.md";
  CHECK(pathOk);
  CHECK(p->index().find(a)->body.find("[[Karak Zul]]") != std::string::npos);
  CHECK(p->index().find(a)->body.find("[[Karak Zul|la ciudad]]") != std::string::npos);
  CHECK(p->index().find(a)->links[0].target == "Karak Zul");
  CHECK(p->index().backlinks(b).size() >= 1);

  p->undo();  // un solo undo revierte todo
  CHECK(p->index().find(b)->name == "Karak-Zul");
  CHECK(p->index().find(a)->body.find("[[Karak-Zul]]") != std::string::npos);
}

TEST_CASE("proyecto: eliminar mueve a la papelera y se puede deshacer") {
  TempDir dir;
  auto p = makeProject(dir.path);
  const std::string id = p->createEntity("note", "Borrar");
  p->flush(true);
  REQUIRE(fs::exists(dir.path / "notes" / "borrar.md"));
  p->deleteEntity(id);
  p->flush(true);
  CHECK_FALSE(fs::exists(dir.path / "notes" / "borrar.md"));
  CHECK(fs::exists(dir.path / ".trash"));
  p->undo();
  p->flush(true);
  CHECK(p->index().find(id) != nullptr);
  CHECK(fs::exists(dir.path / "notes" / "borrar.md"));
}

TEST_CASE("proyecto: ediciones externas se detectan; conflictos no pisan lo local") {
  TempDir dir;
  std::string err;
  auto p = Project::create(dir.path, "Prueba", err);
  REQUIRE(p);
  // reabrir con polling rápido
  p.reset();
  p = Project::open(dir.path, err, quietOptions());
  REQUIRE(p);
  const std::string id = p->createEntity("npc", "Externo");
  p->flush(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  p->update();

  // edición externa
  const fs::path file = dir.path / "npcs" / "externo.md";
  auto text = Store::readText(file);
  REQUIRE(text);
  std::string changed = *text;
  changed.replace(changed.find("name: Externo"), 13, "name: Externo");
  changed += "\nLínea agregada afuera.\n";
  {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << changed;
  }
  bool seen = false;
  for (int i = 0; i < 40 && !seen; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    p->update();
    seen = p->index().find(id)->body.find("Línea agregada afuera") != std::string::npos;
  }
  CHECK(seen);

  // conflicto: cambio local pendiente + cambio externo
  Entity e = *p->index().find(id);
  e.summary = "local";
  p->editEntity(e);
  {
    std::ofstream out(file, std::ios::binary | std::ios::app);
    out << "\nOtra línea externa.\n";
  }
  bool conflict = false;
  for (int i = 0; i < 20 && !conflict; ++i) {
    p->update();  // debe detectar antes de que el guardado diferido (500 ms) pise el archivo
    conflict = !p->conflicts().empty();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  CHECK(conflict);
  CHECK(p->index().find(id)->summary == "local");
  p->resolveConflictReload(id);
  CHECK(p->index().find(id)->summary.empty());
  CHECK(p->index().find(id)->body.find("Otra línea externa") != std::string::npos);
}

TEST_CASE("proyecto: backup rotativo copia los archivos") {
  TempDir dir;
  std::string err;
  StoreOptions o;
  o.autoBackup = true;
  auto p = Project::create(dir.path, "Prueba", err);
  p.reset();
  p = Project::open(dir.path, err, o);
  p->createEntity("npc", "Respaldado");
  p->flush(true);
  p->store().requestBackup();
  p->store().flush();
  REQUIRE(fs::exists(dir.path / ".backups"));
  int dirs = 0;
  for (auto& d : fs::directory_iterator(dir.path / ".backups")) {
    (void)d;
    ++dirs;
  }
  CHECK(dirs >= 1);
}

TEST_CASE("índice: backlinks incrementales siguen coherentes tras editar, renombrar y borrar") {
  Index idx;
  auto make = [](const char* id, const char* name, const char* body) {
    Entity e;
    e.id = id;
    e.type = "npc";
    e.name = name;
    e.path = std::string("npcs/") + id + ".md";
    e.body = body;
    return e;
  };
  idx.upsert(make("a-1", "Ana", "Conoce a [[Beto]]."));
  idx.upsert(make("b-1", "Beto", ""));
  idx.upsert(make("c-1", "Carla", "Sin enlaces."));
  CHECK(idx.backlinks("b-1").size() == 1);
  const auto rev0 = idx.revision();

  // editar solo el cuerpo => actualización incremental
  Entity c = *idx.find("c-1");
  c.body = "Ahora menciona a [[Beto]] y a [[Ana]].";
  idx.upsert(c);
  CHECK(idx.revision() > rev0);
  CHECK(idx.backlinks("b-1").size() == 2);
  CHECK(idx.backlinks("a-1").size() == 1);

  // quitar la mención
  c.body = "Nada.";
  idx.upsert(c);
  CHECK(idx.backlinks("b-1").size() == 1);
  CHECK(idx.backlinks("a-1").empty());

  // renombrar al destino rompe el enlace de Ana (por nombre)
  Entity b = *idx.find("b-1");
  b.name = "Roberto";
  idx.upsert(b);
  CHECK(idx.backlinks("b-1").empty());
  b.name = "Beto";
  idx.upsert(b);
  CHECK(idx.backlinks("b-1").size() == 1);

  // borrar el origen limpia sus backlinks
  idx.remove("a-1");
  CHECK(idx.backlinks("b-1").empty());
}
