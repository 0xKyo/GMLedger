#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "doc/Inline.h"

// Modelo de documento por bloques sobre Markdown.
//
// Garantía clave: parse() + serialize() devuelve EXACTAMENTE el texto original (bytes idénticos), aunque el
// usuario tenga espacios raros, líneas en blanco de más o listas pegadas a párrafos. Así abrir una nota y no
// tocarla nunca reescribe el archivo. Cada bloque guarda su texto fuente (`raw`) y el separador que lo une
// con el siguiente (`sep`).
namespace dw::doc {

enum class BlockType { Paragraph, Heading, ListItem, Quote, Code, Table, Image, Rule };

struct Block {
  BlockType type = BlockType::Paragraph;
  int level = 0;          // Heading: 1..6 · ListItem: nivel de sangría (2 espacios = 1)
  bool ordered = false;   // ListItem numerado
  std::string raw;        // texto fuente del bloque (sin salto de línea final)
  std::string sep = "\n\n";  // texto entre este bloque y el siguiente (o el final del documento)
  std::uint32_t uid = 0;  // identidad estable durante la sesión de edición
};

struct Caret {
  int block = -1;       // bloque donde queda el cursor (-1 = ninguno)
  std::size_t pos = 0;  // posición en bytes dentro de `raw`
};

// Posición en el documento: bloque + índice de carácter dentro de su texto (bloques que no son de texto: 0).
struct DocPos {
  int block = 0;
  std::size_t idx = 0;
  bool operator==(const DocPos&) const = default;
  bool operator<(const DocPos& o) const { return block != o.block ? block < o.block : idx < o.idx; }
};

// Fragmento copiado (portapapeles interno): conserva bloques y estilos para pegarlos tal cual.
struct Clip {
  std::vector<Block> blocks;  // el primero y el último pueden ser parciales
  std::string plain;          // texto plano equivalente (el que va al portapapeles del sistema)
  bool empty() const { return blocks.empty(); }
};

class Document {
 public:
  std::string prefix;  // líneas en blanco antes del primer bloque
  std::vector<Block> blocks;

  static Document parse(std::string_view markdown);
  std::string serialize() const;

  // ---- edición estructural (devuelven dónde debe quedar el cursor)
  Caret splitAt(int index, std::size_t pos);        // Enter
  Caret mergeWithPrevious(int index);               // Retroceso al inicio del bloque
  Caret insertAfter(int index, BlockType type);     // bloque vacío del tipo dado (index = -1: al inicio)
  Caret duplicate(int index);
  void remove(int index);
  void move(int from, int to);                      // `to` = posición final
  void convert(int index, BlockType type, int level = 1, bool ordered = false);
  void indent(int index, int delta);                // sangría de listas (±1 nivel)
  // Tras editar `raw` a mano: reclasifica el tipo y, si el texto ahora contiene varios bloques, los separa.
  // Devuelve cuántos bloques extra aparecieron.
  int reclassify(int index);
  // Solo actualiza el tipo del bloque según su texto actual (sin separar bloques).
  void retype(int index);

  // Bloque con el contenido sin marcas de formato de bloque (sin "# ", "- ", "> "…)
  static std::string contentOf(const Block& b);
  // Longitud (en bytes) del prefijo de formato de bloque en la primera línea ("## ", "- ", "> "…); 0 si no hay.
  static std::size_t prefixLength(const Block& b);

  // ---- clic -> cursor. El renderizador cuenta los caracteres visibles (sin espacios) hasta el punto del clic;
  // estas funciones lo traducen a un desplazamiento en el texto fuente, saltando los marcadores Markdown.
  // visibleMap[i] = desplazamiento en bytes del i-ésimo carácter visible (sin espacios) de bloques de texto.
  static std::vector<std::size_t> visibleMap(const Block& b);
  // Posición del cursor para "k caracteres visibles antes del clic" (0 = inicio del contenido).
  static std::size_t caretForVisible(const Block& b, std::size_t k);

  // ---- bloques de texto como (prefijo + contenido en una sola línea): base del editor WYSIWYG
  struct SplitBlock {
    std::string prefix;   // "## ", "  - ", "3. ", "> " o "" (párrafo)
    std::string content;  // Markdown en línea, con las líneas unidas por espacios
  };
  static SplitBlock splitPrefix(const Block& b);
  static bool isTextBlock(const Block& b) {
    return b.type == BlockType::Paragraph || b.type == BlockType::Heading || b.type == BlockType::ListItem || b.type == BlockType::Quote;
  }
  // Prefijo del ítem que continúa a este (misma sangría; los numerados suman 1)
  static std::string nextListPrefix(const Block& b);
  // Divide el bloque `index` en dos con los textos crudos dados (el segundo se reclasifica). Devuelve el bloque nuevo.
  Caret splitWith(int index, std::string leftRaw, std::string rightRaw);

  // ---- selección entre bloques (estilo Google Docs). `s` <= `e`. Los bloques que no son de texto (código, tabla,
  // imagen, línea) cuentan enteros si el rango los toca.
  DocPos deleteRange(DocPos s, DocPos e);                   // devuelve dónde queda el cursor
  Clip copyRange(DocPos s, DocPos e) const;
  DocPos pasteClip(DocPos at, const Clip& clip);            // `at` es un cursor (sin selección); devuelve el cursor final
  bool toggleRange(DocPos s, DocPos e, std::uint8_t flag);  // negrita/cursiva/código en todo el rango
  void convertRange(int first, int last, BlockType type, int level = 1, bool ordered = false);  // solo bloques de texto
  std::size_t textLength(int block) const;                  // caracteres del texto del bloque (0 si no es de texto)
  DocPos endOfDocument() const;
  std::string plainText(int block) const;                   // texto visible del bloque

  // ---- tablas: edición por celdas
  struct TableData {
    std::vector<std::vector<std::string>> rows;  // rows[0] = encabezado
    std::vector<std::string> seps;               // fila separadora ("---", ":--", …) por columna
    int cols() const { return static_cast<int>(seps.size()); }
  };
  static TableData parseTable(const std::string& raw);
  static std::string buildTable(const TableData& t);

 private:
  void fixListSeparators(int index);
  std::uint32_t nextUid_ = 1;
  std::uint32_t newUid() { return nextUid_++; }
};

// ---- formato en línea sobre el texto de un bloque
struct InlineEdit {
  std::string text;
  std::size_t selStart = 0, selEnd = 0;  // selección resultante
};
// Alterna un marcador (**, *, `) alrededor de la selección [a,b). Con selección vacía opera sobre la palabra
// bajo el cursor; si no hay palabra, inserta el par de marcadores y deja el cursor en medio.
InlineEdit toggleInline(const std::string& raw, std::size_t a, std::size_t b, const std::string& marker);
// Envuelve la selección en [[ ]] (o inserta [[]] con el cursor dentro).
InlineEdit wrapWikiLink(const std::string& raw, std::size_t a, std::size_t b);

const char* blockTypeName(BlockType t);

}  // namespace dw::doc
