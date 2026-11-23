#pragma once
#include <string>
#include <vector>

// Localización de la interfaz (español / inglés).
//
// Convención: el texto en ESPAÑOL del código es la clave. TR("Archivo") devuelve "Archivo" en español y "File" en
// inglés. Las traducciones viven en i18n/I18n.cpp (tabla es -> en). Una clave sin traducción se muestra tal cual y
// queda registrada: el test `i18n: ...` falla si se agrega texto de interfaz sin traducir.
namespace dw::i18n {

enum class Lang { Es, En };

void setLanguage(Lang lang);
Lang language();
const char* code(Lang lang);                // "es" | "en"
const char* displayName(Lang lang);         // "Español" | "English"
Lang fromCode(const std::string& code, Lang fallback);
Lang detectSystemLanguage();                // según el idioma del sistema; español si no es inglés

// Traduce una clave (texto en español). El puntero es válido durante toda la ejecución.
const char* tr(const char* es);
std::string tr(const std::string& es);
// Título de ventana/popup con identificador estable ("Traducción###Español")
const char* winTitle(const char* es);

// Para tests y herramientas
const std::vector<std::pair<const char*, const char*>>& table();
bool hasTranslation(const char* es);

}  // namespace dw::i18n

#define TR(s) (::dw::i18n::tr(s))
