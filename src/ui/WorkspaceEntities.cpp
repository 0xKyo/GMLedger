#include <SDL3/SDL.h>

#include <algorithm>

#include "imgui_internal.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "ui/Theme.h"
#include "ui/Workspace.h"
#include "util/Paths.h"
#include "util/Text.h"
#include "i18n/I18n.h"

namespace dw {

namespace {

std::string joinList(const std::vector<std::string>& v) {
  std::string out;
  for (std::size_t i = 0; i < v.size(); ++i) out += (i ? ", " : "") + v[i];
  return out;
}

std::vector<std::string> splitList(const std::string& s) {
  std::vector<std::string> out;
  std::size_t start = 0;
  while (start <= s.size()) {
    std::size_t comma = s.find(',', start);
    if (comma == std::string::npos) comma = s.size();
    const std::string t(text::trim(std::string_view(s).substr(start, comma - start)));
    if (!t.empty()) out.push_back(t);
    start = comma + 1;
  }
  return out;
}

std::string fieldString(const Json& fields, const std::string& key) {
  if (!fields.is_object() || !fields.contains(key)) return {};
  const Json& v = fields[key];
  if (v.is_string()) return v.get<std::string>();
  if (v.is_null()) return {};
  return v.dump();
}

ImU32 col(const ImVec4& v) { return ImGui::ColorConvertFloat4ToU32(v); }

}  // namespace

// ------------------------------------------------------------------------------------------ utilidades de UI

void Workspace::entityChip(const std::string& id) {
  const Entity* e = project_->index().find(id);
  if (!e) return;
  ImGui::PushID(id.c_str());
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float r = ImGui::GetFontSize() * 0.28f;
  ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + r + 1, p.y + ImGui::GetTextLineHeight() * 0.5f), r, theme::typeColor(e->type));
  ImGui::Dummy(ImVec2(r * 2 + 4, 1));
  ImGui::SameLine(0, 0);
  if (ImGui::Selectable(e->name.c_str(), false, ImGuiSelectableFlags_AllowOverlap, ImVec2(0, 0))) open(id);
  if (ImGui::IsItemHovered() && !e->summary.empty()) ImGui::SetTooltip("%s: %s", typeLabel(e->type).c_str(), e->summary.c_str());
  ImGui::PopID();
}

bool Workspace::entityPicker(const char* label, std::string& value, const std::string& typeFilter) {
  ImGui::PushID(label);
  const bool changed = ImGui::InputText(label, &value);
  const ImGuiID id = ImGui::GetItemID();
  const bool active = ImGui::IsItemActive();
  const ImVec2 pos(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y);
  const float w = ImGui::GetItemRectSize().x;
  bool picked = false;
  if (active || pickerHoverId_ == id) {
    std::vector<std::string> sugg;
    for (const auto& sid : project_->index().suggestIds(value, 24)) {
      const Entity* e = project_->index().find(sid);
      if (e && (typeFilter.empty() || e->type == typeFilter)) sugg.push_back(sid);
      if (sugg.size() >= 8) break;
    }
    if (!sugg.empty()) {
      ImGui::SetNextWindowPos(pos);
      ImGui::SetNextWindowSize(ImVec2(std::max(w, ImGui::GetFontSize() * 14), 0));
      const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoNav;
      bool hovered = false;
      if (ImGui::Begin(("##sug" + std::to_string(id)).c_str(), nullptr, flags)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        for (const auto& sid : sugg) {
          const Entity* e = project_->index().find(sid);
          ImGui::PushID(sid.c_str());
          ImGui::PushStyleColor(ImGuiCol_Text, theme::typeColor(e->type));
          ImGui::TextUnformatted(typeLabel(e->type).c_str());
          ImGui::PopStyleColor();
          ImGui::SameLine(ImGui::GetFontSize() * 6);
          ImGui::Selectable(e->name.c_str(), false, ImGuiSelectableFlags_AllowOverlap);
          if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            value = e->name;
            picked = true;
          }
          ImGui::PopID();
        }
        hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
      }
      ImGui::End();
      if (hovered) pickerHoverId_ = id;
      else if (pickerHoverId_ == id && !active) pickerHoverId_ = 0;
    }
    if (picked) pickerHoverId_ = 0;
  }
  ImGui::PopID();
  return changed || picked;
}

