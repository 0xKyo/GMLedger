#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/Json.h"

namespace dw {

// Relación explícita y tipada definida por el usuario (frontmatter `links:`).
// `target` es un nombre, alias o id de otra entidad.
struct TypedLink {
  std::string kind;
  std::string target;
  bool operator==(const TypedLink&) const = default;
};

struct Entity {
  std::string id;       // estable; identidad real de la entidad
  std::string type;     // npc, location, faction, ...
  std::string name;
  std::string summary;  // una línea
  std::string portrait; // ruta relativa a la carpeta del proyecto (assets/...)
  std::string body;     // markdown con [[menciones]]
  std::vector<std::string> aliases;
  std::vector<std::string> tags;
  std::vector<TypedLink> links;
  Json fields = Json::object();  // campos específicos del tipo
  Json extra = Json::object();   // claves del frontmatter que la app no conoce (se preservan)
  std::string path;     // relativa al proyecto, con '/' (p. ej. "npcs/durgak.md")

  bool operator==(const Entity&) const = default;
};

struct TypeInfo {
  const char* id;
  const char* label;   // etiqueta en español para la UI
  const char* folder;  // carpeta por defecto
};

const std::vector<TypeInfo>& entityTypes();
const TypeInfo* findType(std::string_view id);
std::string folderForType(std::string_view type);
std::string typeLabel(std::string_view type);

}  // namespace dw
