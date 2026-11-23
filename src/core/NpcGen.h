#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace dw {

// Generador aleatorio de PNJ: reparte rasgos (nombre, sexo, raza, edad, oficio, aspecto memorable, forma de hablar, personalidad,
// motivación, defecto, secreto y gancho) a partir de tablas. Es determinista dado un generador (semilla), así que se puede probar.
// Todos los textos salen en español salvo los fragmentos `*En` que alimentan el prompt de imagen.

struct NpcRng {
  std::uint64_t s;
  explicit NpcRng(std::uint64_t seed = 1) : s(seed ? seed : 0x9E3779B97F4A7C15ull) {}
  std::uint64_t next();                  // splitmix64
  int below(int n);                      // [0, n)
  bool chance(int percent);              // true con esa probabilidad (0..100)
};

// Opciones: cadena vacía = al azar.
struct NpcGenOptions {
  std::string race;       // uno de npcRaces()
  std::string sex;        // «mujer» | «hombre»
  std::string ageBand;    // uno de npcAgeBands()
  std::string realm;      // uno de npcRealms() (sesga el oficio y el sabor)
  std::string alignment;  // «bueno» | «neutral» | «malo»
};

struct NpcTraits {
  std::string name, sex, race, ageBand, role, alignment, realm;
  int age = 0;
  std::string appearance;   // descripción memorable (físico + ropa u objeto + gesto)
  std::string speech;       // cómo habla (voz, tic y muletilla)
  std::string personality, motivation, flaw, secret, hook;
  std::string physicalEn, clothingEn, roleEn;  // para el prompt de imagen
};

enum class NpcPart { Name, Sex, Race, Age, Role, Alignment, Appearance, Speech, Personality, Motivation, Flaw, Secret, Hook };

const std::vector<std::string>& npcRaces();
const std::vector<std::string>& npcAgeBands();
const std::vector<std::string>& npcRealms();

NpcTraits generateNpc(NpcRng& rng, const NpcGenOptions& opts = {});
// Vuelve a sortear una sola parte, conservando el resto.
void rerollNpcPart(NpcTraits& t, NpcPart part, NpcRng& rng, const NpcGenOptions& opts = {});

// Copia solo esa parte de `src` en `dst` (para fijar rasgos al volver a generar).
void copyNpcPart(NpcTraits& dst, const NpcTraits& src, NpcPart part);

// Una línea (para el campo resumen de la ficha).
std::string npcSummary(const NpcTraits& t);
// Cuerpo de la ficha en markdown, con el «# Nombre» inicial.
std::string npcBody(const NpcTraits& t);
// Prompt de imagen en inglés, con el estilo de las demás fichas.
std::string npcImagePrompt(const NpcTraits& t);

}  // namespace dw
