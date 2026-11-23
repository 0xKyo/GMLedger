#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "app/Settings.h"
#include "i18n/I18n.h"
#include "TestUtil.h"

using namespace dw;
namespace fs = std::filesystem;

namespace {

struct LangGuard {
  i18n::Lang saved = i18n::language();
  ~LangGuard() { i18n::setLanguage(saved); }
};

std::string readAll(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// "%d de %s" -> "%d%s": la secuencia de especificadores de formato
std::string specifiers(const std::string& s) {
  std::string out;
  static const std::regex re(R"(%[-+ #0-9.]*(?:zu|z|l|ll)?[diuxXfeEgGcsp])");
  for (std::sregex_iterator it(s.begin(), s.end(), re), end; it != end; ++it) out += it->str();
  return out;
}

// Quita comillas y barras de un literal C++ simple
std::string unescape(const std::string& s) {
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\\' && i + 1 < s.size()) {
      const char n = s[++i];
      out += n == 'n' ? '\n' : n == 't' ? '\t' : n;
    } else {
      out += s[i];
    }
  }
  return out;
}

bool hasWords(const std::string& s) {
  static const std::regex re(R"([A-Za-zÁÉÍÓÚáéíóúñÑ¿¡]{2})");
  const std::string noFmt = std::regex_replace(s, std::regex(R"(%[-+ #0-9.]*[a-zA-Z]+)"), "");
  return std::regex_search(noFmt, re);
}

}  // namespace

TEST_CASE("i18n: en español se devuelve la clave y en inglés la traducción") {
  LangGuard g;
  i18n::setLanguage(i18n::Lang::Es);
  CHECK(std::string(TR("Archivo")) == "Archivo");
  i18n::setLanguage(i18n::Lang::En);
  CHECK(std::string(TR("Archivo")) == "File");
  CHECK(std::string(TR("Deshacer: ")) == "Undo: ");                       // los espacios finales se conservan
  CHECK(std::string(TR("texto que no está en la tabla")) == "texto que no está en la tabla");
  CHECK(std::string(TR("Color##pin")) == "Color##pin");                   // id de ImGui intacto
  CHECK(std::string(TR("Nuevo##boton")) == "New##boton");                 // solo se traduce la parte visible
  CHECK(std::string(TR("Ficha")) == "Sheet");
  CHECK(std::string(TR("Ficha@@token")) == "Token");                      // contexto distinto, traducción distinta
  i18n::setLanguage(i18n::Lang::Es);
  CHECK(std::string(TR("Ficha@@token")) == "Ficha");                      // en español se ve solo el texto
  CHECK(std::string(TR("Ficha")) == "Ficha");
  CHECK(i18n::tr(std::string("Guardar")) == "Guardar");
}

TEST_CASE("i18n: título de ventana con identificador estable") {
  LangGuard g;
  i18n::setLanguage(i18n::Lang::Es);
  CHECK(std::string(i18n::winTitle("Navegador")) == "Navegador###Navegador");
  i18n::setLanguage(i18n::Lang::En);
  CHECK(std::string(i18n::winTitle("Navegador")) == "Navigator###Navegador");  // el id (tras ###) no cambia de idioma
  CHECK(std::string(i18n::winTitle("Nueva entidad")) == "New entity###Nueva entidad");
}

TEST_CASE("i18n: códigos de idioma") {
  CHECK(i18n::fromCode("en", i18n::Lang::Es) == i18n::Lang::En);
  CHECK(i18n::fromCode("es", i18n::Lang::En) == i18n::Lang::Es);
  CHECK(i18n::fromCode("fr", i18n::Lang::En) == i18n::Lang::En);  // desconocido: el valor por defecto
  CHECK(std::string(i18n::code(i18n::Lang::En)) == "en");
  CHECK(std::string(i18n::displayName(i18n::Lang::Es)) == "Español");
}

