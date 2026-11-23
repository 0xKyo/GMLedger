#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Texto con formato de UN bloque (modelo del editor WYSIWYG).
//
// Cada carácter (punto de código Unicode) lleva sus propios estilos; los enlaces y las imágenes en línea son
// atómicos. parse() lee el Markdown "en línea" con la misma gramática que usa el renderizador (**negrita**, *cursiva*,
// `código`, [[wikilinks]], [texto](url), ![alt](ruta) y escapes con barra) y serialize() lo devuelve a Markdown.
//
// Garantía: serialize(parse(s)) puede normalizar el texto (p. ej. **a** **b** -> **a b**), pero
// parse(serialize(m)) == m: el modelo sobrevive a la ida y vuelta sin perder estilos ni enlaces.
namespace dw::doc {

enum InlineFlag : std::uint8_t { kBold = 1, kItalic = 2, kCode = 4 };

struct LinkInfo {
  enum class Kind : std::uint8_t { Wiki, Url } kind = Kind::Wiki;
  std::string target;  // Wiki: destino (con #ancla si la hay) · Url: dirección
  bool operator==(const LinkInfo&) const = default;
};

struct Ch {
  char32_t cp = 0;
  std::uint8_t flags = 0;
  int link = -1;  // índice en Inline::links (-1 = sin enlace)
  int atom = -1;  // índice en Inline::atoms (cp == kAtomCp)
  bool operator==(const Ch&) const = default;
};

class Inline {
 public:
  static constexpr char32_t kAtomCp = 0xFFFC;  // marcador de un elemento atómico (imagen en línea)

  std::vector<Ch> chars;
  std::vector<LinkInfo> links;
  std::vector<std::string> atoms;  // Markdown literal de cada átomo

  static Inline parse(std::string_view markdown);
  // escapeBlockStart: si el texto empezara como estructura de bloque (# , - , > , 1. …) se escapa para que siga siendo texto
  std::string serialize(bool escapeBlockStart = false) const;
  std::string plain() const;  // texto visible en UTF-8 (los átomos se muestran como U+FFFC)
  std::size_t size() const { return chars.size(); }
  bool empty() const { return chars.empty(); }

  // ---- edición (índices en caracteres, no en bytes)
  void insertText(std::size_t pos, std::string_view utf8, std::uint8_t flags, int link = -1);
  void erase(std::size_t a, std::size_t b);
  void toggle(std::size_t a, std::size_t b, std::uint8_t flag);  // si todo el rango lo tiene, lo quita; si no, lo pone
  bool allHave(std::size_t a, std::size_t b, std::uint8_t flag) const;
  void applyFlag(std::size_t a, std::size_t b, std::uint8_t flag, bool on);  // pone o quita el estilo en el rango (sin alternar)
  Inline slice(std::size_t a, std::size_t b) const;
  void append(const Inline& other);
  // Estilo que adoptaría un carácter escrito en `pos` (hereda del anterior; el código solo si está "dentro")
  std::uint8_t flagsFor(std::size_t pos) const;
  int linkFor(std::size_t pos) const;  // enlace "dentro" del cual se escribe (vecinos con el mismo enlace)

  // Índice de carácter a partir de "k caracteres visibles que no son espacios" (lo que cuenta el renderizador)
  std::size_t indexForNonSpace(std::size_t k) const;

  // ---- enlaces [[ ]]
  int addLink(LinkInfo::Kind kind, std::string target);
  // Reemplaza [a,b) por un enlace con ese texto visible
  void replaceWithLink(std::size_t a, std::size_t b, std::string_view label, std::string target,
                       LinkInfo::Kind kind = LinkInfo::Kind::Wiki);
  // Tras escribir "]]": convierte "[[texto]]" que termina en `caret` en un enlace. Devuelve true si convirtió
  // (y ajusta `caret`).
  bool completeWiki(std::size_t& caret);
  // ¿Hay un "[[" sin cerrar antes de `caret` en la misma línea? Devuelve el inicio del texto tras "[[" y la consulta
  bool wikiQuery(std::size_t caret, std::size_t& start, std::string& query) const;

  bool operator==(const Inline& o) const;
};

// UTF-8 <-> puntos de código
std::u32string decodeUtf8(std::string_view s);
std::string encodeUtf8(std::u32string_view s);
void appendUtf8(std::string& out, char32_t cp);

}  // namespace dw::doc
