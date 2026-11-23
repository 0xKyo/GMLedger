#pragma once
#include <string>
#include <string_view>
#include <vector>

// Utilidades de Markdown sin dependencias de UI (usadas por el importador y el exportador).
namespace dw::md {

struct Section {
  int level = 0;  // 0 = texto previo al primer encabezado
  std::string title;
  std::vector<std::string> lines;  // contenido hasta el siguiente encabezado (de cualquier nivel)
};

struct Table {
  std::vector<std::string> header;
  std::vector<std::vector<std::string>> rows;
};

// Parte el documento en encabezados (ignora '#' dentro de bloques de código).
std::vector<Section> splitSections(std::string_view text);

// Extrae las tablas de un conjunto de líneas; devuelve en `rest` las líneas que no son de tabla.
std::vector<Table> extractTables(const std::vector<std::string>& lines, std::vector<std::string>* rest = nullptr);

// Quita **negrita**, *cursiva*, `código` y espacios sobrantes.
std::string stripInline(std::string_view s);

// Une líneas con '\n', recortando líneas vacías al principio y al final.
std::string joinLines(const std::vector<std::string>& lines);

// [texto](Archivo.md) -> texto ; [Archivo.md](Archivo.md) -> Archivo   (los enlaces http se conservan)
std::string flattenFileLinks(std::string_view s);

}  // namespace dw::md
