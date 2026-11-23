#pragma once
#include <filesystem>
#include <string>
#include <string_view>

// Rutas: internamente siempre std::filesystem::path; hacia/desde texto siempre UTF-8.
namespace dw::paths {

std::filesystem::path fromUtf8(std::string_view utf8);
std::string toUtf8(const std::filesystem::path& path);
// Igual que toUtf8 pero con '/' como separador (para rutas relativas guardadas en archivos).
std::string toGenericUtf8(const std::filesystem::path& path);

// Carpeta de datos por usuario (preferencias locales, no datos de campaña).
// Windows: %APPDATA%\GMLedger\gml\   Linux: ~/.local/share/GMLedger/gml/
std::filesystem::path userDataDir();
// Redirige el directorio de datos de usuario (pruebas automáticas: no tocar los ajustes reales).
void setUserDataDirOverride(const std::filesystem::path& dir);

}  // namespace dw::paths
