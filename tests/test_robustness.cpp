// Tests de propiedades con datos aleatorios (semilla fija: reproducibles en cualquier plataforma).
// Si uno falla, el mensaje incluye la semilla/iteración para reproducirlo.
#include <doctest/doctest.h>

#include <algorithm>
#include <random>
#include <string>
#include <vector>

#include "core/Entity.h"
#include "doc/Document.h"
#include "index/Index.h"
#include "store/EntityFile.h"
#include "store/Yaml.h"
#include "util/Text.h"

using namespace dw;

namespace {

template <class T, std::size_t N>
const T& pick(std::mt19937& rng, const T (&arr)[N]) {
  return arr[rng() % N];
}

std::string randomMarkdown(std::mt19937& rng) {
  static const char* frags[] = {"",
                                "",
                                "  ",
                                "\t",
                                "# Título",
                                "## Sub",
                                "###### seis",
                                "####### siete",
                                "#sinespacio",
                                "- a",
                                "* b",
                                "+ c",
                                "  - sub",
                                "1. uno",
                                "2) dos",
                                "10. diez",
                                "> cita",
                                ">sin espacio",
                                "```",
                                "```js",
                                "~~~",
                                "| a | b |",
                                "|---|---|",
                                "|x|",
                                "---",
                                "***",
                                "___",
                                "![alt](assets/x.png)",
                                "texto **negrita** *cursiva*",
                                "[[Link]] y [[A|b]]",
                                "línea con ñ á é ü",
                                "x  ",
                                "    indentado",
                                "- [ ] tarea",
                                "---no-es-regla"};
  const int n = static_cast<int>(rng() % 26);
  std::string out;
  for (int i = 0; i < n; ++i) {
    out += pick(rng, frags);
    if (i + 1 < n || rng() % 2) out += (rng() % 8 == 0) ? "\r\n" : "\n";
  }
  return out;
}

dw::Json randomJson(std::mt19937& rng, int depth) {
  static const char* strs[] = {"hola", "Dûrgak", "a b", "x: y", "- guion", "#no-comentario", "1984", "true", "null", "~", "1.5",
                               "1e3", "", " espacio", "fin ", "ñandú", "com,a", "[x]", "{y}", "\"comillas\"", "it's", "línea\ncorte",
                               "tab\tchar", "http://x.y/z", "a #b", "'", "&ancla", "*alias", "!tag", "| barra", "> mayor", "%pct", "@arroba"};
  const int kind = static_cast<int>(rng() % (depth > 0 ? 8 : 5));
  switch (kind) {
    case 0: return pick(rng, strs);
    case 1: return static_cast<int>(rng() % 2000) - 1000;
    case 2: return (rng() % 2) ? 1.5 : -0.25;
    case 3: return rng() % 2 == 0;
    case 4: return nullptr;
    case 5:
    case 6: {
      dw::Json a = dw::Json::array();
      const int n = static_cast<int>(rng() % 5);
      for (int i = 0; i < n; ++i) a.push_back(randomJson(rng, depth - 1));
      return a;
    }
    default: {
      dw::Json o = dw::Json::object();
      static const char* keys[] = {"a", "b", "c", "id", "x y", "true", "12", "ñ", "k:v", "k"};
      const int n = static_cast<int>(rng() % 4);
      for (int i = 0; i < n; ++i) o[pick(rng, keys)] = randomJson(rng, depth - 1);
      return o;
    }
  }
}

std::string randomName(std::mt19937& rng) {
  static const char* names[] = {"Durgak", "Dûrgak", "Hermana Calma", "Ilī-Rabum", "Kaptum \"Dientes\"", "Nombre: con dos puntos",
                                "1984", "true", "S12. Sesión", "Ñandú", "Gulrûnekh", "Zil", "  espacios  ", "con #hash", "a,b"};
  return pick(rng, names);
}

}  // namespace

TEST_CASE("propiedad: Document.parse/serialize es idéntico byte a byte (4000 textos aleatorios)") {
  std::mt19937 rng(12345);
  for (int it = 0; it < 4000; ++it) {
    const std::string md = randomMarkdown(rng);
    const doc::Document d = doc::Document::parse(md);
    INFO("iteración " << it);
    REQUIRE(d.serialize() == md);
  }
}

