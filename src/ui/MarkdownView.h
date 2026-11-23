#pragma once
#include <functional>
#include <string>

#include "imgui.h"
#include "index/Index.h"
#include "ui/ImageCache.h"

namespace dw::ui {

struct MarkdownCtx {
  const Index* index = nullptr;
  ImageCache* images = nullptr;
  std::function<void(const std::string& id)> openEntity;        // clic en un [[link]] resuelto
  std::function<void(const std::string& name)> createEntity;    // clic en un [[link]] roto
  std::function<void(const std::string& url)> openUrl;         // clic en un enlace http
  bool* linkClicked = nullptr;  // se pone en true cuando un clic siguió un enlace

  // Clic -> cursor: con clickWanted, renderMarkdown calcula cuántos caracteres visibles (sin espacios) hay antes de
  // clickPos (resultado en clickIndex, -1 si no hay texto). Doc::caretForVisible lo traduce al texto fuente.
  bool clickWanted = false;
  ImVec2 clickPos{};
  int clickIndex = -1;
  // Si está definido, reemplaza el dibujo del texto en línea (una sola vez por bloque): recibe el ancho de ajuste y si
  // el texto va en negrita (títulos). El contenedor (viñetas, sangría, título, cita) lo dibuja igual el renderizador.
  std::function<void(float wrapW, bool bold)> inlineOverride;
  // internos
  int embedDepth = 0;  // anidamiento de ![[fichas]] incrustadas (se corta en 2 para evitar ciclos)
  int visCounter = 0;
  float clickBest = 1e9f;
};

// Renderiza Markdown con ImGui: títulos, listas, tablas, citas, código, imágenes, **negrita**, *cursiva*,
// `código`, [enlaces](url) y [[wikilinks]] (azul = existe, rojo = roto, ámbar = ambiguo).
// Cursiva sintética (inclinación de glifos) y negrita por doble trazo; código en fuente monoespaciada. Sin selección de texto.
void renderMarkdown(const std::string& markdown, MarkdownCtx& ctx, const char* idScope);

// Para el editor visual (que dibuja su propio texto): tooltip de un [[enlace]] y acción de seguirlo.
void showLinkTooltip(const std::string& wikiTarget, const MarkdownCtx& ctx);
void followLink(bool wiki, const std::string& target, const MarkdownCtx& ctx);

}  // namespace dw::ui
