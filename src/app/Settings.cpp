#include "app/Settings.h"

#include <algorithm>

#include "core/Json.h"
#include "store/Store.h"
#include "util/Log.h"
#include "util/Paths.h"

namespace dw {

namespace fs = std::filesystem;

const std::map<std::string, std::string>& Settings::defaultShortcuts() {
  static const std::map<std::string, std::string> d = {
      {"save", "Ctrl+S"},          {"undo", "Ctrl+Z"},         {"redo", "Ctrl+Y"},
      {"palette", "Ctrl+K"},       {"new_entity", "Ctrl+N"},   {"back", "Ctrl+Left"},
      {"forward", "Ctrl+Right"},    {"toggle_preview", "Ctrl+E"}, {"fit_map", "F"},
  };
  return d;
}

std::string Settings::shortcut(const std::string& action) const {
  if (const auto it = shortcuts.find(action); it != shortcuts.end() && !it->second.empty()) return it->second;
  const auto& d = defaultShortcuts();
  const auto it = d.find(action);
  return it == d.end() ? std::string{} : it->second;
}

Settings Settings::load() { return loadFrom(paths::userDataDir() / "settings.json"); }

Settings Settings::loadFrom(const fs::path& file) {
  Settings s;
  const auto txt = Store::readText(file);
  if (!txt) return s;
  try {
    const Json j = Json::parse(*txt);
    auto str = [&](const char* k, std::string& out) {
      if (j.contains(k) && j[k].is_string()) out = j[k].get<std::string>();
    };
    str("last_project", s.lastProject);
    str("theme", s.theme);
    str("language", s.language);
    str("pdf_template", s.pdfTemplate);
    if (j.contains("ui_scale") && j["ui_scale"].is_number()) s.uiScale = std::clamp(j["ui_scale"].get<float>(), 0.5f, 3.0f);
    if (j.contains("recent") && j["recent"].is_array())
      for (const auto& r : j["recent"])
        if (r.is_string()) s.recent.push_back(r.get<std::string>());
    if (j.contains("shortcuts") && j["shortcuts"].is_object())
      for (const auto& [k, v] : j["shortcuts"].items())
        if (v.is_string()) s.shortcuts[k] = v.get<std::string>();
  } catch (const std::exception& e) {
    logger::warn("settings.json inválido: {}", e.what());
  }
  return s;
}

void Settings::save() const {
  if (!saveTo(paths::userDataDir() / "settings.json")) logger::warn("No se pudo guardar settings.json");
}

bool Settings::saveTo(const fs::path& file) const {
  Json j = Json::object();
  j["last_project"] = lastProject;
  j["recent"] = recent;
  j["theme"] = theme;
  j["language"] = language;
  j["ui_scale"] = uiScale;
  j["pdf_template"] = pdfTemplate;
  Json sc = Json::object();
  for (const auto& [k, v] : shortcuts) sc[k] = v;
  j["shortcuts"] = sc;
  std::string err;
  if (!Store::writeAtomic(file, j.dump(2) + "\n", err)) {
    logger::warn("No se pudo guardar {}: {}", paths::toUtf8(file), err);
    return false;
  }
  return true;
}

void Settings::addRecent(const std::string& path) {
  recent.erase(std::remove(recent.begin(), recent.end(), path), recent.end());
  recent.insert(recent.begin(), path);
  if (recent.size() > 8) recent.resize(8);
  lastProject = path;
}

}  // namespace dw