TEST_CASE("propiedad: operaciones aleatorias sobre Document mantienen un texto estable") {
  std::mt19937 rng(777);
  for (int it = 0; it < 400; ++it) {
    doc::Document d = doc::Document::parse(randomMarkdown(rng));
    for (int step = 0; step < 30; ++step) {
      const int n = static_cast<int>(d.blocks.size());
      const int i = n ? static_cast<int>(rng() % static_cast<unsigned>(n)) : -1;
      switch (rng() % 10) {
        case 0: if (n) d.splitAt(i, rng() % (d.blocks[static_cast<std::size_t>(i)].raw.size() + 1)); break;
        case 1: if (n) d.mergeWithPrevious(i); break;
        case 2: d.insertAfter(n ? i : -1, static_cast<doc::BlockType>(rng() % 8)); break;
        case 3: if (n) d.duplicate(i); break;
        case 4: if (n) d.remove(i); break;
        case 5: if (n > 1) d.move(i, static_cast<int>(rng() % static_cast<unsigned>(n))); break;
        case 6: if (n) d.convert(i, static_cast<doc::BlockType>(rng() % 5), 1 + static_cast<int>(rng() % 3), rng() % 2 == 0); break;
        case 7: if (n) d.indent(i, rng() % 2 ? 1 : -1); break;
        case 8:
          if (n) {
            d.blocks[static_cast<std::size_t>(i)].raw = randomMarkdown(rng);
            d.reclassify(i);
          }
          break;
        default: if (n) d.retype(i); break;
      }
      const std::string text = d.serialize();
      INFO("iteración " << it << " paso " << step);
      REQUIRE(doc::Document::parse(text).serialize() == text);
    }
  }
}

TEST_CASE("propiedad: YAML dump -> parse devuelve el mismo dato y el dump es determinista") {
  std::mt19937 rng(2024);
  for (int it = 0; it < 1500; ++it) {
    dw::Json obj = dw::Json::object();
    static const char* keys[] = {"id", "name", "tags", "fields", "nota", "x"};
    const int n = 1 + static_cast<int>(rng() % 5);
    for (int i = 0; i < n; ++i) obj[pick(rng, keys)] = randomJson(rng, 3);
    const std::string text = yaml::dump(obj);
    INFO("iteración " << it << "\n" << text);
    const auto back = yaml::parse(text);
    REQUIRE(back.ok());
    REQUIRE(back.value == obj);
    REQUIRE(yaml::dump(back.value) == text);
  }
}

TEST_CASE("robustez: el parser YAML no revienta con basura aleatoria") {
  std::mt19937 rng(99);
  static const char alphabet[] = "abc: -#[]{},\"'\n \t|>&*!%@`~\\0123é";
  for (int it = 0; it < 4000; ++it) {
    std::string s;
    const int n = static_cast<int>(rng() % 120);
    for (int i = 0; i < n; ++i) s += alphabet[rng() % (sizeof alphabet - 1)];
    const auto r = yaml::parse(s);  // debe devolver ok o un error, nunca fallar
    CHECK((r.ok() || !r.error.empty()));
    const auto e = parseEntityFile("---\n" + s + "\n---\ncuerpo\n", "x.md");
    (void)e;
  }
}

TEST_CASE("propiedad: entidad -> archivo -> entidad conserva todo y es determinista") {
  std::mt19937 rng(31337);
  for (int it = 0; it < 800; ++it) {
    Entity e;
    e.id = "e" + std::to_string(it) + "-" + text::randomHex(4);
    static const char* types[] = {"npc", "location", "faction", "item", "session", "note", "map", "pc", "monster", "lore"};
    e.type = pick(rng, types);
    e.name = randomName(rng);
    if (rng() % 2) e.summary = randomName(rng) + " resumen";
    for (int i = 0, n = static_cast<int>(rng() % 3); i < n; ++i) e.aliases.push_back(randomName(rng));
    for (int i = 0, n = static_cast<int>(rng() % 4); i < n; ++i) e.tags.push_back(randomName(rng));
    static const char* kinds[] = {"ally", "enemy", "member_of", "located_in"};
    std::vector<std::string> usedKinds;
    for (const char* k : kinds)
      if (rng() % 2)
        for (int i = 0, n = 1 + static_cast<int>(rng() % 3); i < n; ++i) e.links.push_back({k, randomName(rng)});
    for (int i = 0, n = static_cast<int>(rng() % 4); i < n; ++i) {
      static const char* fk[] = {"race", "role", "age", "hp", "notes"};
      e.fields[pick(rng, fk)] = randomJson(rng, 1);
    }
    if (rng() % 3 == 0) e.extra["custom"] = randomJson(rng, 2);
    e.body = randomMarkdown(rng);
    if (!e.body.empty() && e.body.back() != '\n') e.body += "\n";
    e.path = "npcs/x.md";

    const std::string text = serializeEntity(e);
    const auto parsed = parseEntityFile(text, "npcs/x.md");
    INFO("iteración " << it << "\n" << text);
    REQUIRE(parsed.error.empty());
    REQUIRE(parsed.entity.has_value());
    const Entity& b = *parsed.entity;
    CHECK(b.id == e.id);
    CHECK(b.type == e.type);
    CHECK(b.name == e.name);
    CHECK(b.summary == e.summary);
    CHECK(b.aliases == e.aliases);
    CHECK(b.tags == e.tags);
    CHECK(b.links == e.links);
    CHECK(b.fields == e.fields);
    CHECK(b.extra == e.extra);
    CHECK(b.body == e.body);
    CHECK(serializeEntity(b) == text);
  }
}

