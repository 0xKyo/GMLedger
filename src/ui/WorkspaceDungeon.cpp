#include <algorithm>
#include <chrono>
#include <filesystem>

#include "i18n/I18n.h"
#include "imgui.h"
#include "map/Dungeon.h"
#include "map/MapDoc.h"
#include "misc/cpp/imgui_stdlib.h"
#include "ui/DungeonRender.h"
#include "ui/ImageCache.h"
#include "ui/Workspace.h"
#include "util/Paths.h"
#include "util/Text.h"

namespace dw {

namespace {

// El plano editable del mapa; si todavía no se guardó (mapas anteriores al editor), sale de la descripción, que lo reproduce igual.
DungeonPlan planOf(const MapDoc& doc) {
  if (doc.dungeon.is_object() && doc.dungeon.contains("plan")) {
    DungeonPlan p = dungeonPlanFromJson(doc.dungeon["plan"]);
    if (p.ok) return p;
  }
  return generateDungeon(DungeonSpec::fromJson(doc.dungeon));
}

struct FloorChoice {
  DFloor f;
  const char* label;
};
const FloorChoice kFloors[] = {{DFloor::Plain, "Suelo liso"}, {DFloor::Grid, "Baldosas"}, {DFloor::Center, "Baldosas con centro"}, {DFloor::Cracked, "Agrietado"},
                               {DFloor::Deco, "Decorado"},    {DFloor::Wood, "Madera"},   {DFloor::Water, "Agua"},                 {DFloor::Grass, "Pasto"}};
const char* const kObjects[] = {"barrel", "barrels", "barrels_stacked", "crate", "crate_small", "chest", "table", "chair", "bed", "bed_luxurious", "coffin", "campfire",
                                "cart", "carpet", "plants", "puddle", "tree", "dragon", "stairs_down", "stairs_down_detail", "trap", "trap_door", "trapdoor_round",
                                "trapdoor_square", "bridge", "bridge_end", "planks", "path", "path_crossing", "path_curve", "track", "track_cart", "track_crossing",
                                "track_curve", "arrow", "arrow_circle", "arrow_curve", "arrow_head"};

std::string tileRel(const std::string& name) { return "../Tiles/Dungeon/" + name + ".png"; }

// Genera el plano y lo dibuja en <raíz>/assets/dungeons/<slug>-<semilla>.png. Devuelve la ruta relativa ("" si falla; `err` dice por qué).
std::string renderToAssets(const std::filesystem::path& root, const DungeonSpec& spec, DungeonPlan& plan, std::string& err) {
  plan = generateDungeon(spec);
  if (!plan.ok) {
    err = i18n::tr("No se pudo generar el plano con esa descripción");
    return {};
  }
  DungeonImage img;
  if (!renderDungeon(plan, spec, dungeonTilesDir(root), img, err)) return {};
  const std::string rel = "assets/dungeons/" + text::slugify(spec.name) + "-" + std::to_string(plan.usedSeed) + ".png";
  if (!writeDungeonPng(root / paths::fromUtf8(rel), img)) {
    err = i18n::tr("No se pudo escribir ") + rel;
    return {};
  }
  return rel;
}

}  // namespace

void Workspace::drawDungeonGen() {
  ImGui::SetNextWindowSize(ImVec2(420, 300), ImGuiCond_FirstUseEver);
  if (!beginPanel("Generador de mazmorras", &showDungeonGen_)) {
    ImGui::End();
    return;
  }
  DungeonGenState& g = dungeonGen_;
  if (g.seed == 1) g.seed = static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count() % 100000);
  ImGui::TextWrapped("%s", TR("Crea un mapa de mazmorra con salas, pasillos, puertas y mobiliario según el tema."));
  ImGui::Separator();
  ImGui::SetNextItemWidth(-FLT_MIN);
  ImGui::InputTextWithHint("##dgname", TR("Nombre"), &g.name);
  const auto& themes = dungeonThemes();
  g.theme = std::clamp(g.theme, 0, static_cast<int>(themes.size()) - 1);
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (ImGui::BeginCombo("##dgtheme", TR(themes[static_cast<std::size_t>(g.theme)].label))) {
    for (std::size_t i = 0; i < themes.size(); ++i)
      if (ImGui::Selectable(TR(themes[i].label), static_cast<int>(i) == g.theme)) g.theme = static_cast<int>(i);
    ImGui::EndCombo();
  }
  ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 3.2f);
  ImGui::DragInt("##dgseed", &g.seed, 1.0f, 0, 999999, TR("Semilla %d"));
  ImGui::SameLine();
  if (ImGui::Button(TR("Dado##dg"))) g.seed = static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count() % 1000000);
  ImGui::SetNextItemWidth(-FLT_MIN);
  ImGui::SliderInt("##dgrooms", &g.rooms, 3, 16, TR("%d salas"));
  if (ImGui::Button(TR("Generar mapa"), ImVec2(-FLT_MIN, 0))) {
    const std::string name = text::trim(g.name).empty() ? std::string(TR("Mazmorra")) : std::string(text::trim(g.name));
    const DungeonSpec spec = randomDungeonSpec(name, themes[static_cast<std::size_t>(g.theme)].id, static_cast<std::uint32_t>(g.seed), g.rooms);
    DungeonPlan plan;
    std::string err;
    const std::string rel = renderToAssets(project_->root(), spec, plan, err);
    if (rel.empty()) {
      g.status = err;
      setStatus(err, true);
    } else {
      const std::string id = project_->createMap(TR("Mapa: ") + name, rel, plan.cols * kDungeonCellPx, plan.rows * kDungeonCellPx);
      project_->editMap(id, dungeonMapDoc(spec, plan, rel), "Generar mazmorra");
      open(id);
      mapView_.needFit = true;
      g.status = TR("Mapa creado: ") + name;
    }
  }
  if (!g.status.empty()) ImGui::TextDisabled("%s", g.status.c_str());
  ImGui::End();
}