void Workspace::drawPortraitBlock(const Entity& e) {
  const float box = ImGui::GetFontSize() * 9;
  if (!e.portrait.empty()) {
    const Texture& t = images_.get(e.portrait, 256);
    if (t.ready()) {
      const float s = std::min(box / static_cast<float>(t.w), box / static_cast<float>(t.h));
      ImGui::Image(static_cast<ImTextureID>(t.id), ImVec2(static_cast<float>(t.w) * s, static_cast<float>(t.h) * s));
    } else if (t.failed) {
      ImGui::TextColored(theme::palette().linkBroken, TR("Imagen no encontrada:\n%s"), e.portrait.c_str());
    } else {
      ImGui::TextDisabled(TR("Cargando imagen…"));
    }
  }
  if (ImGui::Button(e.portrait.empty() ? TR("Agregar retrato…") : TR("Cambiar retrato…"))) requestImage(DialogPurpose::PickPortrait);
  if (!e.portrait.empty()) {
    ImGui::SameLine();
    if (ImGui::Button(TR("Quitar"))) {
      Entity d = e;
      d.portrait.clear();
      project_->editEntity(d);
      project_->sealMerge();
    }
  }
}

// ------------------------------------------------------------------------------------------ navegador

void Workspace::drawNavigator() {
  if (!beginPanel("Navegador", &showNavigator_)) {
    ImGui::End();
    return;
  }
  const Index& idx = project_->index();

  ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 4.5f);
  ImGui::InputTextWithHint("##filter", TR("Buscar…"), &nav_.filter);
  ImGui::SameLine();
  if (ImGui::Button(TR("+ Nueva"))) openCreatePopup_ = true;

  const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
  ImGui::SetNextItemWidth(half);
  const std::string typeLabelNow = nav_.type.empty() ? std::string(TR("Todos los tipos")) : typeLabel(nav_.type);
  if (ImGui::BeginCombo("##type", typeLabelNow.c_str())) {
    if (ImGui::Selectable(TR("Todos los tipos"), nav_.type.empty())) nav_.type.clear();
    for (const auto& t : entityTypes())
      if (!idx.idsByType(t.id).empty() && ImGui::Selectable(TR(t.label), nav_.type == t.id)) nav_.type = t.id;
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(half);
  if (ImGui::BeginCombo("##tag", nav_.tag.empty() ? TR("Todas las etiquetas") : nav_.tag.c_str())) {
    if (ImGui::Selectable(TR("Todas las etiquetas"), nav_.tag.empty())) nav_.tag.clear();
    for (const auto& t : idx.allTags())
      if (ImGui::Selectable(t.c_str(), nav_.tag == t)) nav_.tag = t;
    ImGui::EndCombo();
  }
  if (ImGui::SmallButton(TR("Colapsar todo"))) nav_.groupCmd = 1;
  ImGui::SameLine();
  if (ImGui::SmallButton(TR("Expandir todo"))) nav_.groupCmd = 2;
  ImGui::Separator();

  auto passes = [&](const Entity* e) {
    if (!e) return false;
    if (!nav_.type.empty() && e->type != nav_.type) return false;
    if (!nav_.tag.empty() && std::find(e->tags.begin(), e->tags.end(), nav_.tag) == e->tags.end()) return false;
    return true;
  };

  auto row = [&](const Entity* e, bool showType) {
    ImGui::PushID(e->id.c_str());
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float r = ImGui::GetFontSize() * 0.28f;
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + r + 1, p.y + ImGui::GetTextLineHeight() * 0.5f), r, theme::typeColor(e->type));
    ImGui::Dummy(ImVec2(r * 2 + 4, 1));
    ImGui::SameLine(0, 0);
    const bool isSel = selected_ == e->id;
    if (ImGui::Selectable(e->name.c_str(), isSel, ImGuiSelectableFlags_AllowDoubleClick)) {
      if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) open(e->id);
      else select(e->id);
    }
    if (ImGui::BeginDragDropSource()) {
      ImGui::SetDragDropPayload("ENTITY", e->id.c_str(), e->id.size() + 1);
      ImGui::Text("%s", e->name.c_str());
      ImGui::EndDragDropSource();
    }
    if (ImGui::BeginPopupContextItem()) {
      if (ImGui::MenuItem(TR("Abrir"))) open(e->id);
      if (ImGui::MenuItem(TR("Copiar enlace [[…]]"))) ImGui::SetClipboardText(("[[" + e->name + "]]").c_str());
      if (ImGui::MenuItem(TR("Eliminar…"))) {
        pendingDeleteId_ = e->id;
        openDeletePopup_ = true;
      }
      ImGui::EndPopup();
    }
    if (showType) {
      ImGui::SameLine();
      ImGui::TextDisabled("%s", typeLabel(e->type).c_str());
    }
    if (isSel && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
    ImGui::PopID();
  };

  ImGui::BeginChild("##list");
  const bool flat = !nav_.filter.empty() || !nav_.type.empty() || !nav_.tag.empty();
  if (!text::trim(nav_.filter).empty()) {
    int n = 0;
    for (const auto& hit : idx.search(nav_.filter, 400)) {
      const Entity* e = idx.find(hit.id);
      if (!passes(e)) continue;
      row(e, true);
      ++n;
    }
    if (n == 0) ImGui::TextDisabled(TR("Sin resultados."));
  } else if (flat) {
    std::vector<const Entity*> list;
    for (const Entity* e : idx.all())
      if (passes(e)) list.push_back(e);
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(list.size()));
    while (clip.Step())
      for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) row(list[static_cast<std::size_t>(i)], nav_.type.empty());
    if (list.empty()) ImGui::TextDisabled(TR("Sin resultados."));
  } else {
    for (const auto& t : entityTypes()) {
      const auto& ids = idx.idsByType(t.id);
      if (ids.empty()) continue;
      const std::string head = std::string(TR(t.label)) + " (" + std::to_string(ids.size()) + ")##hdr_" + t.id;
      if (nav_.groupCmd) ImGui::SetNextItemOpen(nav_.groupCmd == 2, ImGuiCond_Always);
      if (ImGui::CollapsingHeader(head.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(ids.size()));
        while (clip.Step())
          for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) row(idx.find(ids[static_cast<std::size_t>(i)]), false);
      }
    }
    if (idx.size() == 0) {
      ImGui::TextDisabled(TR("La campaña está vacía."));
      ImGui::TextWrapped(TR("Creá una entidad con «+ Nueva» o importá contenido desde Archivo."));
    }
  }
  nav_.groupCmd = 0;
  ImGui::EndChild();
  ImGui::End();
}

