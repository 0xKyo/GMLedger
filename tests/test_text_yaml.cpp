#include <doctest/doctest.h>

#include "store/EntityFile.h"
#include "store/Yaml.h"
#include "util/Text.h"

using namespace dw;

TEST_CASE("foldAscii quita acentos y pasa a minúsculas") {
  CHECK(text::foldAscii("Gulrûnekh") == "gulrunekh");
  CHECK(text::foldAscii("Ñandú ÁÉÍÓÚ") == "nandu aeiou");
  CHECK(text::foldAscii("Straße") == "strasse");
  CHECK(text::foldAscii("Łódź") == "lodz");
}

TEST_CASE("slugify") {
  CHECK(text::slugify("Karak-Zul, la Ciudad") == "karak-zul-la-ciudad");
  CHECK(text::slugify("   ") == "sin-nombre");
  CHECK(text::slugify("Día 1") == "dia-1");
}

TEST_CASE("yaml: escalares, listas y mapas") {
  const char* src =
      "id: durgak-4f2a\n"
      "name: \"Durgak: el Herrero\"\n"
      "age: 42\n"
      "ratio: 1.5\n"
      "alive: true\n"
      "nothing:\n"
      "tags: [enano, herrero, \"con, coma\"]\n"
      "links:\n"
      "  member_of: [Gremio]\n"
      "  enemy:\n"
      "    - Mahirum\n"
      "    - 'Sshavreth'\n"
      "# comentario\n"
      "items:\n"
      "  - name: Martillo\n"
      "    qty: 1\n"
      "  - name: Yunque\n"
      "    qty: 2\n";
  auto r = yaml::parse(src);
  REQUIRE(r.ok());
  CHECK(r.value["name"] == "Durgak: el Herrero");
  CHECK(r.value["age"] == 42);
  CHECK(r.value["ratio"] == 1.5);
  CHECK(r.value["alive"] == true);
  CHECK(r.value["nothing"].is_null());
  CHECK(r.value["tags"].size() == 3);
  CHECK(r.value["tags"][2] == "con, coma");
  CHECK(r.value["links"]["enemy"][1] == "Sshavreth");
  CHECK(r.value["items"][1]["qty"] == 2);
}

TEST_CASE("yaml: errores con número de línea") {
  auto r = yaml::parse("a: 1\n  b: 2\n");
  CHECK_FALSE(r.ok());
  CHECK(r.error.find("línea") != std::string::npos);
  CHECK_FALSE(yaml::parse("a: 1\na: 2\n").ok());
  CHECK_FALSE(yaml::parse("a: [1, 2\n").ok());
  CHECK_FALSE(yaml::parse("a: |\n  texto\n").ok());
}

TEST_CASE("yaml: dump es determinista y hace roundtrip") {
  Json j = Json::object();
  j["name"] = "Durgak: el Herrero";
  j["year"] = "1984";          // string que parece número -> debe ir entre comillas
  j["flag"] = "true";
  j["empty"] = "";
  j["tags"] = Json::array({"a", "b, c", "ñandú"});
  j["nested"] = Json::object({{"k", 3}, {"list", Json::array({Json::object({{"x", 1}, {"y", 2}})})}});
  j["emptyList"] = Json::array();

  const std::string text1 = yaml::dump(j);
  auto back = yaml::parse(text1);
  REQUIRE(back.ok());
  CHECK(back.value == j);
  CHECK(yaml::dump(back.value) == text1);
  CHECK(text1.find("year: \"1984\"") != std::string::npos);
}

TEST_CASE("entidad: parse -> serialize -> parse") {
  const std::string file =
      "---\n"
      "id: durgak-4f2a\n"
      "type: npc\n"
      "name: Durgak\n"
      "summary: Herrero enano\n"
      "tags: [enano, herrero]\n"
      "links:\n"
      "  member_of: [Gremio de Herreros]\n"
      "  located_in: [Karak-Zul]\n"
      "fields:\n"
      "  race: Enano\n"
      "custom_key: algo que la app no conoce\n"
      "---\n"
      "\n"
      "# Durgak\n"
      "\n"
      "Huyó de [[Karak-Zul]].\n";
  auto out = parseEntityFile(file, "npcs/durgak.md");
  REQUIRE(out.entity.has_value());
  const Entity& e = *out.entity;
  CHECK(e.id == "durgak-4f2a");
  CHECK(e.type == "npc");
  CHECK(e.links.size() == 2);
  CHECK(e.fields["race"] == "Enano");
  CHECK(e.extra["custom_key"] == "algo que la app no conoce");  // clave desconocida preservada
  CHECK(e.body == "# Durgak\n\nHuyó de [[Karak-Zul]].\n");

  const std::string again = serializeEntity(e);
  CHECK(again == file);  // el formato es estable
}

TEST_CASE("entidad: sin frontmatter se ignora; sin id se asigna uno") {
  CHECK_FALSE(parseEntityFile("# solo markdown\n", "README.md").entity.has_value());
  auto out = parseEntityFile("---\nname: Hecho a mano\n---\nTexto\n", "notes/hecho-a-mano.md");
  REQUIRE(out.entity.has_value());
  CHECK(out.assignedId);
  CHECK(out.entity->id.rfind("hecho-a-mano-", 0) == 0);
  CHECK(out.entity->type == "note");
}

TEST_CASE("entidad: frontmatter roto devuelve error") {
  auto out = parseEntityFile("---\nname: [sin cerrar\n---\n", "x.md");
  CHECK_FALSE(out.entity.has_value());
  CHECK_FALSE(out.error.empty());
  CHECK_FALSE(parseEntityFile("---\nname: a\n", "x.md").error.empty());
}
