#pragma once
#include <string>
#include <string_view>

#include "core/Json.h"

// Subconjunto de YAML suficiente para el frontmatter y campaign.yaml.
//
// Soportado:   mapas y listas en bloque (indentación con espacios), listas/mapas en línea ([a, b], {k: v}),
//              escalares (texto, entero, decimal, true/false, null), comillas "dobles" (con escapes) y 'simples',
//              comentarios (# ...), listas de mapas ("- clave: valor").
// No soportado: anclas/alias, etiquetas (!!), documentos múltiples, escalares de bloque (| y >), claves complejas.
//
// La salida (dump) es determinista: mismo dato -> mismos bytes. Las listas cortas de escalares van en línea.
namespace dw::yaml {

struct Result {
  Json value;
  std::string error;  // vacío si todo salió bien
  bool ok() const { return error.empty(); }
};

Result parse(std::string_view text);

// Serializa con 2 espacios de indentación y '\n'. Termina siempre con un salto de línea (si no está vacío).
std::string dump(const Json& value);

}  // namespace dw::yaml
