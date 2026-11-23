#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "doc/Document.h"
#include "doc/Inline.h"
#include "imgui.h"
#include "index/Index.h"

// Motor de texto con formato (WYSIWYG) para los bloques de una nota: el texto se ve formateado mientras se edita, sin
// marcadores. Motor propio sobre doc::Inline: layout con ajuste de línea, cursor, selección (teclado), portapapeles,
// entrada de texto de ImGui/SDL (acentos, IME básico) y estilos por carácter.
//
// El documento se comporta como UNO solo: el ratón y las selecciones que cruzan bloques las resuelve el editor del
// espacio de trabajo (WorkspaceRichText) usando la geometría que este motor deja en `RichGeom`. Aquí solo vive el
// editor del bloque con el cursor (`drawRichEdit`) y el dibujo del resto (`drawRichStatic`).
namespace dw::ui {

constexpr float kRichLineGap = 2.0f;

// Posición de cada carácter de un bloque ya maquetado (relativa al origen del bloque).
struct RichLayout {
  std::vector<ImVec2> pos;  // posición de cada carácter (y la del final en pos[n])
  std::vector<float> w;
  std::vector<int> line;
  std::vector<int> lineFirst;  // índice del primer carácter de cada línea (+ n al final)
  int lines = 1;
  float lineH = 0;
  float height = 0;
  float lineTop(int l) const { return static_cast<float>(l) * (lineH + kRichLineGap); }
};

// Dónde se dibujó un bloque en el último frame (para resolver clics, arrastres y movimiento vertical del cursor).
struct RichGeom {
  bool valid = false;
  ImVec2 origin{0, 0};
  float wrapW = 0;
  float fontSize = 0;
  bool forceBold = false;
  std::shared_ptr<const RichLayout> lay;  // compartido: el mismo layout sirve mientras no cambien el texto, el ancho ni la fuente
  const RichLayout& L() const { return *lay; }
};

// El portapapeles de Windows convierte "\n" en "\r\n": se normaliza para comparar con el portapapeles interno.
inline std::string richNormalizeNewlines(const char* s) {
  std::string out;
  if (!s) return out;
  for (; *s; ++s) {
    if (*s == '\r') {
      if (s[1] == '\n') continue;
      out += '\n';
    } else {
      out += *s;
    }
  }
  return out;
}

RichLayout richMakeLayout(const doc::Inline& inl, float wrapW, bool forceBold);
// Índice de carácter (posición de cursor) más cercano a un punto relativo al origen del bloque
std::size_t richHit(const RichLayout& L, const doc::Inline& inl, ImVec2 rel);
// Carácter bajo el punto (o -1 si el punto no cae sobre ninguno)
int richCharAt(const RichLayout& L, const doc::Inline& inl, ImVec2 rel);
int richLineOf(const RichLayout& L, std::size_t caret, std::size_t n);
// Cursor más cercano a la columna `x` (relativa al bloque) dentro de la línea `line`
std::size_t richHitOnLine(const RichLayout& L, const doc::Inline& inl, float x, int line);
// Palabra bajo `idx` (doble clic)
void richWordAt(const doc::Inline& inl, std::size_t idx, std::size_t& a, std::size_t& b);
// Composición del IME (SDL_EVENT_TEXT_EDITING): la app la guarda y el editor la dibuja subrayada en el cursor
void richSetPreedit(const char* utf8);
const std::string& richPreedit();
// Inicio de la palabra anterior / inicio de la siguiente (Ctrl+←/→)
std::size_t richWordLeft(const doc::Inline& inl, std::size_t idx);
std::size_t richWordRight(const doc::Inline& inl, std::size_t idx);

struct RichEditState {
  doc::Inline inl;
  std::size_t caret = 0, anchor = 0;
  std::uint8_t pending = 0;      // estilo para lo que se escriba a continuación (Ctrl+B sin selección)
  bool pendingActive = false;
  float prefX = -1.0f;           // columna "deseada" al moverse con ↑/↓
  double blinkStart = 0.0;
  bool valid = false;
  std::string raw;               // bloque (prefijo + contenido) con el que está sincronizado el modelo
  std::size_t wantCaret = static_cast<std::size_t>(-1);    // posición pedida al reconstruir (-1 = al final)
  std::size_t wantAnchor = static_cast<std::size_t>(-1);   // extremo fijo de la selección pedida (-1 = igual que el cursor)
  bool dragging = false;
  bool activeSeen = false;
  // autocompletado de [[
  bool acActive = false;
  std::size_t acStart = 0;
  std::string acQuery;
  RichGeom geom;

