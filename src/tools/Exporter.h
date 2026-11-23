#pragma once
#include <set>
#include <string>

namespace dw {

class Project;

struct BookOptions {
  std::string title;       // vacío = nombre de la campaña
  std::string subtitle;
  std::string imagePrefix; // se antepone a las rutas de imágenes (p. ej. "../" si el libro vive en export/)
  std::set<std::string> types;  // vacío = todos los tipos
  bool includeFields = true;
  bool includePortraits = true;
};

// Libro completo en un solo Markdown: portada, índice por tipo y una ficha por entidad.
// Los [[links]] se convierten en texto plano; los encabezados internos se bajan de nivel.
std::string buildBookMarkdown(const Project& project, const BookOptions& options = {});

}  // namespace dw
