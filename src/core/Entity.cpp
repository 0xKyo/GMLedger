#include "core/Entity.h"
#include "i18n/I18n.h"

namespace dw {

const std::vector<TypeInfo>& entityTypes() {
  static const std::vector<TypeInfo> types = {
      {"npc", "NPC", "npcs"},
      {"location", "Lugar", "locations"},
      {"faction", "Facción", "factions"},
      {"item", "Ítem", "items"},
      {"adventure", "Aventura", "adventures"},
      {"session", "Sesión", "sessions"},
      {"note", "Nota", "notes"},
      {"map", "Mapa", "maps"},
      {"pc", "Personaje jugador", "party"},
      {"monster", "Monstruo", "monsters"},
      {"lore", "Lore", "lore"},
  };
  return types;
}

const TypeInfo* findType(std::string_view id) {
  for (const auto& t : entityTypes())
    if (id == t.id) return &t;
  return nullptr;
}

std::string folderForType(std::string_view type) {
  if (const TypeInfo* t = findType(type)) return t->folder;
  return "misc";
}

std::string typeLabel(std::string_view type) {
  if (const TypeInfo* t = findType(type)) return i18n::tr(t->label);
  return std::string(type);
}

}  // namespace dw
