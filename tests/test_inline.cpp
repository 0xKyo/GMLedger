#include <doctest/doctest.h>

#include <random>
#include <string>

#include "doc/Inline.h"

using namespace dw::doc;

namespace {
std::string rt(const std::string& md) { return Inline::parse(md).serialize(); }
}  // namespace

TEST_CASE("inline: el Markdown habitual hace ida y vuelta exacta") {
  for (const char* md : {"Hola mundo", "Hola **mundo** y *cursiva*", "`código` y texto", "ver [[Durgak]] ahora",
                         "ver [[Durgak|el herrero]] ya", "un [enlace](http://x.y/z) más", "![foto](assets/x.png) debajo",
                         "***ambas*** cosas", "**negrita con [[Link]] dentro**", "ñandú áéíóú ¿qué?", "snake_case no es cursiva",
                         "[[Ana#Historia]] con ancla", ""}) {
    CHECK_MESSAGE(rt(md) == md, md);
  }
}

TEST_CASE("inline: se normaliza lo equivalente y se escapa lo literal") {
  CHECK(rt("**a** **b**") == "**a** **b**");           // los espacios quedan fuera de los marcadores
  CHECK(rt("** hola **") == " **hola** ");              // espacios movidos fuera
  CHECK(rt("_hola mundo_") == "*hola mundo_*");  // igual que el renderizador: el "_" final pegado a una letra no cierra; se cierra al terminar
  CHECK(rt("a \\* b") == "a \\* b");                   // asterisco literal
  CHECK(rt("[[Durgak|Durgak]]") == "[[Durgak]]");       // alias igual al destino
  CHECK(rt("sin cerrar [[ roto") == "sin cerrar \\[[ roto");  // "[[" sin cerrar se conserva como texto
  // cambios parciales de estilo no generan marcadores ambiguos
  CHECK(rt("***a** b*") == "***a** b*");
  CHECK(Inline::parse(rt("***a** b* **c**")).plain() == "a b c");
  CHECK(Inline::parse("a * b").plain() == "a  b");      // un asterisco suelto alterna cursiva (igual que el renderizador)
}

TEST_CASE("inline: texto que parecería estructura de bloque se escapa al inicio") {
  Inline h = Inline::parse("\\# no es título");
  CHECK(h.plain() == "# no es título");
  CHECK(h.serialize(true) == "\\# no es título");
  CHECK(Inline::parse("\\- no es lista").serialize(true) == "\\- no es lista");
  CHECK(Inline::parse("1\\. no es lista").serialize(true) == "\\1. no es lista");  // se escapa el primer carácter
  CHECK(Inline::parse("hola").serialize(true) == "hola");
  CHECK(Inline::parse("2024 fue un año").serialize(true) == "2024 fue un año");
}

TEST_CASE("inline: edición de caracteres y estilos") {
  Inline t = Inline::parse("hola mundo");
  t.toggle(0, 4, kBold);
  CHECK(t.serialize() == "**hola** mundo");
  t.toggle(0, 4, kBold);  // quitar
  CHECK(t.serialize() == "hola mundo");
  t.toggle(5, 10, kItalic);
  t.insertText(10, "!", t.flagsFor(10));  // hereda la cursiva del carácter anterior
  CHECK(t.serialize() == "hola *mundo!*");
  t.erase(0, 5);
  CHECK(t.serialize() == "*mundo!*");
  CHECK(t.plain() == "mundo!");

  // negrita sobre un rango que ya tiene negrita parcial: se completa (los espacios no cuentan)
  Inline p = Inline::parse("**uno** dos");
  p.toggle(0, 7, kBold);
  CHECK(p.serialize() == "**uno dos**");

  // código no se mezcla con otros estilos
  Inline c = Inline::parse("a **b** c");
  c.toggle(2, 3, kCode);
  CHECK(c.serialize() == "a `b` c");

  // insertar justo después de un tramo de código no continúa el código
  Inline k = Inline::parse("`x`");
  CHECK((k.flagsFor(1) & kCode) == 0);
  k.insertText(1, "y", k.flagsFor(1));
  CHECK(k.serialize() == "`x`y");
  // pero dentro del tramo sí
  Inline m = Inline::parse("`xz`");
  CHECK((m.flagsFor(1) & kCode) != 0);
}

