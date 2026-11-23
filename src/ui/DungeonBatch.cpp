#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

#include "map/Dungeon.h"
#include "map/MapDoc.h"
#include "ui/DungeonRender.h"
#include "util/Paths.h"
#include "util/Text.h"

// Modo por línea de comandos:  gml --gen-dungeons <especificaciones.json> <raíz del mundo> [--only <ficha>] [--force]
// Para cada mazmorra de las especificaciones genera el plano, lo dibuja en <raíz>/assets/dungeons/<ficha>.png, escribe el mapa
// (<raíz>/maps/<ficha>.md + .map.json) y deja el plano y la leyenda de salas en la ficha del lugar (<raíz>/locations/<ficha>.md).
namespace dw {

namespace {

namespace fs = std::filesystem;

std::string readAll(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
bool writeAll(const fs::path& p, const std::string& s) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  std::ofstream f(p, std::ios::binary);
  if (!f) return false;
  f << s;
  return static_cast<bool>(f);
}

std::string frontmatterValue(const std::string& md, const std::string& key) {
  const std::string k = "\n" + key + ":";
  const auto p = md.find(k);
  if (p == std::string::npos || p > md.find("\n---", 4)) return {};
  auto e = md.find('\n', p + 1);
  std::string v = md.substr(p + k.size(), e - p - k.size());
  while (!v.empty() && (v.front() == ' ')) v.erase(v.begin());
  while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
  if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
  return v;
}

std::string legend(const DungeonSpec& spec, const DungeonPlan& plan, const std::string& slug, const std::string& mapName) {
  const DungeonTheme& th = dungeonTheme(spec.theme);
  std::ostringstream o;
  o << "<!-- plano:inicio -->\n## Plano de la mazmorra\n\n![Plano: " << spec.name << "](assets/dungeons/" << slug << ".png)\n\n";
  o << "Mapa con fichas y niebla: [[" << mapName << "]] · tema " << th.label << " · semilla " << plan.usedSeed
    << " · cada casilla mide 1,5 m. Las fichas de enemigos están ocultas para los jugadores.\n\n";
  o << "| # | Sala | Qué hay |\n|---|---|---|\n";
  for (std::size_t i = 0; i < spec.rooms.size(); ++i) {
    const DungeonRoomSpec& r = spec.rooms[i];
    std::string what = r.note;
    if (!r.foes.empty()) {
      std::string f;
      for (const auto& x : r.foes) f += (f.empty() ? "" : ", ") + x;
      what += (what.empty() ? "" : " ") + std::string("*Enemigos:* ") + f + ".";
    }
    o << "| " << (i + 1) << " | " << r.name << " | " << what << " |\n";
  }
  o << "<!-- plano:fin -->\n";
  return o.str();
}

void updateLocation(const fs::path& file, const std::string& block) {
  std::string md = readAll(file);
  if (md.empty()) return;
  const auto a = md.find("<!-- plano:inicio -->");
  const auto bEnd = md.find("<!-- plano:fin -->");
  if (a != std::string::npos && bEnd != std::string::npos) {
    md.replace(a, bEnd + std::string("<!-- plano:fin -->\n").size() - a, block);
  } else {
    // antes del primer «## » del cuerpo (después del frontmatter)
    const auto fm = md.find("\n---", 4);
    auto h2 = md.find("\n## ", fm == std::string::npos ? 0 : fm);
    if (h2 == std::string::npos) md += "\n" + block;
    else md.insert(h2 + 1, block + "\n");
  }
  writeAll(file, md);
}

}  // namespace

int runDungeonBatch(int argc, char** argv) {
  std::string specPath, rootArg, only;
  bool force = false;
  for (int i = 2; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--only" && i + 1 < argc) only = argv[++i];
    else if (a == "--force") force = true;
    else if (specPath.empty()) specPath = a;
    else if (rootArg.empty()) rootArg = a;
  }
  if (specPath.empty() || rootArg.empty()) {
    std::cerr << "uso: gml --gen-dungeons <especificaciones.json> <raíz del mundo> [--only <ficha>] [--force]\n";
    return 2;
  }
  const fs::path root = paths::fromUtf8(rootArg);
  Json all;
  try {
    all = Json::parse(readAll(paths::fromUtf8(specPath)));
  } catch (const std::exception& ex) {
    std::cerr << "JSON inválido: " << ex.what() << "\n";
    return 2;
  }
  int bad = 0;
  for (const Json& entry : all.value("dungeons", Json::array())) {
    const std::string slug = entry.value("location", std::string());
    if (slug.empty() || (!only.empty() && only != slug)) continue;
    DungeonSpec spec = DungeonSpec::fromJson(entry);
    if (spec.name.empty()) spec.name = entry.value("title", slug);
    const DungeonPlan plan = generateDungeon(spec);
    if (!plan.ok) {
      std::cerr << slug << ": no se pudo generar el plano\n";
      ++bad;
      continue;
    }
    // un plano retocado a mano (editor de mazmorras) no se pisa salvo con --force
    if (!force) {
      try {
        const Json old = Json::parse(readAll(root / "maps" / (slug + ".map.json")));
        if (old.contains("dungeon") && old["dungeon"].contains("plan") && old["dungeon"]["plan"] != dungeonPlanToJson(plan)) {
          std::cout << slug << ": tiene ediciones a mano, se deja como está (--force para regenerarlo)\n";
          continue;
        }
      } catch (const std::exception&) {
      }
    }
    DungeonImage img;
    std::string err;
    if (!renderDungeon(plan, spec, dungeonTilesDir(root), img, err)) {
      std::cerr << slug << ": " << err << "\n";
      ++bad;
      continue;
    }
    const std::string rel = "assets/dungeons/" + slug + ".png";
    if (!writeDungeonPng(root / rel, img)) {
      std::cerr << slug << ": no se pudo escribir " << rel << "\n";
      ++bad;
      continue;
    }
    const std::string mapName = "Mapa: " + spec.name;
    const fs::path mdPath = root / "maps" / (slug + ".md");
    std::string id = frontmatterValue(readAll(mdPath), "id");
    if (id.empty()) {
      unsigned h = 2166136261u;
      for (char c : slug) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
      char buf[8];
      std::snprintf(buf, sizeof buf, "%04x", h & 0xFFFF);
      id = "mapa-" + slug + "-" + buf;
    }
    const MapDoc doc = dungeonMapDoc(spec, plan, rel);
    writeAll(root / "maps" / (slug + ".map.json"), doc.toJson().dump(1));
    const DungeonTheme& th = dungeonTheme(spec.theme);
    std::ostringstream md;
    md << "---\nid: " << id << "\ntype: map\nname: \"" << mapName << "\"\nsummary: \"Plano generado de " << spec.name << " (" << plan.rooms.size()
       << " salas, tema " << th.label << ", semilla " << plan.usedSeed << ").\"\ntags: [mapa, mazmorra]\nportrait: " << rel << "\nfields:\n  map_data: \"maps/" << slug
       << ".map.json\"\n---\n\n# " << mapName << "\n\nPlano de [[" << spec.name << "]] hecho con el generador de mazmorras. Se puede regenerar desde el inspector del mapa.\n\n";
    writeAll(mdPath, md.str());
    updateLocation(root / "locations" / (slug + ".md"), legend(spec, plan, slug, mapName));
    std::cout << slug << ": " << plan.cols << "x" << plan.rows << " celdas, " << plan.rooms.size() << " salas, semilla " << plan.usedSeed << "\n";
  }
  return bad == 0 ? 0 : 1;
}

}  // namespace dw