// ------------------------------------------------------------------------------------------ ficha

void Workspace::drawSheet() {
  if (!beginPanel("Ficha", &showSheet_)) {
    ImGui::End();
    return;
  }
  // conflictos con cambios externos
  for (const auto& c : project_->conflicts()) {
    const Entity* ce = project_->index().find(c.id);
    ImGui::PushID(c.id.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, theme::palette().danger);
    ImGui::TextWrapped(TR("Conflicto: «%s» %s mientras tenías cambios sin guardar."), ce ? ce->name.c_str() : c.path.c_str(),
                       c.deletedExternally ? TR("se eliminó en disco") : TR("cambió en disco"));
    ImGui::PopStyleColor();
    if (ImGui::Button(c.deletedExternally ? TR("Descartar lo mío") : TR("Cargar la versión de disco"))) project_->resolveConflictReload(c.id);
    ImGui::SameLine();
    if (ImGui::Button(TR("Conservar la mía"))) project_->resolveConflictKeepMine(c.id);
    ImGui::PopID();
    ImGui::Separator();
    break;  // de a uno
  }

  const Entity* e = selectedEntity();
  if (!e) {
    ImGui::TextDisabled(TR("Elegí una entidad en el Navegador (o Ctrl+K para buscar)."));
    ImGui::End();
    return;
  }
  Entity d = *e;
  const std::string id = d.id;
  auto commit = [&](const std::string& key) {
    project_->editEntity(d, key.empty() ? std::string{} : id + ":" + key);
    if (const Entity* cur = project_->index().find(id)) d = *cur;
  };
  auto endField = [&] {
    if (ImGui::IsItemDeactivated()) project_->sealMerge();
  };

  if (sheet_.syncedId != id) {
    sheet_ = SheetState{};
    sheet_.syncedId = id;
  }

  drawPortraitBlock(d);

  // nombre (se renombra al terminar de editar: reescribe los [[links]] que lo apuntan)
  if (!sheet_.nameActive) sheet_.nameText = d.name;
  ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 5);
  const bool enter = ImGui::InputText(TR("Nombre"), &sheet_.nameText, ImGuiInputTextFlags_EnterReturnsTrue);
  sheet_.nameActive = ImGui::IsItemActive();
  if ((enter || ImGui::IsItemDeactivatedAfterEdit()) && !text::trim(sheet_.nameText).empty() && sheet_.nameText != d.name) {
    project_->renameEntity(id, sheet_.nameText);
    if (const Entity* cur = project_->index().find(id)) d = *cur;
  }

  ImGui::TextDisabled("%s  ·  %s", typeLabel(d.type).c_str(), d.path.c_str());
  if (ImGui::IsItemHovered()) ImGui::SetTooltip(TR("id: %s"), d.id.c_str());

  ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 5);
  if (ImGui::InputText(TR("Resumen"), &d.summary)) commit("summary");
  endField();

  if (!sheet_.aliasesActive) sheet_.aliasesText = joinList(d.aliases);
  ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 5);
  if (ImGui::InputText(TR("Alias"), &sheet_.aliasesText)) {
    d.aliases = splitList(sheet_.aliasesText);
    commit("aliases");
  }
  sheet_.aliasesActive = ImGui::IsItemActive();
  endField();

  if (!sheet_.tagsActive) sheet_.tagsText = joinList(d.tags);
  ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 5);
  if (ImGui::InputText(TR("Etiquetas"), &sheet_.tagsText)) {
    d.tags = splitList(sheet_.tagsText);
    commit("tags");
  }
  sheet_.tagsActive = ImGui::IsItemActive();
  endField();

  // campos del tipo
  const auto defs = project_->fieldDefs(d.type);
  if (!defs.empty()) {
    ImGui::SeparatorText(TR("Campos"));
    for (const auto& f : defs) {
      ImGui::PushID(f.key.c_str());
      auto setField = [&](Json v, bool erase) {
        if (!d.fields.is_object()) d.fields = Json::object();
        if (erase) d.fields.erase(f.key);
        else d.fields[f.key] = std::move(v);
        commit("f:" + f.key);
      };
      const std::string cur = fieldString(d.fields, f.key);
      ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
      if (f.kind == "multiline") {
        std::string v = cur;
        if (ImGui::InputTextMultiline(TR(f.label.c_str()), &v, ImVec2(-ImGui::GetFontSize() * 9, ImGui::GetTextLineHeight() * 4 + 8))) setField(v, v.empty());
        endField();
      } else if (f.kind == "number") {
        int v = d.fields.is_object() && d.fields.contains(f.key) && d.fields[f.key].is_number() ? d.fields[f.key].get<int>() : 0;
        if (ImGui::InputInt(TR(f.label.c_str()), &v)) setField(v, false);
        endField();
      } else if (f.kind == "bool") {
        bool v = d.fields.is_object() && d.fields.contains(f.key) && d.fields[f.key].is_boolean() && d.fields[f.key].get<bool>();
        if (ImGui::Checkbox(TR(f.label.c_str()), &v)) setField(v, false);
        endField();
      } else if (f.kind == "choice") {
        if (ImGui::BeginCombo(TR(f.label.c_str()), cur.empty() ? "—" : cur.c_str())) {
          if (ImGui::Selectable("—", cur.empty())) setField(Json(), true);
          for (const auto& o : f.options)
            if (ImGui::Selectable(o.c_str(), cur == o)) setField(o, false);
          ImGui::EndCombo();
        }
      } else if (f.kind == "entity") {
        std::string v = cur;
        if (entityPicker(TR(f.label.c_str()), v, f.entityType)) setField(v, v.empty());
        endField();
        if (!cur.empty()) {
          const Resolution r = project_->index().resolve(cur);
          ImGui::SameLine();
          if (r.kind == Resolution::Kind::Unique) {
            if (ImGui::SmallButton(TR("Abrir"))) open(r.id);
          } else {
            ImGui::TextColored(r.kind == Resolution::Kind::None ? theme::palette().linkBroken : theme::palette().linkAmbiguous, "%s",
                               r.kind == Resolution::Kind::None ? TR("no existe") : TR("ambiguo"));
          }
        }
      } else {
        std::string v = cur;
        if (ImGui::InputText(TR(f.label.c_str()), &v)) setField(v, v.empty());
        endField();
      }
      ImGui::PopID();
    }
  }

  ImGui::SeparatorText(TR("Acciones"));
  if (ImGui::Button(TR("Abrir notas"))) open(id);
  ImGui::SameLine();
  if (d.fields.is_object() && d.fields.contains("cell") && d.fields["cell"].is_string() && !d.fields["cell"].get<std::string>().empty()) {
    if (ImGui::Button(TR("Ver en el mapa"))) deferredActions_.push_back([this, id] { showOnMap(id); });
    ImGui::SameLine();
  }
  if (ImGui::Button(TR("Duplicar"))) {
    const std::string nid = project_->createEntity(d.type, d.name + TR(" (copia)"));
    if (const Entity* ne = project_->index().find(nid)) {
      Entity c = *ne;
      c.summary = d.summary;
      c.tags = d.tags;
      c.body = d.body;
      c.fields = d.fields;
      c.portrait = d.portrait;
      project_->editEntity(c);
      project_->sealMerge();
      select(nid);
    }
  }
  ImGui::SameLine();
  if (ImGui::Button(TR("Copiar [[enlace]]"))) ImGui::SetClipboardText(("[[" + d.name + "]]").c_str());
  ImGui::SameLine();
  if (ImGui::Button(TR("Eliminar…"))) {
    pendingDeleteId_ = id;
    openDeletePopup_ = true;
  }
  if (!d.extra.empty()) {
    ImGui::SeparatorText(TR("Otras claves del archivo"));
    for (const auto& [k, v] : d.extra.items()) ImGui::TextDisabled("%s: %s", k.c_str(), v.is_string() ? v.get<std::string>().c_str() : v.dump().c_str());
  }
  ImGui::End();
}

