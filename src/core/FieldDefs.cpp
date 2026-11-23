#include "core/FieldDefs.h"
#include "i18n/I18n.h"

#include <map>

namespace dw {

namespace {

FieldDef text(const char* key, const char* label) { return {key, label, "text", {}, {}}; }
FieldDef multi(const char* key, const char* label) { return {key, label, "multiline", {}, {}}; }
FieldDef num(const char* key, const char* label) { return {key, label, "number", {}, {}}; }
FieldDef choice(const char* key, const char* label, std::vector<std::string> opts) {
  return {key, label, "choice", std::move(opts), {}};
}
FieldDef ref(const char* key, const char* label, const char* type = "") { return {key, label, "entity", {}, type}; }

const std::map<std::string, std::vector<FieldDef>, std::less<>>& table() {
  static const std::map<std::string, std::vector<FieldDef>, std::less<>> t = {
      {"npc",
       {text("race", "Raza"), text("sex", "Sexo"), text("role", "Rol / ocupación"), num("age", "Edad"),
        choice("status", "Estado", {"vivo", "muerto", "desaparecido", "desconocido"}),
        text("alignment", "Alineamiento"), ref("location", "Ubicación", "location")}},
      {"pc",
       {text("player", "Jugador"), text("class", "Clase"), num("level", "Nivel"), text("race", "Raza"),
        num("hp", "PV actuales"), num("hp_max", "PV máximos"), num("ac", "Armadura (CA)"),
        num("init_bonus", "Bonus de iniciativa"), num("speed", "Velocidad"),
        text("conditions", "Condiciones (separadas por coma)")}},
      {"monster",
       {choice("role", "Rol", {"esbirro", "soldado", "élite", "jefe", "evento"}), num("power", "Nivel de poder"),
        text("equivalents", "Equivalentes"), text("cr", "Desafío"), num("hp", "PV"), num("ac", "Armadura (CA)"), num("init_bonus", "Bonus de iniciativa"),
        text("speed", "Velocidad"), multi("attacks", "Ataques")}},
      {"location",
       {text("cell", "Casilla"), choice("kind", "Clase", {"región", "ciudad", "aldea", "mazmorra", "edificio", "paraje", "otro"}),
        num("population", "Población"), ref("ruler", "Gobernante", "npc")}},
      {"faction",
       {text("alignment", "Alineamiento"), multi("goal", "Objetivo"), ref("leader", "Líder", "npc"),
        ref("headquarters", "Sede", "location")}},
      {"item",
       {text("kind", "Clase de objeto"),
        choice("rarity", "Rareza", {"común", "poco común", "raro", "muy raro", "legendario", "artefacto"}),
        text("value", "Valor"), text("weight", "Peso")}},
      {"adventure",
       {num("order", "Orden"), text("levels", "Niveles"),
        choice("status", "Estado", {"planificada", "en curso", "jugada", "cancelada"})}},
      {"session",
       {num("number", "Número"), ref("adventure", "Aventura", "adventure"), text("date", "Fecha de juego"),
        choice("status", "Estado", {"planificada", "jugada", "cancelada"})}},
      {"map", {}},
      {"note", {}},
      {"lore", {}},
  };
  return t;
}

}  // namespace

const std::vector<FieldDef>& defaultFieldDefs(std::string_view type) {
  static const std::vector<FieldDef> none;
  const auto it = table().find(type);
  return it == table().end() ? none : it->second;
}

std::vector<FieldDef> fieldDefsFor(const Json& cfg, std::string_view type) {
  if (cfg.is_object() && cfg.contains("types") && cfg["types"].is_object()) {
    const auto& types = cfg["types"];
    const std::string key(type);
    if (types.contains(key) && types[key].is_object() && types[key].contains("fields") &&
        types[key]["fields"].is_array()) {
      std::vector<FieldDef> out;
      for (const auto& f : types[key]["fields"]) {
        if (!f.is_object() || !f.contains("key")) continue;
        FieldDef d;
        d.key = f["key"].is_string() ? f["key"].get<std::string>() : f["key"].dump();
        d.label = f.contains("label") && f["label"].is_string() ? f["label"].get<std::string>() : d.key;
        if (f.contains("kind") && f["kind"].is_string()) d.kind = f["kind"].get<std::string>();
        if (f.contains("options") && f["options"].is_array())
          for (const auto& o : f["options"]) d.options.push_back(o.is_string() ? o.get<std::string>() : o.dump());
        if (f.contains("entity_type") && f["entity_type"].is_string()) d.entityType = f["entity_type"].get<std::string>();
        out.push_back(std::move(d));
      }
      return out;
    }
  }
  return defaultFieldDefs(type);
}

const std::vector<LinkKindDef>& defaultLinkKinds() {
  static const std::vector<LinkKindDef> kinds = {
      {"member_of", "Miembro de"},     {"located_in", "Ubicado en"}, {"ally", "Aliado de"},
      {"enemy", "Enemigo de"},         {"rules", "Gobierna"},        {"leads", "Lidera"},
      {"owns", "Posee"},               {"parent_of", "Progenitor de"}, {"knows", "Conoce a"},
      {"worships", "Venera a"},        {"appears_in", "Aparece en"}, {"related", "Relacionado con"},
      {"requires", "Requiere"},
  };
  return kinds;
}

std::vector<LinkKindDef> linkKindsFor(const Json& cfg) {
  if (cfg.is_object() && cfg.contains("link_kinds") && cfg["link_kinds"].is_object()) {
    std::vector<LinkKindDef> out;
    for (const auto& [id, label] : cfg["link_kinds"].items())
      out.push_back({id, label.is_string() ? label.get<std::string>() : id});
    if (!out.empty()) return out;
  }
  return defaultLinkKinds();
}

std::string linkKindLabel(const std::vector<LinkKindDef>& kinds, std::string_view id) {
  for (const auto& k : kinds)
    if (k.id == id) return i18n::tr(k.label);
  if (id == "mention") return i18n::tr("Mención");
  return std::string(id);
}

}  // namespace dw