TEST_CASE("inline: enlaces [[ ]]") {
  Inline t = Inline::parse("ver ");
  std::size_t caret = 4;
  t.insertText(caret, "[[Dur", 0);
  caret += 5;
  std::size_t start = 0;
  std::string q;
  REQUIRE(t.wikiQuery(caret, start, q));
  CHECK(start == 6);
  CHECK(q == "Dur");
  t.replaceWithLink(start - 2, caret, "Durgak", "Durgak");
  CHECK(t.serialize() == "ver [[Durgak]]");

  // escribir a mano "[[Beto]]" lo convierte al cerrar con "]]"
  Inline u;
  u.insertText(0, "[[Beto]]", 0);
  std::size_t c2 = u.size();
  CHECK(u.completeWiki(c2));
  CHECK(u.serialize() == "[[Beto]]");
  CHECK(u.size() == 4);
  CHECK(c2 == 4);
  // etiqueta distinta con barra
  Inline v;
  v.insertText(0, "[[Ana|la jefa]]", 0);
  std::size_t c3 = v.size();
  CHECK(v.completeWiki(c3));
  CHECK(v.serialize() == "[[Ana|la jefa]]");
  // sin "[[" no hay consulta ni conversión
  std::size_t c4 = 0;
  CHECK_FALSE(Inline::parse("hola ]]").completeWiki(c4));
  CHECK_FALSE(Inline::parse("hola [[x]] y").wikiQuery(12, start, q));
}

TEST_CASE("inline: clic -> carácter por conteo de no espacios") {
  const Inline t = Inline::parse("ab **cd** ef");
  CHECK(t.indexForNonSpace(0) == 0);
  CHECK(t.indexForNonSpace(2) == 3);   // la 'c' (el espacio no cuenta)
  CHECK(t.indexForNonSpace(99) == t.size());
}

TEST_CASE("propiedad: parse(serialize(m)) == m con modelos aleatorios") {
  std::mt19937 rng(4242);
  static const char* words[] = {"hola", "Dûrgak", "ñandú", "a*b", "x_y", "snake_case", "[corchetes]", "100%", "\\", "`",
                                "[[", "]]", "!", "(", ")", "#", "- ", "> ", "1. ", "http://x.y"};
  for (int it = 0; it < 3000; ++it) {
    Inline m;
    const int n = 1 + static_cast<int>(rng() % 8);
    for (int k = 0; k < n; ++k) {
      std::string w = words[rng() % (sizeof words / sizeof words[0])];
      if (rng() % 3) w += ' ';
      std::uint8_t fl = static_cast<std::uint8_t>(rng() % 4);          // negrita/cursiva
      if (rng() % 7 == 0) fl = kCode;
      int link = -1;
      if (rng() % 6 == 0 && w.find_first_of("[]|") == std::string::npos && w.back() != ' ') {
        link = m.addLink(LinkInfo::Kind::Wiki, w);
        fl &= static_cast<std::uint8_t>(~kCode);
      }
      if (fl & kCode) {
        // el código no admite acentos graves ni espacios en los bordes ambiguos: se omiten tramos así
        if (w.find('`') != std::string::npos) continue;
      }
      m.insertText(m.size(), w, fl, link);
    }
    const std::string s = m.serialize(true);
    const Inline back = Inline::parse(s);
    INFO("iteración " << it << ": " << s);
    // el texto visible nunca cambia, ni con escapes
    REQUIRE(back.plain() == m.plain());
    // y el estilo/enlaces tampoco (salvo espacios, que no llevan estilo visible al quedar fuera de los marcadores)
    REQUIRE(back.serialize(true) == s);
  }
}
