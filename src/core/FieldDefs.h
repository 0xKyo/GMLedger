#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/Json.h"

namespace dw {

// Definición de un campo específico de un tipo de entidad (se guarda en Entity::fields).
struct FieldDef {
  std::string key;
  std::string label;
  std::string kind = "text";  // text | multiline | number | bool | choice | entity
  std::vector<std::string> options;  // choice
  std::string entityType;            // entity: filtra por tipo (vacío = cualquiera)
};

struct LinkKindDef {
  std::string id;     // se guarda en el archivo
  std::string label;  // se muestra en la UI
};

// Campos por defecto de cada tipo.
const std::vector<FieldDef>& defaultFieldDefs(std::string_view type);
// Si campaign.yaml define `types: <tipo>: fields: [...]`, reemplaza a los de por defecto.
std::vector<FieldDef> fieldDefsFor(const Json& campaignConfig, std::string_view type);

const std::vector<LinkKindDef>& defaultLinkKinds();
std::vector<LinkKindDef> linkKindsFor(const Json& campaignConfig);
std::string linkKindLabel(const std::vector<LinkKindDef>& kinds, std::string_view id);

}  // namespace dw