// ------------------------------------------------------------------------------------------ notas (markdown)

int Workspace::notesCallback(ImGuiInputTextCallbackData* data) {
  auto* ws = static_cast<Workspace*>(data->UserData);
  NotesState& n = ws->notes_;
  if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
    if (n.acActive) {
      const auto sugg = ws->project_->index().suggestIds(n.acQuery, 1);
      if (!sugg.empty()) {
        if (const Entity* e = ws->project_->index().find(sugg.front())) {
          data->DeleteChars(n.acStart, data->CursorPos - n.acStart);
          data->InsertChars(n.acStart, (e->name + "]]").c_str());
          n.acActive = false;
        }
      }
    }
    return 0;
  }
  if (n.pendingCursor >= 0) {
    data->CursorPos = std::min(n.pendingCursor, data->BufTextLen);
    data->SelectionStart = data->SelectionEnd = data->CursorPos;
    n.pendingCursor = -1;
  }
  // ¿el cursor está dentro de un "[[…" sin cerrar?
  const std::string_view before(data->Buf, static_cast<std::size_t>(data->CursorPos));
  const std::size_t open = before.rfind("[[");
  n.acActive = false;
  if (open != std::string_view::npos && before.find("]]", open) == std::string_view::npos &&
      before.find('\n', open) == std::string_view::npos && before.find('|', open) == std::string_view::npos) {
    n.acActive = true;
    n.acStart = static_cast<int>(open) + 2;
    n.acCursor = data->CursorPos;
    n.acQuery = std::string(before.substr(open + 2));
  }
  return 0;
}

