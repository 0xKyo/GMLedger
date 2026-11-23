#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

#include "doc/Document.h"
#include "store/Store.h"

using namespace dw::doc;
namespace fs = std::filesystem;

namespace {

void roundtrip(const std::string& md) {
  const Document d = Document::parse(md);
  CHECK_MESSAGE(d.serialize() == md, "no hizo roundtrip: [" << md << "]");
}

std::string rawAt(const Document& d, int i) { return d.blocks[static_cast<std::size_t>(i)].raw; }

}  // namespace

TEST_CASE("documento: parse+serialize conserva el texto byte a byte") {
  roundtrip("");
  roundtrip("\n");
  roundtrip("\n\n\n");
  roundtrip("hola");
  roundtrip("hola\n");
  roundtrip("hola\n\n");
  roundtrip("\n\nhola\n\n\n\nchau  \n");
  roundtrip("# Título\nlínea pegada\n\n- a\n- b\n  continuación\n- c\n\n1. uno\n2. dos\n");
  roundtrip("> cita\n> más\n\n```\ncódigo\n\n# no es título\n```\n\n| a | b |\n|---|---|\n| 1 | 2 |\n");
  roundtrip("---\n\n![alt](assets/x.png)\n\nTexto con **negrita**, *cursiva* y [[Link|alias]].\n");
  roundtrip("   \n  espacios al inicio\n\t\ntabs\n   \n");
  roundtrip("```sin cierre\nmás texto\n");
  roundtrip("- item\ntexto pegado a la lista\n\n#sinespacio\n");
}

TEST_CASE("documento: clasifica los bloques") {
  const Document d = Document::parse(
      "# Uno\n\n## Dos\n\npárrafo\nde dos líneas\n\n- a\n  - b\n1. c\n\n> q\n\n```\nx\n```\n\n| a |\n|---|\n\n---\n\n![x](y.png)\n");
  std::vector<BlockType> types;
  for (const auto& b : d.blocks) types.push_back(b.type);
  const std::vector<BlockType> expected = {BlockType::Heading,  BlockType::Heading,  BlockType::Paragraph, BlockType::ListItem,
                                           BlockType::ListItem, BlockType::ListItem, BlockType::Quote,     BlockType::Code,
                                           BlockType::Table,    BlockType::Rule,     BlockType::Image};
  CHECK(types == expected);
  CHECK(d.blocks[0].level == 1);
  CHECK(d.blocks[1].level == 2);
  CHECK(d.blocks[4].level == 1);       // sangría
  CHECK(d.blocks[5].ordered);
  CHECK(rawAt(d, 2) == "párrafo\nde dos líneas");
}

TEST_CASE("documento: Enter divide párrafos, continúa listas y sale de ellas") {
  Document d = Document::parse("Hola mundo\n");
  Caret c = d.splitAt(0, 4);
  CHECK(c.block == 1);
  CHECK(rawAt(d, 0) == "Hola");
  CHECK(rawAt(d, 1) == " mundo");
  CHECK(d.serialize() == "Hola\n\n mundo\n");

  Document l = Document::parse("- uno\n- dos");
  c = l.splitAt(1, 6);  // al final de "- dos"
  CHECK(c.block == 2);
  CHECK(rawAt(l, 2) == "- ");
  CHECK(c.pos == 2);
  c = l.splitAt(2, 2);  // Enter en un ítem vacío: sale de la lista
  CHECK(c.block == 2);
  CHECK(l.blocks[2].type == BlockType::Paragraph);
  CHECK(l.blocks[2].raw.empty());

  Document o = Document::parse("1. a");
  o.splitAt(0, 4);
  CHECK(rawAt(o, 1) == "2. ");

  Document h = Document::parse("## Título largo");
  c = h.splitAt(0, 10);  // posiciones en bytes: "## Título" = 10 (la í ocupa 2)
  CHECK(rawAt(h, 0) == "## Título");
  CHECK(h.blocks[1].type == BlockType::Paragraph);
  CHECK(rawAt(h, 1) == " largo");
}

TEST_CASE("documento: Retroceso fusiona y quita formato") {
  Document d = Document::parse("Uno\n\nDos");
  Caret c = d.mergeWithPrevious(1);
  CHECK(c.block == 0);
  CHECK(c.pos == 3);
  CHECK(rawAt(d, 0) == "UnoDos");
  CHECK(d.blocks.size() == 1);

  Document h = Document::parse("# Título");
  c = h.mergeWithPrevious(0);
  CHECK(h.blocks[0].type == BlockType::Paragraph);
  CHECK(rawAt(h, 0) == "Título");

  Document r = Document::parse("A\n\n---\n\nB");
  r.mergeWithPrevious(2);  // B pegado a una línea: la línea se elimina
  CHECK(r.blocks.size() == 2);
  CHECK(r.serialize() == "A\n\nB");
}