void Workspace::regenerateDungeon(const std::string& mapId, std::uint32_t seed, bool keepTerrain) {
  const MapDoc* cur = project_ ? project_->mapDoc(mapId) : nullptr;
  if (!cur || !cur->dungeon.is_object()) return;
  DungeonSpec spec = DungeonSpec::fromJson(cur->dungeon);
  spec.seed = seed;
  if (!keepTerrain) spec.cols = spec.rows = 0;  // el terreno de trabajo se vuelve a calcular
  DungeonPlan plan;
  std::string err;
  const std::string rel = renderToAssets(project_->root(), spec, plan, err);
  if (rel.empty()) {
    setStatus(err, true);
    return;
  }
  const MapDoc fresh = dungeonMapDoc(spec, plan, rel);
  MapDoc after = *cur;
  after.image = rel;
  after.imageW = fresh.imageW;
  after.imageH = fresh.imageH;
  after.dungeon = fresh.dungeon;
  auto generated = [](const std::string& id) { return id.rfind("dg-", 0) == 0; };
  after.pins.erase(std::remove_if(after.pins.begin(), after.pins.end(), [&](const MapPin& p) { return generated(p.id); }), after.pins.end());
  after.tokens.erase(std::remove_if(after.tokens.begin(), after.tokens.end(), [&](const MapToken& t) { return generated(t.id); }), after.tokens.end());
  after.pins.insert(after.pins.begin(), fresh.pins.begin(), fresh.pins.end());
  after.tokens.insert(after.tokens.begin(), fresh.tokens.begin(), fresh.tokens.end());
  project_->editMap(mapId, std::move(after), "Regenerar mazmorra");
  mapView_.needFit = true;
  setStatus(TR("Mazmorra regenerada (semilla ") + std::to_string(plan.usedSeed) + ")");
}

// ------------------------------------------------------------------------------------------ editor de planos

bool Workspace::dungeonLiveSync(const std::string& mapId, const MapDoc& doc, bool player) {
  if (!doc.dungeon.is_object() || !doc.dungeon.contains("plan")) return false;
  const std::string dump = doc.dungeon["plan"].dump() + doc.dungeon.value("theme", std::string());
  const std::size_t h = std::hash<std::string>{}(dump);
  const bool sameMap = dgLive_.map == mapId;
  if (!sameMap || dgLive_.hash != h || dgLive_.tex == 0) {
    const DungeonPlan plan = dungeonPlanFromJson(doc.dungeon["plan"]);
    DungeonImage img;
    std::string err;
    if (!plan.ok || !renderDungeon(plan, DungeonSpec::fromJson(doc.dungeon), dungeonTilesDir(project_->root()), img, err)) return false;
    dgLive_.tex = ImageCache::uploadRgba(dgLive_.tex, img.w, img.h, img.rgba.data(), true);
    dgLive_.w = img.w;
    dgLive_.h = img.h;
    dgLive_.hash = h;
    if (!sameMap) dgLive_.pngHash = dgLive_.forceWrite ? 0 : h;  // al abrir el mapa se da por bueno el PNG que ya hay
    dgLive_.forceWrite = false;
    dgLive_.map = mapId;
  }
  // el PNG se escribe cuando termina la pincelada, no en cada casilla
  if (!player && dgLive_.pngHash != dgLive_.hash && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    const DungeonPlan plan = dungeonPlanFromJson(doc.dungeon["plan"]);
    DungeonImage img;
    std::string err;
    if (plan.ok && renderDungeon(plan, DungeonSpec::fromJson(doc.dungeon), dungeonTilesDir(project_->root()), img, err) &&
        writeDungeonPng(project_->root() / paths::fromUtf8(doc.image), img))
      images_.invalidate(doc.image);
    dgLive_.pngHash = dgLive_.hash;
  }
  return dgLive_.tex != 0;
}