void Workspace::drawNotes() {
  if (!beginPanel("Notas", &showNotes_)) {
    ImGui::End();
    return;
  }
  const Entity* e = selectedEntity();
  if (!e) {
    ImGui::TextDisabled(TR("Elegí una entidad para ver y editar sus notas."));
    ImGui::End();
    return;
  }
  if (notes_.forId != e->id) {
    notes_.forId = e->id;
    notes_.acActive = false;
  }
  Entity d = *e;
  const std::string id = d.id;

  ImGui::AlignTextToFramePadding();
  ImGui::PushStyleColor(ImGuiCol_Text, theme::typeColor(d.type));
  ImGui::TextUnformatted(typeLabel(d.type).c_str());
  ImGui::PopStyleColor();
  ImGui::SameLine();
  ImGui::TextUnformatted(d.name.c_str());
  if (d.fields.is_object() && d.fields.contains("cell") && d.fields["cell"].is_string() && !d.fields["cell"].get<std::string>().empty()) {
    ImGui::SameLine();
    if (ImGui::SmallButton(TR("Ver en el mapa"))) deferredActions_.push_back([this, id] { showOnMap(id); });
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", d.fields["cell"].get<std::string>().c_str());
  }
  // Lectura por defecto; "Editar" abre el editor (visual, Markdown o dividido) y "Listo" vuelve a la lectura.
  if (notes_.mode == 1) {
    const float bw = ImGui::CalcTextSize(TR("Editar")).x + ImGui::GetStyle().FramePadding.x * 2;
    ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionMax().x - bw));
    if (ImGui::Button(TR("Editar"))) notes_.mode = notes_.editMode;
  } else {
    const float bw = ImGui::CalcTextSize(TR("Listo")).x + ImGui::GetStyle().FramePadding.x * 2;
    ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionMax().x - bw));
    if (ImGui::Button(TR("Listo"))) {
      project_->sealMerge();
      notes_.mode = 1;
    }
    ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionMax().x - bw - ImGui::GetFontSize() * 24));
    ImGui::RadioButton(TR("Visual"), &notes_.mode, 3);
    ImGui::SameLine();
    ImGui::RadioButton(TR("Markdown"), &notes_.mode, 0);
    ImGui::SameLine();
    ImGui::RadioButton(TR("Dividido"), &notes_.mode, 2);
    if (notes_.mode != 1) notes_.editMode = notes_.mode;
  }
  ImGui::Separator();

  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float sugH = ImGui::GetFrameHeightWithSpacing() * 1.2f;
  auto drawEditor = [&](float width) {
    ImGui::BeginChild("##editor", ImVec2(width, 0), ImGuiChildFlags_None);
    const float h = ImGui::GetContentRegionAvail().y - sugH;
    if (notes_.refocus) {
      ImGui::SetKeyboardFocusHere();
      notes_.refocus = false;
    }
    const ImGuiInputTextFlags flags =
        ImGuiInputTextFlags_CallbackAlways | ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_WordWrap;
    if (ImGui::InputTextMultiline("##body", &d.body, ImVec2(-FLT_MIN, h), flags, &Workspace::notesCallback, this)) {
      project_->editEntity(d, id + ":body");
      if (const Entity* cur = project_->index().find(id)) d = *cur;
    }
    const bool active = ImGui::IsItemActive();
    if (ImGui::IsItemDeactivated()) project_->sealMerge();
    // sugerencias para [[
    if (notes_.acActive && active) {
      std::vector<std::string> sugg = project_->index().suggestIds(notes_.acQuery, 6);
      ImGui::TextDisabled(TR("Enlazar:"));
      for (const auto& sid : sugg) {
        const Entity* se = project_->index().find(sid);
        if (!se) continue;
        ImGui::SameLine();
        ImGui::PushID(sid.c_str());
        if (ImGui::SmallButton(se->name.c_str())) {
          const std::string ins = se->name + "]]";
          d.body.replace(static_cast<std::size_t>(notes_.acStart), static_cast<std::size_t>(notes_.acCursor - notes_.acStart), ins);
          notes_.pendingCursor = notes_.acStart + static_cast<int>(ins.size());
          notes_.refocus = true;
          notes_.acActive = false;
          project_->editEntity(d, id + ":body");
          project_->sealMerge();
        }
        ImGui::PopID();
      }
      if (!sugg.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled(TR("(Tab = primera)"));
      }
    } else {
      ImGui::TextDisabled(TR("Escribí [[ para enlazar entidades. Ctrl+Z deshace dentro del texto."));
    }
    ImGui::EndChild();
  };
  auto drawPreview = [&](float width) {
    ImGui::BeginChild("##preview", ImVec2(width, 0), ImGuiChildFlags_Borders);
    ui::MarkdownCtx ctx = markdownCtx();
    if (d.body.empty()) ImGui::TextDisabled(TR("(sin contenido)"));
    else ui::renderMarkdown(d.body, ctx, "notes");
    ImGui::EndChild();
  };

  if (notes_.mode == 3) {
    notes_.readOnly = false;
    drawRichEditor(*e, d);
  } else if (notes_.mode == 0) {
    drawEditor(0);
  } else if (notes_.mode == 1) {
    // Lectura: el mismo documento único en modo solo lectura (se puede seleccionar, copiar y seguir enlaces)
    if (d.body.empty()) {
      drawPreview(0);
    } else {
      notes_.readOnly = true;
      drawRichEditor(*e, d);
      notes_.readOnly = false;
    }
  } else {
    const float w = (avail.x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    drawEditor(w);
    ImGui::SameLine();
    drawPreview(0);
  }
  ImGui::End();
}

