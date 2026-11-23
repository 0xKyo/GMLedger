#pragma once
#include <string>
#include <string_view>
#include <vector>

// Utilidades de texto UTF-8 (sin dependencias de plataforma).
namespace dw::text {

// Minúsculas + sin diacríticos (Latin-1 y Latin Extendido-A); el resto de caracteres se conserva tal cual.
// Se usa para comparar nombres, resolver [[links]] y buscar.
std::string foldAscii(std::string_view utf8);

// "Karak-Zul, la Ciudad" -> "karak-zul-la-ciudad". Vacío -> "sin-nombre".
std::string slugify(std::string_view utf8);

// n dígitos hexadecimales aleatorios.
std::string randomHex(std::size_t digits);

// "20261117-102251" (hora local)
std::string timestampCompact();

std::string_view trim(std::string_view s);
bool startsWith(std::string_view s, std::string_view prefix);

// Parte un texto ya normalizado (foldAscii) en palabras alfanuméricas.
std::vector<std::string> tokenize(std::string_view folded);

}  // namespace dw::text
