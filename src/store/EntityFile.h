#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "core/Entity.h"

// Formato de archivo de entidad: frontmatter YAML entre '---' + cuerpo markdown.
namespace dw {

struct ParseOutcome {
  std::optional<Entity> entity;  // vacío si el archivo no es una entidad (sin frontmatter) o está roto
  std::string error;             // no vacío si hay frontmatter pero es inválido
  bool hasFrontmatter = false;
  bool assignedId = false;       // el archivo no traía `id`: se generó uno (conviene reescribirlo)
};

// `relPath` (con '/') se usa para completar el nombre por defecto y se guarda en Entity::path.
ParseOutcome parseEntityFile(std::string_view text, const std::string& relPath);

// Serialización determinista: orden fijo de claves conocidas, luego las desconocidas; '\n'; UTF-8.
std::string serializeEntity(const Entity& entity);

// Convierte CRLF -> LF y quita el BOM.
std::string normalizeNewlines(std::string_view text);

}  // namespace dw
