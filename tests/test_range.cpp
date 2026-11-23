#include <doctest/doctest.h>

#include <string>

#include "doc/Document.h"

using namespace dw::doc;

namespace {

const char* kDoc =
    "# Titulo\n\n"
    "Hola **mundo** cruel.\n\n"
    "- uno\n- dos\n- tres\n\n"
    "Final *largo*.";

Document sample() { return Document::parse(kDoc); }

}  // namespace

TEST_CASE("rango: borrar dentro de un solo bloque") {
  Document d = sample();
  const DocPos c = d.deleteRange({1, 5}, {1, 10});  // borra "mundo"
  CHECK(c.block == 1);
  CHECK(c.idx == 5);
  CHECK(d.serialize() == "# Titulo\n\nHola  cruel.\n\n- uno\n- dos\n- tres\n\nFinal *largo*.");
}

TEST_CASE("rango: borrar entre bloques une el principio y el final") {
  Document d = sample();
  // desde "Hola |" hasta "- d|os": queda "Hola " + "os" con el tipo del primer bloque
  const DocPos c = d.deleteRange({1, 5}, {3, 1});
  CHECK(c.block == 1);
  CHECK(c.idx == 5);
  CHECK(d.serialize() == "# Titulo\n\nHola os\n\n- tres\n\nFinal *largo*.");
}

TEST_CASE("rango: borrar desde un titulo hasta el final del documento") {
  Document d = sample();
  const DocPos c = d.deleteRange({0, 2}, d.endOfDocument());
  CHECK(c.block == 0);
  CHECK(c.idx == 2);
  CHECK(d.serialize() == "# Ti");
  CHECK(d.blocks.size() == 1);
}

TEST_CASE("rango: seleccionar todo y borrar deja un bloque vacio") {
  Document d = sample();
  d.deleteRange({0, 0}, d.endOfDocument());
  CHECK(d.blocks.size() == 1);
  CHECK(d.plainText(0).empty());
}

TEST_CASE("rango: copiar conserva estilos y bloques; pegar los reproduce") {
  Document d = sample();
  const Clip clip = d.copyRange({1, 5}, {3, 3});  // "mundo cruel." + "- uno" + "- dos" parcial
  CHECK(clip.blocks.size() == 3);
  CHECK(clip.plain == "mundo cruel.\nuno\ndos");

  Document target = Document::parse("Inicio.\n\nFin.");
  const DocPos at = target.pasteClip({0, 3}, clip);  // "Ini|cio."
  const std::string out = target.serialize();
  CHECK(out.find("Ini**mundo** cruel.") != std::string::npos);
  CHECK(out.find("- uno") != std::string::npos);
  CHECK(out.find("- dos") != std::string::npos);
  CHECK(out.find("cio.") != std::string::npos);
  CHECK(at.block == 2);
}

TEST_CASE("rango: copiar texto plano separa los bloques con saltos de linea") {
  Document d = sample();
  const Clip clip = d.copyRange({1, 0}, {2, 3});
  CHECK(clip.plain == "Hola mundo cruel.\nuno");
}

TEST_CASE("rango: pegar una sola pieza de texto mantiene su formato en el lugar") {
  Document d = sample();
  const Clip clip = d.copyRange({1, 5}, {1, 10});  // "mundo" en negrita
  Document target = Document::parse("ab");
  const DocPos at = target.pasteClip({0, 1}, clip);
  CHECK(target.serialize() == "a**mundo**b");
  CHECK(at.idx == 6);
}

TEST_CASE("rango: negrita sobre varios bloques; si todo ya la tiene, la quita") {
  Document d = Document::parse("uno dos\n\ntres cuatro");
  CHECK(d.toggleRange({0, 4}, {1, 4}, kBold));
  CHECK(d.serialize() == "uno **dos**\n\n**tres** cuatro");
  CHECK(d.toggleRange({0, 4}, {1, 4}, kBold));
  CHECK(d.serialize() == "uno dos\n\ntres cuatro");
}

TEST_CASE("rango: convertir varios bloques de texto a lista") {
  Document d = Document::parse("uno\n\ndos\n\ntres");
  d.convertRange(0, 2, BlockType::ListItem);
  CHECK(d.serialize() == "- uno\n- dos\n- tres");
}

TEST_CASE("rango: bloques especiales dentro del rango se borran enteros") {
  Document d = Document::parse("antes\n\n```\ncodigo\n```\n\ndespues");
  const DocPos c = d.deleteRange({0, 2}, {2, 3});
  CHECK(d.blocks.size() == 1);
  CHECK(d.serialize() == "anpues");
  CHECK(c.block == 0);
  CHECK(c.idx == 2);
}