TEST_CASE("documento: convertir, mover, duplicar y eliminar") {
  Document d = Document::parse("Texto de prueba\n\nOtro\n\nTercero\n");
  d.convert(0, BlockType::Heading, 2);
  CHECK(rawAt(d, 0) == "## Texto de prueba");
  d.convert(0, BlockType::Quote);
  CHECK(rawAt(d, 0) == "> Texto de prueba");
  d.convert(0, BlockType::ListItem);
  CHECK(rawAt(d, 0) == "- Texto de prueba");
  d.convert(0, BlockType::Paragraph);
  CHECK(rawAt(d, 0) == "Texto de prueba");

  d.move(0, 2);
  CHECK(rawAt(d, 2) == "Texto de prueba");
  CHECK(d.serialize() == "Otro\n\nTercero\n\nTexto de prueba\n");  // el separador final sigue al final

  d.duplicate(2);
  CHECK(d.blocks.size() == 4);
  CHECK(d.serialize() == "Otro\n\nTercero\n\nTexto de prueba\n\nTexto de prueba\n");

  d.remove(3);
  d.remove(0);
  CHECK(d.serialize() == "Tercero\n\nTexto de prueba\n");

  Document solo = Document::parse("único");
  solo.remove(0);
  CHECK(solo.blocks.size() == 1);
  CHECK(solo.blocks[0].raw.empty());
}

TEST_CASE("documento: reclasificar separa bloques escritos a mano") {
  Document d = Document::parse("Primero\n\nUltimo\n");
  d.blocks[0].raw = "Primero\n\n## Título nuevo\n- a\n- b";
  const int extra = d.reclassify(0);
  CHECK(extra == 3);
  CHECK(d.blocks.size() == 5);
  CHECK(d.blocks[1].type == BlockType::Heading);
  CHECK(d.blocks[2].type == BlockType::ListItem);
  CHECK(d.blocks.back().raw == "Ultimo");
  CHECK(d.serialize() == "Primero\n\n## Título nuevo\n- a\n- b\n\nUltimo\n");
}

TEST_CASE("documento: indentar listas") {
  Document d = Document::parse("- a\n- b");
  d.indent(1, 1);
  CHECK(rawAt(d, 1) == "  - b");
  CHECK(d.blocks[1].level == 1);
  d.indent(1, -1);
  CHECK(rawAt(d, 1) == "- b");
}

TEST_CASE("formato en línea: negrita, cursiva, código y enlaces") {
  auto bold = toggleInline("hola mundo", 0, 4, "**");
  CHECK(bold.text == "**hola** mundo");
  CHECK(bold.selStart == 2);
  CHECK(bold.selEnd == 6);
  auto off = toggleInline(bold.text, bold.selStart, bold.selEnd, "**");
  CHECK(off.text == "hola mundo");

  // sin selección: toma la palabra bajo el cursor
  auto word = toggleInline("hola mundo", 7, 7, "*");
  CHECK(word.text == "hola *mundo*");
  // entre espacios: inserta el par y deja el cursor en medio
  auto empty = toggleInline("a  b", 2, 2, "**");
  CHECK(empty.text == "a **** b");
  CHECK(empty.selStart == 4);

  // cursiva dentro de negrita y viceversa
  auto both = toggleInline("**hola**", 2, 6, "*");
  CHECK(both.text == "***hola***");
  auto notBold = toggleInline("***hola***", 3, 7, "**");
  CHECK(notBold.text == "*hola*");

  auto code = toggleInline("usa foo()", 4, 9, "`");
  CHECK(code.text == "usa `foo()`");
  CHECK(toggleInline("áéí ñandú", 0, 0, "**").text == "**áéí** ñandú");

  auto link = wrapWikiLink("ver Durgak ahora", 4, 10);
  CHECK(link.text == "ver [[Durgak]] ahora");
  CHECK(wrapWikiLink("x ", 2, 2).text == "x [[]]");
}

TEST_CASE("documento: roundtrip exacto sobre todos los .md del mundo real (si están)") {
  const fs::path root = fs::path(CM_WORLD_DIR);
  if (!fs::exists(root / "world")) {
    MESSAGE("world/ no encontrado; se omite");
    return;
  }
  int files = 0;
  for (const auto& entry : fs::recursive_directory_iterator(root / "world")) {
    if (entry.path().extension() != ".md") continue;
    const auto text = dw::Store::readText(entry.path());
    REQUIRE(text.has_value());
    const Document d = Document::parse(*text);
    CHECK_MESSAGE(d.serialize() == *text, entry.path().string());
    ++files;
  }
  CHECK(files > 5);
}

TEST_CASE("documento: longitud del prefijo de bloque") {
  Document d = Document::parse("## Título\n\n- item\n\n  - sub\n\n3. num\n\n> cita\n\nplano");
  const std::vector<std::size_t> expected = {3, 2, 4, 3, 2, 0};
  REQUIRE(d.blocks.size() == expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) CHECK(Document::prefixLength(d.blocks[i]) == expected[i]);
}