// ------------------------------------------------------------------------------------------ relaciones y backlinks

void Workspace::drawRelations() {
  if (!beginPanel("Relaciones", &showRelations_)) {
    ImGui::End();
    return;
  }
  const Entity* e = selectedEntity();
  if (!e) {
    ImGui::TextDisabled(TR("Elegí una entidad."));
    ImGui::End();
    return;
  }
  Entity d = *e;
  const std::string id = d.id;
  const auto kinds = project_->linkKinds();
  const Index& idx = project_->index();

  ImGui::SeparatorText(TR("Relaciones"));
  int removeAt = -1;
  for (std::size_t i = 0; i < d.links.size(); ++i) {
    ImGui::PushID(static_cast<int>(i));
    auto& l = d.links[i];
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    if (ImGui::BeginCombo("##kind", linkKindLabel(kinds, l.kind).c_str())) {
      for (const auto& k : kinds)
        if (ImGui::Selectable(TR(k.label.c_str()), l.kind == k.id)) {
          l.kind = k.id;
          project_->editEntity(d);
          project_->sealMerge();
        }
      ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 6);
    if (entityPicker("##target", l.target)) project_->editEntity(d, id + ":link" + std::to_string(i));
    if (ImGui::IsItemDeactivated()) project_->sealMerge();
    ImGui::SameLine();
    const Resolution r = idx.resolve(l.target);
    if (r.kind == Resolution::Kind::Unique) {
      if (ImGui::SmallButton(TR("Ir"))) open(r.id);
    } else {
      ImGui::TextColored(r.kind == Resolution::Kind::None ? theme::palette().linkBroken : theme::palette().linkAmbiguous, "%s",
                         r.kind == Resolution::Kind::None ? TR("roto") : TR("ambiguo"));
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("x")) removeAt = static_cast<int>(i);
    ImGui::PopID();
  }
  if (removeAt >= 0) {
    d.links.erase(d.links.begin() + removeAt);
    project_->editEntity(d);
    project_->sealMerge();
  }
  // nueva relación
  static int newKind = 0;
  static std::string newTarget;
  ImGui::PushID("new");
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
  if (ImGui::BeginCombo("##nk", kinds[static_cast<std::size_t>(std::min<int>(newKind, static_cast<int>(kinds.size()) - 1))].label.c_str())) {
    for (std::size_t i = 0; i < kinds.size(); ++i)
      if (ImGui::Selectable(TR(kinds[i].label.c_str()), static_cast<int>(i) == newKind)) newKind = static_cast<int>(i);
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 6);
  entityPicker("##nt", newTarget);
  ImGui::SameLine();
  ImGui::BeginDisabled(text::trim(newTarget).empty());
  if (ImGui::Button(TR("Agregar"))) {
    d.links.push_back({kinds[static_cast<std::size_t>(newKind)].id, std::string(text::trim(newTarget))});
    project_->editEntity(d);
    project_->sealMerge();
    newTarget.clear();
  }
  ImGui::EndDisabled();
  ImGui::PopID();

  ImGui::SeparatorText(TR("Menciona"));
  const auto outs = idx.outLinks(id);
  bool anyMention = false;
  for (const auto& l : outs) {
    if (l.kind != "mention") continue;
    anyMention = true;
    if (l.resolution.kind == Resolution::Kind::Unique) {
      entityChip(l.resolution.id);
    } else {
      const bool broken = l.resolution.kind == Resolution::Kind::None;
      ImGui::PushID(l.target.c_str());
      ImGui::PushStyleColor(ImGuiCol_Text, broken ? theme::palette().linkBroken : theme::palette().linkAmbiguous);
      ImGui::Bullet();
      ImGui::SameLine();
      if (ImGui::Selectable((l.target + (broken ? TR("  (no existe — clic para crear)") : TR("  (ambiguo)"))).c_str())) {
        if (broken) createEntityPrompt(l.target);
        else open(l.resolution.candidates.front());
      }
      ImGui::PopStyleColor();
      ImGui::PopID();
    }
  }
  if (!anyMention) ImGui::TextDisabled(TR("Sin menciones [[…]] en el texto."));

  ImGui::SeparatorText(TR("Enlazan aquí"));
  const auto& back = idx.backlinks(id);
  if (back.empty()) ImGui::TextDisabled(TR("Ninguna entidad enlaza a esta."));
  for (const auto& b : back) {
    ImGui::PushID((b.from + b.kind).c_str());
    entityChip(b.from);
    ImGui::SameLine();
    ImGui::TextDisabled("(%s)", linkKindLabel(kinds, b.kind).c_str());
    ImGui::PopID();
  }
  ImGui::End();
}

}  // namespace dw
