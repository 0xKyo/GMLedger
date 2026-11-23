#include <doctest/doctest.h>

#include <set>

#include "core/NpcGen.h"

using namespace dw;

TEST_CASE("npcgen: genera rasgos completos y es determinista con la misma semilla") {
  NpcRng a(42), b(42);
  const NpcTraits x = generateNpc(a), y = generateNpc(b);
  CHECK(x.name == y.name);
  CHECK(x.appearance == y.appearance);
  CHECK(x.speech == y.speech);
  for (const std::string* s : {&x.name, &x.sex, &x.race, &x.role, &x.alignment, &x.appearance, &x.speech, &x.personality, &x.motivation, &x.flaw, &x.secret, &x.hook})
    CHECK_FALSE(s->empty());
  CHECK(x.age >= 14);
  CHECK(x.appearance.find("Tiene ") == 0);
  CHECK(x.speech.find("Muletilla") != std::string::npos);
}

TEST_CASE("npcgen: las opciones fijan raza, sexo, edad, reino y alineamiento") {
  NpcRng r(7);
  NpcGenOptions o;
  o.race = "enano";
  o.sex = "mujer";
  o.ageBand = "anciano";
  o.alignment = "malo";
  for (int i = 0; i < 50; ++i) {
    const NpcTraits t = generateNpc(r, o);
    CHECK(t.race == "enano");
    CHECK(t.sex == "mujer");
    CHECK(t.ageBand == "anciano");
    CHECK(t.alignment == "malo");
    CHECK(t.age >= 70 * 2);  // los enanos viven más que los humanos
  }
}

TEST_CASE("npcgen: variedad, y volver a sortear una parte conserva el resto") {
  NpcRng r(1234);
  std::set<std::string> names, looks;
  NpcTraits last;
  for (int i = 0; i < 200; ++i) {
    last = generateNpc(r);
    names.insert(last.name);
    looks.insert(last.appearance);
    CHECK_FALSE(last.name.empty());
    CHECK(last.name.find("  ") == std::string::npos);
  }
  CHECK(names.size() > 150);
  CHECK(looks.size() > 190);
  NpcTraits t = last;
  rerollNpcPart(t, NpcPart::Secret, r);
  CHECK(t.name == last.name);
  CHECK(t.appearance == last.appearance);
  CHECK(t.hook == last.hook);
}

TEST_CASE("npcgen: textos de la ficha y prompt de imagen") {
  NpcRng r(99);
  NpcGenOptions o;
  o.realm = "Forja";
  const NpcTraits t = generateNpc(r, o);
  const std::string body = npcBody(t);
  CHECK(body.find("# " + t.name) == 0);
  for (const char* k : {"**Aspecto:**", "**Cómo habla:**", "**Secreto:**", "**Gancho:**"}) CHECK(body.find(k) != std::string::npos);
  CHECK(npcSummary(t).find(':') != std::string::npos);
  const std::string prompt = npcImagePrompt(t);
  CHECK(prompt.find("full-body portrait") == 0);
  CHECK(prompt.find("Dragonbane") != std::string::npos);
}