  bool hasSelection() const { return caret != anchor; }
  std::size_t selA() const { return std::min(caret, anchor); }
  std::size_t selB() const { return std::max(caret, anchor); }
  void setCaret(std::size_t c) {
    caret = anchor = std::min(c, inl.size());
    prefX = -1.0f;
  }
};

enum class RichAction {
  None, Enter, BackspaceAtStart, DeleteAtEnd, UpFromFirst, DownFromLast, Indent, Outdent, Escape,
  ExtendPrev,  // Mayús+←/↑ en el borde del bloque: la selección sigue hacia el bloque anterior
  ExtendNext,  // Mayús+→/↓ en el borde del bloque: ... hacia el siguiente
  SelectAll    // Ctrl+A: todo el documento
};

struct RichEditParams {
  float wrapW = 0;
  bool forceBold = false;  // títulos
  const Index* index = nullptr;
  bool takeFocus = false;  // tomar el foco de teclado en este frame
  bool mouse = true;       // false: el ratón lo resuelve quien llama (documento único)
  const doc::Clip* clip = nullptr;  // portapapeles interno (si coincide con el del sistema, se pega con formato)
};

struct RichEditResult {
  bool changed = false;
  RichAction action = RichAction::None;
  bool focused = false;
  bool lostFocus = false;
  bool typedSpace = false;           // el último carácter escrito fue un espacio (atajos tipo "# ")
  std::vector<std::string> paste;    // portapapeles con saltos de línea: lo resuelve quien llama (bloques)
  bool richPaste = false;            // pegado del portapapeles interno con varios bloques: lo resuelve quien llama
  bool copied = false;               // Ctrl+C / Ctrl+X: `copyInl` es lo copiado
  doc::Inline copyInl;
  float extendX = 0;                 // columna (pantalla) del cursor al extender la selección en vertical
  bool extendVertical = false;       // la extensión viene de ↑/↓ (si no, de ←/→)
};

// Dibuja y atiende el editor en la posición actual del cursor de ImGui.
RichEditResult drawRichEdit(RichEditState& st, const RichEditParams& p);

// Dibuja un bloque que NO tiene el cursor, con una parte seleccionada [selA, selB) si corresponde.
struct RichStaticParams {
  float wrapW = 0;
  bool forceBold = false;
  const Index* index = nullptr;
  std::size_t selA = 0, selB = 0;  // selección (vacía si selA >= selB)
  bool selNewline = false;         // la selección continúa en el bloque siguiente: marca el fin de línea
  const char* placeholder = nullptr;  // texto tenue si el bloque está vacío
  RichGeom* cache = nullptr;          // geometría de la llamada anterior: si nada cambió se reutiliza el layout (quien llama la invalida al cambiar el texto)
};
RichGeom drawRichStatic(const doc::Inline& inl, const RichStaticParams& p);

// Acciones de la barra de herramientas (devuelven true si el texto cambió)
bool richToggle(RichEditState& st, std::uint8_t flag);  // negrita / cursiva / código
bool richWrapLink(RichEditState& st);                    // botón [[ ]]
void richInsertLink(RichEditState& st, const std::string& name);  // al elegir una sugerencia de [[
std::string richSelectionText(const RichEditState& st);

}  // namespace dw::ui