bool Workspace::dungeonApplyTool(const std::string& mapId, int col, int row, float fx, float fy, bool clicked) {
  const MapDoc* docPtr = project_ ? project_->mapDoc(mapId) : nullptr;
  if (!docPtr || !docPtr->dungeon.is_object()) return false;
  MapViewState& v = mapView_;
  DungeonPlan plan = planOf(*docPtr);
  if (!plan.ok || !(col >= 0 && row >= 0 && col < plan.cols && row < plan.rows)) return false;
  using Mode = MapViewState::DgMode;
  const bool fill = v.tool == MapViewState::Tool::Fill;
  const int R = fill ? 0 : std::clamp(v.hexBrush, 0, 4);
  bool changed = false, seal = false;
  const char* label = "Editar plano";
  if (fill) {
    if (v.dgMode != Mode::Floor) return false;
    changed = dungeonFillFloor(plan, col, row, static_cast<DFloor>(v.dgFloor));
    seal = true;
    label = "Rellenar suelo";
  } else if (v.dgMode == Mode::Door) {
    if (!clicked) return false;  // una puerta por clic: arrastrar no las alterna sin parar
    const float dN = fy, dS = 1.0f - fy, dW = fx, dE = 1.0f - fx;
    const float m = std::min(std::min(dN, dS), std::min(dW, dE));
    changed = dungeonCycleDoor(plan, col, row, m == dN ? 0 : m == dE ? 1 : m == dS ? 2 : 3);
    seal = true;
    label = "Puerta";
  } else if (v.dgMode == Mode::Object) {
    changed = dungeonPlaceObj(plan, col, row, v.dgRot, v.dgObj);
    label = "Colocar objeto";
  } else {
    for (int dr = -R; dr <= R; ++dr)
      for (int dc = -R; dc <= R; ++dc) {
        const int c = col + dc, r = row + dr;
        if (v.dgMode == Mode::Floor) {
          if (v.dgNewRoom && v.dgStrokeZone < 0) v.dgStrokeZone = dungeonNewZone(plan);
          changed |= dungeonPaintFloor(plan, c, r, static_cast<DFloor>(v.dgFloor), v.dgNewRoom ? v.dgStrokeZone : -1);
        } else if (v.dgMode == Mode::Erase) {
          changed |= dungeonEraseCell(plan, c, r);
        } else {
          changed |= dungeonRemoveObjAt(plan, c, r);
        }
      }
    label = v.dgMode == Mode::Floor ? "Pintar suelo" : v.dgMode == Mode::Erase ? "Borrar suelo" : "Quitar objeto";
  }
  if (!changed) return false;
  if (!docPtr->dungeon.contains("plan")) dgLive_.forceWrite = true;
  MapDoc after = *docPtr;
  after.dungeon["plan"] = dungeonPlanToJson(plan);
  project_->editMap(mapId, std::move(after), label, seal ? std::string() : "dgpaint");
  if (seal) project_->sealMerge();
  else v.hexPainting = true;  // se sella al soltar el ratón, igual que una pincelada de terreno
  return true;
}

void Workspace::expandDungeon(const std::string& mapId, int left, int top, int right, int bottom) {
  const MapDoc* docPtr = project_ ? project_->mapDoc(mapId) : nullptr;
  if (!docPtr || !docPtr->dungeon.is_object()) return;
  DungeonPlan plan = planOf(*docPtr);
  if (!plan.ok) return;
  dungeonExpand(plan, left, top, right, bottom);
  MapDoc after = *docPtr;
  const float dx = static_cast<float>(left * kDungeonCellPx), dy = static_cast<float>(top * kDungeonCellPx);
  for (auto& p : after.pins) {
    p.x += dx;
    p.y += dy;
  }
  for (auto& t : after.tokens) {
    t.x += dx;
    t.y += dy;
  }
  for (auto& st : after.strokes)
    for (auto& pt : st.points) {
      pt[0] += dx;
      pt[1] += dy;
    }
  for (auto& op : after.fog.ops) {
    op.x += dx;
    op.y += dy;
  }
  after.imageW = plan.cols * kDungeonCellPx;
  after.imageH = plan.rows * kDungeonCellPx;
  after.dungeon["plan"] = dungeonPlanToJson(plan);
  project_->editMap(mapId, std::move(after), "Ampliar plano");
  project_->sealMerge();
}

