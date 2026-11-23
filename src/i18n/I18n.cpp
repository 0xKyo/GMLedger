#include "i18n/I18n.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <list>
#include <mutex>
#include <string_view>
#include <unordered_map>

#include <SDL3/SDL_locale.h>
#include <SDL3/SDL_stdinc.h>

namespace dw::i18n {

namespace {

Lang g_lang = Lang::Es;

const std::unordered_map<std::string_view, const char*>& index() {
  static const std::unordered_map<std::string_view, const char*> map = [] {
    std::unordered_map<std::string_view, const char*> m;
    for (const auto& [es, en] : table()) m.emplace(es, en);
    return m;
  }();
  return map;
}

}  // namespace

void setLanguage(Lang lang) { g_lang = lang; }
Lang language() { return g_lang; }
const char* code(Lang lang) { return lang == Lang::En ? "en" : "es"; }
const char* displayName(Lang lang) { return lang == Lang::En ? "English" : "Español"; }

Lang fromCode(const std::string& c, Lang fallback) {
  if (c == "en") return Lang::En;
  if (c == "es") return Lang::Es;
  return fallback;
}

Lang detectSystemLanguage() {
  int count = 0;
  SDL_Locale** locales = SDL_GetPreferredLocales(&count);
  Lang result = Lang::Es;
  if (locales && count > 0 && locales[0] && locales[0]->language) {
    result = std::string_view(locales[0]->language) == "en" ? Lang::En : Lang::Es;
  }
  SDL_free(locales);
  return result;
}

bool hasTranslation(const char* es) { return index().find(es) != index().end(); }

const char* tr(const char* es) {
  if (!es) return es;
  // Clave con contexto "Texto@@contexto": el mismo texto en español puede traducirse distinto según el uso
  // (p. ej. "Ficha" = hoja de una entidad / "Ficha@@token" = ficha de un mapa). En español se muestra solo el texto.
  if (const char* at = std::strstr(es, "@@"); at && at != es) {
    static std::unordered_map<std::string, std::string> spanish;
    if (g_lang == Lang::Es) {
      const std::string key(es);
      if (const auto c = spanish.find(key); c != spanish.end()) return c->second.c_str();
      return spanish.emplace(key, std::string(es, static_cast<std::size_t>(at - es))).first->second.c_str();
    }
  }
  if (g_lang == Lang::Es) return es;
  const auto& m = index();
  if (const auto it = m.find(es); it != m.end()) return it->second;
  // "Texto##id": se traduce solo la parte visible y se conserva el identificador de ImGui
  if (const char* hash = std::strstr(es, "##"); hash && hash != es) {
    static std::unordered_map<std::string, std::string> cache;  // nodos estables: los punteros devueltos no se invalidan
    const std::string key(es);
    if (const auto c = cache.find(key); c != cache.end()) return c->second.c_str();
    const std::string visible(es, static_cast<std::size_t>(hash - es));
    const auto it = m.find(visible);
    const std::string out = (it == m.end() ? visible : std::string(it->second)) + hash;
    return cache.emplace(key, out).first->second.c_str();
  }
  // contexto sin traducción en inglés: se muestra el texto sin el sufijo
  if (const char* at = std::strstr(es, "@@"); at && at != es) {
    static std::unordered_map<std::string, std::string> stripped;
    const std::string key(es);
    if (const auto c = stripped.find(key); c != stripped.end()) return c->second.c_str();
    return stripped.emplace(key, std::string(es, static_cast<std::size_t>(at - es))).first->second.c_str();
  }
  return es;
}

// Título de ventana con identificador estable: "Traducción###Español". El identificador no cambia con el idioma, así
// que la disposición de paneles guardada y SetWindowFocus/OpenPopup siguen funcionando al cambiar de idioma.
const char* winTitle(const char* es) {
  static std::unordered_map<std::string, std::string> cache;
  const std::string key = std::string(g_lang == Lang::En ? "en:" : "es:") + es;
  if (const auto c = cache.find(key); c != cache.end()) return c->second.c_str();
  return cache.emplace(key, std::string(tr(es)) + "###" + es).first->second.c_str();
}

std::string tr(const std::string& es) { return tr(es.c_str()); }

}  // namespace dw::i18n