TEST_CASE("documento: sacar un bloque de la lista lo separa con una línea en blanco") {
  Document d = Document::parse("- uno\n- dos\n- tres\n");
  d.convert(1, BlockType::Paragraph);
  CHECK(d.serialize() == "- uno\n\ndos\n\n- tres\n");  // si no, 'dos' sería una continuación perezosa de 'uno'
  d.convert(1, BlockType::ListItem);
  CHECK(d.serialize() == "- uno\n- dos\n- tres\n");     // y al volver a lista se pega de nuevo

  Document e = Document::parse("- a\n- b");
  e.splitAt(1, 3);  // fin de "- b"
  CHECK(e.blocks.size() == 3);
  e.splitAt(2, 2);  // Enter en ítem vacío: sale de la lista
  CHECK(e.blocks[2].type == BlockType::Paragraph);
  CHECK(e.serialize() == "- a\n- b\n\n");
}

TEST_CASE("clic -> cursor: se saltan los marcadores y se cuentan solo los caracteres visibles") {
  auto vis = [](const std::string& md) {
    const Document d = Document::parse(md);
    std::string out;
    for (const std::size_t off : Document::visibleMap(d.blocks[0])) {
      const auto c = static_cast<unsigned char>(md[off]);
      const std::size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : 4;
      out += md.substr(off, len);  // el carácter UTF-8 completo
    }
    return out;
  };
  // lo que queda es exactamente el texto visible sin espacios
  CHECK(vis("Hola mundo") == "Holamundo");
  CHECK(vis("## Título") == "Título");
  CHECK(vis("- **negrita** y *cursiva*") == "negritaycursiva");
  CHECK(vis("1. uno `código` fin") == "unocódigofin");
  CHECK(vis("> cita\n> dos") == "citados");
  CHECK(vis("ver [[Durgak]] ahora") == "verDurgakahora");
  CHECK(vis("ver [[Durgak|el herrero]] ya") == "verelherreroya");
  CHECK(vis("ver [[Durgak#Historia]]") == "verDurgak");
  CHECK(vis("un [enlace](http://x.y/z) más") == "unenlacemás");
  CHECK(vis("a\\*b") == "a*b");  // la barra escapa el asterisco
  CHECK(vis("línea uno\nlínea dos") == "líneaunolíneados");

  const Document d = Document::parse("- **uno** dos");
  const Block& b = d.blocks[0];
  CHECK(Document::caretForVisible(b, 0) == 2);                                // tras "- "
  CHECK(b.raw.substr(Document::caretForVisible(b, 3)) == "dos");              // antes de la "d" (el espacio no cuenta)
  CHECK(Document::caretForVisible(b, 99) == b.raw.size());                    // más allá del final
  CHECK(Document::caretForVisible(Document::parse("---").blocks[0], 1) == 3); // bloques sin texto: al final
}

TEST_CASE("tablas: parseo, edición y reconstrucción") {
  const auto t = Document::parseTable("| Nombre | Rol |\n|:--|---|\n| Ana | Jefa |\n| Beto | a \\| b |");
  REQUIRE(t.cols() == 2);
  REQUIRE(t.rows.size() == 3);
  CHECK(t.rows[0][0] == "Nombre");
  CHECK(t.rows[2][1] == "a | b");
  CHECK(t.seps[0] == ":--");
  auto edited = t;
  edited.rows[1][0] = "Ana María";
  edited.rows.push_back({"Zoe", ""});
  const std::string built = Document::buildTable(edited);
  CHECK(built == "| Nombre | Rol |\n|:--|---|\n| Ana María | Jefa |\n| Beto | a \\| b |\n| Zoe |  |");
  const auto again = Document::parseTable(built);
  CHECK(again.rows == edited.rows);
  CHECK(Document::buildTable(again) == built);  // estable
  // tablas incompletas o raras no fallan
  CHECK(Document::parseTable("").cols() == 1);
  CHECK(Document::parseTable("|a|").rows.size() == 1);
  CHECK(Document::parseTable("| a | b | c |\n|---|\n| 1 |").cols() == 3);
}

TEST_CASE("documento: insertar un bloque junto a una lista deja líneas en blanco") {
  Document d = Document::parse("Intro\n\n- uno\n- dos\n");
  d.insertAfter(1, BlockType::Rule);  // entre los dos ítems
  CHECK(d.serialize() == "Intro\n\n- uno\n\n---\n\n- dos\n");
  Document e = Document::parse("- a\n- b");
  e.insertAfter(1, BlockType::Table);  // al final, tras la lista
  CHECK(e.serialize().rfind("- a\n- b\n\n| Columna 1", 0) == 0);
}