void Workspace::drawDungeonPalette(const std::string& mapId, MapViewState& v) {
  using Mode = MapViewState::DgMode;
  using Tool = MapViewState::Tool;
  ImGui::SeparatorText(TR("Editar plano"));
  const struct {
    Mode m;
    const char* label;
  } modes[] = {{Mode::Floor, "Suelo"}, {Mode::Erase, "Borrar"}, {Mode::Door, "Puerta"}, {Mode::Object, "Objeto"}, {Mode::RemoveObject, "Quitar objeto"}};
  for (const auto& m : modes) {
    if (ImGui::RadioButton(TR(m.label), v.dgMode == m.m)) {
      v.dgMode = m.m;
      if (v.tool != Tool::Terrain && v.tool != Tool::Fill) v.tool = Tool::Terrain;
    }
  }
  const float sz = ImGui::GetFontSize() * 2.4f;
  const int perRow = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (sz + ImGui::GetStyle().ItemSpacing.x)));
  auto thumb = [&](const std::string& name, bool selected, const char* tip) {
    const Texture& t = images_.get(tileRel(name), 128);
    ImGui::PushID(name.c_str());
    bool clicked;
    if (t.ready()) clicked = ImGui::ImageButton("##t", static_cast<ImTextureID>(t.id), ImVec2(sz, sz));
    else clicked = ImGui::Button("?", ImVec2(sz, sz));
    if (selected) ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 255, 255, 255), 0, 0, 2.5f);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    ImGui::PopID();
    return clicked;
  };
  if (v.dgMode == Mode::Floor || v.dgMode == Mode::Erase) {
    ImGui::Checkbox(TR("Sala nueva (con muros)##dg"), &v.dgNewRoom);
    int i = 0;
    for (const auto& f : kFloors) {
      if (thumb(dungeonFloorTile(f.f), v.dgFloor == static_cast<int>(f.f) && v.dgMode == Mode::Floor, TR(f.label))) {
        v.dgFloor = static_cast<int>(f.f);
        v.dgMode = Mode::Floor;
        if (v.tool != Tool::Terrain && v.tool != Tool::Fill) v.tool = Tool::Terrain;
      }
      if (++i % perRow != 0) ImGui::SameLine();
    }
    if (i % perRow != 0) ImGui::NewLine();
  } else if (v.dgMode == Mode::Object) {
    ImGui::Text("%s", TR("Rotación"));
    ImGui::SameLine();
    if (ImGui::Button("<##dgrl")) v.dgRot = (v.dgRot + 3) % 4;
    ImGui::SameLine();
    ImGui::Text("%d°", v.dgRot * 90);
    ImGui::SameLine();
    if (ImGui::Button(">##dgrr")) v.dgRot = (v.dgRot + 1) % 4;
    int i = 0;
    for (const char* o : kObjects) {
      std::string tip = o;
      std::replace(tip.begin(), tip.end(), '_', ' ');
      if (thumb(o, v.dgObj == o, tip.c_str())) {
        v.dgObj = o;
        v.tool = Tool::Terrain;
      }
      if (++i % perRow != 0) ImGui::SameLine();
    }
    if (i % perRow != 0) ImGui::NewLine();
  } else if (v.dgMode == Mode::Door) {
    ImGui::TextWrapped("%s", TR("Clic en el borde entre dos zonas distintas: cerrada > abierta > vano > secreta > sin puerta."));
  }
  if (v.dgMode != Mode::Door && v.dgMode != Mode::Object) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderInt("##dgb", &v.hexBrush, 0, 4, TR("Pincel: radio %d"));
  }
  ImGui::TextDisabled("%s", TR("B pincel · G rellenar · [ ] rota · Ctrl+clic toma el tile"));

  ImGui::SeparatorText(TR("Ampliar el plano"));
  ImGui::SetNextItemWidth(-FLT_MIN);
  ImGui::SliderInt("##dgx", &v.dgExpand, 1, 16, TR("%d casillas"));
  const int n = v.dgExpand;
  if (ImGui::Button(TR("Arriba"))) expandDungeon(mapId, 0, n, 0, 0);
  ImGui::SameLine();
  if (ImGui::Button(TR("Abajo"))) expandDungeon(mapId, 0, 0, 0, n);
  ImGui::SameLine();
  if (ImGui::Button(TR("Izquierda"))) expandDungeon(mapId, n, 0, 0, 0);
  ImGui::SameLine();
  if (ImGui::Button(TR("Derecha"))) expandDungeon(mapId, 0, 0, n, 0);
}

}  // namespace dw
