#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace dw {

// Preferencias del usuario (no son datos de campaña): <datos de usuario>/settings.json
struct Settings {
  std::string lastProject;
  std::vector<std::string> recent;
  std::string theme = "oscuro";   // oscuro | claro | pergamino
  std::string language = "auto";  // auto (idioma del sistema) | es | en
  float uiScale = 1.0f;           // multiplicador adicional sobre el DPI
  std::string pdfTemplate;        // plantilla typst opcional para exportar PDF
  std::map<std::string, std::string> shortcuts;  // acción -> "Ctrl+Shift+K"

  static Settings load();
  void save() const;
  // Variantes con ruta explícita (tests y herramientas): no tocan la carpeta de datos del usuario.
  static Settings loadFrom(const std::filesystem::path& file);
  bool saveTo(const std::filesystem::path& file) const;
  void addRecent(const std::string& path);
  static const std::map<std::string, std::string>& defaultShortcuts();
  std::string shortcut(const std::string& action) const;
};

}  // namespace dw