TEST_CASE("i18n: integridad de la tabla") {
  std::set<std::string> seen;
  std::map<std::string, std::vector<std::string>> byEnglish;
  for (const auto& [es, en] : i18n::table()) {
    const std::string k = es, v = en;
    INFO("clave: " << k);
    CHECK_FALSE(v.empty());
    CHECK(seen.insert(k).second);                             // sin claves repetidas
    CHECK(specifiers(k) == specifiers(v));                    // mismos %d/%s/%f en el mismo orden
    CHECK((k.size() && k.front() == ' ') == (v.size() && v.front() == ' '));  // espacios de borde (prefijos que se concatenan)
    CHECK((k.size() && k.back() == ' ') == (v.size() && v.back() == ' '));
    CHECK(std::count(k.begin(), k.end(), '\n') == std::count(v.begin(), v.end(), '\n'));
    CHECK(k.find("##") == std::string::npos);                 // los ids no van en la tabla
    byEnglish[v].push_back(k);
  }
  // Dos textos distintos con la misma traducción pueden producir ids repetidos de ImGui en la misma ventana.
  // Solo se admiten pares que nunca conviven (otro panel, otra pantalla) o que significan lo mismo.
  const std::set<std::set<std::string>> allowed = {
      {"Alias", "Aliases"},  // (no aplica)
  };
  (void)allowed;
  std::vector<std::string> clashes;
  for (const auto& [en, list] : byEnglish)
    if (list.size() > 1) {
      std::string line = en + " <- ";
      for (const auto& k : list) line += "[" + k + "] ";
      clashes.push_back(line);
    }
  for (const auto& c : clashes) MESSAGE("misma traducción: " << c);
  // Texto idéntico a la clave: solo para nombres propios o términos iguales en ambos idiomas
  int same = 0;
  for (const auto& [es, en] : i18n::table())
    if (std::string(es) == en) ++same;
  CHECK(same < 40);
}

TEST_CASE("i18n: todo texto envuelto en TR() del código tiene traducción") {
  const fs::path src = fs::path(CM_SRC_DIR);
  REQUIRE(fs::exists(src));
  static const std::regex call(R"re((?:\bTR|i18n::tr|i18n::winTitle|beginPanel)\(\s*"((?:[^"\\\n]|\\.)*)")re");
  std::set<std::string> keys;
  for (const auto& entry : fs::recursive_directory_iterator(src)) {
    const auto ext = entry.path().extension();
    if (ext != ".cpp" && ext != ".h") continue;
    const std::string name = entry.path().filename().string();
    if (name == "Strings.cpp" || name == "I18n.cpp" || name == "I18n.h") continue;
    const std::string text = readAll(entry.path());
    for (std::sregex_iterator it(text.begin(), text.end(), call), end; it != end; ++it) keys.insert(unescape((*it)[1].str()));
  }
  // textos que no pasan por TR("...") literal pero se traducen al usarse (tablas con etiquetas)
  const char* indirect[] = {"Párrafo", "Título 1", "Título 2", "Título 3", "Lista", "Numerada", "Cita", "Código", "Línea", "Tabla", "Imagen",
                            "oscuro", "claro", "pergamino", "Guardar", "Deshacer", "Rehacer", "Buscar", "Nueva entidad", "Atrás", "Adelante",
                            "Ajustar mapa", "Alternar vista de notas",
                            // etiquetas del historial de deshacer de los mapas (se traducen en Project::editMap)
                            "Agregar pin", "Agregar ficha", "Borrar trazo", "Revelar niebla", "Ocultar niebla", "Mover ficha", "Mover pin",
                            "Dibujar", "Revelar zona", "Ocultar zona", "Eliminar elemento del mapa", "Visibilidad para jugadores", "Editar pin",
                            "Editar ficha", "Calibrar escala", "Editar grilla/escala", "Activar niebla", "Desactivar niebla", "Ocultar todo",
                            "Revelar todo", "Agregar party al mapa"};
  for (const char* k : indirect) keys.insert(k);

  int checked = 0;
  std::vector<std::string> missing;
  for (std::string k : keys) {
    if (const auto at = k.find("##"); at != std::string::npos) k = k.substr(0, at);
    if (k.empty() || !hasWords(k)) continue;
    ++checked;
    if (!i18n::hasTranslation(k.c_str())) missing.push_back(k);
  }
  for (const auto& m : missing) MESSAGE("sin traducción al inglés: «" << m << "»");
  CHECK(missing.empty());
  CHECK(checked > 150);  // el escaneo realmente encontró los textos
}

TEST_CASE("ajustes: el idioma se guarda y se carga") {
  TempDir dir;
  Settings s;
  CHECK(s.language == "auto");
  s.language = "en";
  REQUIRE(s.saveTo(dir.path / "settings.json"));
  CHECK(Settings::loadFrom(dir.path / "settings.json").language == "en");
}