TEST_CASE("propiedad: slugify y foldAscii") {
  std::mt19937 rng(5);
  static const char* pieces[] = {"Dûrgak", "Ñandú", "Łódź", "straße", "Ilī-Rabum", "a b", "  ", "--", "x.y", "Ça va", "日本", "😀", "ABC", "123", "é"};
  for (int it = 0; it < 2000; ++it) {
    std::string s;
    for (int i = 0, n = 1 + static_cast<int>(rng() % 5); i < n; ++i) s += pick(rng, pieces);
    const std::string slug = text::slugify(s);
    INFO("entrada: " << s);
    CHECK(!slug.empty());
    CHECK(slug.front() != '-');
    CHECK(slug.back() != '-');
    CHECK(std::all_of(slug.begin(), slug.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }));
    const std::string f = text::foldAscii(s);
    CHECK(text::foldAscii(f) == f);  // idempotente
  }
}

TEST_CASE("propiedad: los backlinks incrementales coinciden con un recálculo completo") {
  std::mt19937 rng(424242);
  Index idx;
  static const char* names[] = {"Ana", "Beto", "Carla", "Dario", "Eva", "Fede", "Gaby", "Hugo"};
  auto bodyFor = [&] {
    std::string b;
    for (int i = 0, n = static_cast<int>(rng() % 4); i < n; ++i) b += std::string("ver [[") + pick(rng, names) + "]] y ";
    return b;
  };
  std::vector<std::string> ids;
  for (int step = 0; step < 600; ++step) {
    const int action = static_cast<int>(rng() % 10);
    if (action < 4 || ids.size() < 3) {  // alta
      Entity e;
      e.id = "id" + std::to_string(step);
      e.type = "npc";
      e.name = names[rng() % 8];
      e.path = "npcs/" + e.id + ".md";
      e.body = bodyFor();
      if (rng() % 4 == 0) e.links.push_back({"ally", names[rng() % 8]});
      idx.upsert(e);
      ids.push_back(e.id);
    } else if (action < 8) {  // editar cuerpo (incremental) o renombrar
      Entity e = *idx.find(ids[rng() % ids.size()]);
      if (rng() % 3 == 0) e.name = names[rng() % 8];
      else e.body = bodyFor();
      idx.upsert(e);
    } else {  // baja
      const std::size_t k = rng() % ids.size();
      idx.remove(ids[k]);
      ids.erase(ids.begin() + static_cast<std::ptrdiff_t>(k));
    }
    // verificación contra recálculo por fuerza bruta
    if (step % 15 != 0) continue;
    Index fresh;
    for (const auto* e : idx.all()) fresh.upsert(*e);
    for (const auto* e : idx.all()) {
      auto a = idx.backlinks(e->id);
      auto b = fresh.backlinks(e->id);
      INFO("paso " << step << " entidad " << e->id);
      REQUIRE(a.size() == b.size());
      for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a[i].from == b[i].from);
        CHECK(a[i].kind == b[i].kind);
      }
    }
  }
}

TEST_CASE("propiedad: la búsqueda encuentra cada entidad por su nombre") {
  std::mt19937 rng(8);
  Index idx;
  std::vector<std::string> ids;
  for (int i = 0; i < 300; ++i) {
    Entity e;
    e.id = "e" + std::to_string(i);
    e.type = "npc";
    e.name = randomName(rng) + " " + std::to_string(i);
    e.path = "npcs/" + e.id + ".md";
    idx.upsert(e);
    ids.push_back(e.id);
  }
  for (const auto& id : ids) {
    const Entity* e = idx.find(id);
    const auto hits = idx.search(e->name, 1000);
    const bool found = std::any_of(hits.begin(), hits.end(), [&](const SearchHit& h) { return h.id == id; });
    INFO(e->name);
    CHECK(found);
  }
}
