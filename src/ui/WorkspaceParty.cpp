#include <algorithm>

#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "ui/Theme.h"
#include "ui/Workspace.h"
#include "util/Text.h"
#include "i18n/I18n.h"

namespace dw {

namespace {

int fieldInt(const Entity& e, const char* key, int def = 0) {
  if (e.fields.is_object() && e.fields.contains(key) && e.fields[key].is_number()) return e.fields[key].get<int>();
  return def;
}

std::string fieldStr(const Entity& e, const char* key) {
  if (e.fields.is_object() && e.fields.contains(key) && e.fields[key].is_string()) return e.fields[key].get<std::string>();
  return {};
}

ImVec4 hpColor(float frac) {
  const auto& p = theme::palette();
  return frac > 0.5f ? p.ok : frac > 0.25f ? p.warn : p.danger;
}

}  // namespace

// ------------------------------------------------------------------------------------------ party

void Workspace::drawParty() {
  if (!beginPanel("Party", &showParty_)) {
    ImGui::End();
    return;
  }
  const Index& idx = project_->index();
  const auto& pcs = idx.idsByType("pc");

  if (ImGui::Button(TR("+ Nuevo personaje"))) {
    const std::string id = project_->createEntity("pc", TR("Nuevo personaje"));
    open(id);
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(pcs.empty());
  if (ImGui::Button(TR("Descanso largo (PV al máximo)"))) {
    for (const auto& id : pcs) {
      const Entity* e = idx.find(id);
      if (!e) continue;
      Entity d = *e;
      d.fields["hp"] = fieldInt(d, "hp_max");
      project_->editEntity(d);
    }
    project_->sealMerge();
    setStatus(TR("Descanso largo: PV restaurados"));
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::BeginDisabled(pcs.empty() || activeMap_.empty());
  if (ImGui::Button(TR("Agregar al mapa activo"))) addPartyTokens(activeMap_);
  ImGui::EndDisabled();

  if (pcs.empty()) {
    ImGui::TextDisabled(TR("No hay personajes jugadores. Creá entidades de tipo «Personaje jugador»."));
    ImGui::End();
    return;
  }

  if (ImGui::BeginTable("##party", 8, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY)) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(TR("Personaje"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
    ImGui::TableSetupColumn(TR("Jugador"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
    ImGui::TableSetupColumn(TR("Clase / nivel"), ImGuiTableColumnFlags_WidthStretch, 1.8f);
    ImGui::TableSetupColumn(TR("Puntos de vida"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 15);
    ImGui::TableSetupColumn(TR("CA"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4);
    ImGui::TableSetupColumn(TR("Ini."), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4);
    ImGui::TableSetupColumn(TR("Condiciones"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
    ImGui::TableSetupColumn(TR("Daño / curación"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 12);
    ImGui::TableHeadersRow();
    for (const auto& id : pcs) {
      const Entity* e = idx.find(id);
      if (!e) continue;
      Entity d = *e;
      ImGui::PushID(id.c_str());
      ImGui::TableNextRow();
      auto commit = [&](const char* key) {
        project_->editEntity(d, id + ":p:" + key);
        if (const Entity* cur = idx.find(id)) d = *cur;
      };
      auto endField = [&] {
        if (ImGui::IsItemDeactivated()) project_->sealMerge();
      };
      ImGui::TableSetColumnIndex(0);
      if (ImGui::Selectable(d.name.c_str(), selected_ == id, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) open(id);
        else select(id);
      }
      ImGui::TableSetColumnIndex(1);
      ImGui::TextUnformatted(fieldStr(d, "player").c_str());
      ImGui::TableSetColumnIndex(2);
      ImGui::Text("%s %s", fieldStr(d, "class").c_str(), fieldInt(d, "level") > 0 ? ("nv " + std::to_string(fieldInt(d, "level"))).c_str() : "");
      ImGui::TableSetColumnIndex(3);
      {
        int hp = fieldInt(d, "hp"), mx = fieldInt(d, "hp_max");
        const float frac = mx > 0 ? std::clamp(static_cast<float>(hp) / static_cast<float>(mx), 0.0f, 1.0f) : 0.0f;
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, hpColor(frac));
        char buf[32];
        std::snprintf(buf, sizeof buf, "%d / %d", hp, mx);
        ImGui::ProgressBar(frac, ImVec2(-FLT_MIN, 0), buf);
        ImGui::PopStyleColor();
      }
      ImGui::TableSetColumnIndex(4);
      ImGui::Text("%d", fieldInt(d, "ac"));
      ImGui::TableSetColumnIndex(5);
      ImGui::Text("%+d", fieldInt(d, "init_bonus"));
      ImGui::TableSetColumnIndex(6);
      {
        std::string cond = fieldStr(d, "conditions");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##cond", &cond)) {
          if (cond.empty()) d.fields.erase("conditions");
          else d.fields["conditions"] = cond;
          commit("cond");
        }
        endField();
      }
      ImGui::TableSetColumnIndex(7);
      {
        int& amt = encounter_.amount[id];
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
        ImGui::InputInt("##amt", &amt, 0, 0);
        ImGui::SameLine();
        if (ImGui::SmallButton("-")) {
          d.fields["hp"] = std::max(0, fieldInt(d, "hp") - std::max(0, amt));
          commit("hp");
          project_->sealMerge();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(TR("Daño"));
        ImGui::SameLine();
        if (ImGui::SmallButton("+")) {
          d.fields["hp"] = std::min(std::max(fieldInt(d, "hp_max"), 1), fieldInt(d, "hp") + std::max(0, amt));
          commit("hp");
          project_->sealMerge();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(TR("Curación"));
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  ImGui::End();
}

// ------------------------------------------------------------------------------------------ iniciativa

void Workspace::touchEncounter() {
  encounter_.dirty = true;
  encounter_.lastEdit = ImGui::GetTime();
}

void Workspace::addCombatantFromEntity(const std::string& id, int count) {
  const Entity* e = project_->index().find(id);
  if (!e) return;
  Encounter& enc = encounter_.enc;
  for (int i = 0; i < std::max(1, count); ++i) {
    Combatant c;
    c.id = enc.newCombatantId();
    c.entity = id;
    c.isPc = e->type == "pc";
    c.name = e->name;
    if (count > 1) {
      // numerar los repetidos
      int n = 0;
      for (const auto& o : enc.combatants)
        if (o.entity == id) ++n;
      c.name += " " + std::to_string(n + 1);
    }
    c.hpMax = fieldInt(*e, c.isPc ? "hp_max" : "hp");
    c.hp = c.isPc ? fieldInt(*e, "hp") : c.hpMax;
    c.ac = fieldInt(*e, "ac", 10);
    c.initBonus = fieldInt(*e, "init_bonus");
    enc.combatants.push_back(c);
  }
  touchEncounter();
}

void Workspace::drawInitiative() {
  if (!beginPanel("Iniciativa", &showInitiative_)) {
    ImGui::End();
    return;
  }
  EncounterState& st = encounter_;
  Encounter& enc = st.enc;
  const Index& idx = project_->index();
  if (st.refresh) {
    st.saved = project_->encounterNames();
    st.refresh = false;
  }
  if (!st.autoLoaded) {  // retoma el último encuentro guardado
    st.autoLoaded = true;
    if (enc.combatants.empty() && !st.saved.empty())
      if (auto loaded = project_->loadEncounter(st.saved.back())) enc = *loaded;
  }

  // guardado diferido
  if (st.dirty && ImGui::GetTime() - st.lastEdit > 0.8) {
    project_->saveEncounter(enc);
    st.dirty = false;
    st.refresh = true;
  }

  // fila superior: nombre, cargar, ronda
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
  if (ImGui::InputText("##encname", &enc.name)) touchEncounter();
  ImGui::SameLine();
  if (ImGui::BeginCombo("##load", TR("Cargar…"), ImGuiComboFlags_WidthFitPreview)) {
    for (const auto& n : st.saved)
      if (ImGui::Selectable(n.c_str())) {
        if (auto loaded = project_->loadEncounter(n)) {
          enc = *loaded;
          st.dirty = false;
        }
      }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::Button(TR("Nuevo"))) {
    enc = Encounter{};
    st.dirty = false;
  }
  ImGui::SameLine();
  if (ImGui::Button(TR("Guardar"))) {
    project_->saveEncounter(enc);
    st.dirty = false;
    st.refresh = true;
    setStatus(TR("Encuentro guardado"));
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(enc.name.empty());
  if (ImGui::Button(TR("Borrar guardado"))) {
    project_->deleteEncounter(text::slugify(enc.name));
    st.refresh = true;
  }
  ImGui::EndDisabled();

  // control del combate
  ImGui::Separator();
  ImGui::Text(TR("Ronda %d"), enc.round);
  ImGui::SameLine();
  if (ImGui::Button(TR("< Anterior"))) {
    enc.prevTurn();
    touchEncounter();
  }
  ImGui::SameLine();
  if (ImGui::Button(TR("Siguiente turno >"))) {
    enc.nextTurn();
    touchEncounter();
  }
  ImGui::SameLine();
  if (ImGui::Button(TR("Tirar iniciativa"))) {
    enc.rollAll();
    touchEncounter();
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip(TR("d20 + bonus para todos y ordena"));
  ImGui::SameLine();
  if (ImGui::Button(TR("Ordenar"))) {
    enc.sortByInitiative();
    touchEncounter();
  }
  ImGui::SameLine();
  if (ImGui::Button(TR("Reiniciar ronda"))) {
    enc.round = 1;
    enc.active = 0;
    touchEncounter();
  }

  // agregar combatientes
  if (ImGui::Button(TR("+ Party"))) {
    for (const auto& id : idx.idsByType("pc")) {
      const bool exists = std::any_of(enc.combatants.begin(), enc.combatants.end(), [&](const Combatant& c) { return c.entity == id; });
      if (!exists) addCombatantFromEntity(id, 1);
    }
  }
  ImGui::SameLine();
  const auto& monsters = idx.idsByType("monster");
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
  const std::string monLabel = !monsters.empty() ? idx.find(monsters[static_cast<std::size_t>(std::min<int>(st.monsterIdx, static_cast<int>(monsters.size()) - 1))])->name : TR("(sin monstruos)");
  if (ImGui::BeginCombo("##mon", monLabel.c_str())) {
    for (std::size_t i = 0; i < monsters.size(); ++i)
      if (ImGui::Selectable(idx.find(monsters[i])->name.c_str(), static_cast<int>(i) == st.monsterIdx)) st.monsterIdx = static_cast<int>(i);
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
  ImGui::InputInt("##cnt", &st.monsterCount, 1, 1);
  st.monsterCount = std::clamp(st.monsterCount, 1, 20);
  ImGui::SameLine();
  ImGui::BeginDisabled(monsters.empty());
  if (ImGui::Button(TR("+ Monstruo"))) addCombatantFromEntity(monsters[static_cast<std::size_t>(std::min<int>(st.monsterIdx, static_cast<int>(monsters.size()) - 1))], st.monsterCount);
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
  ImGui::InputText("##manual", &st.manualName);
  ImGui::SameLine();
  if (ImGui::Button(TR("+ Manual"))) {
    Combatant c;
    c.id = enc.newCombatantId();
    c.name = st.manualName;
    c.hp = c.hpMax = st.manualHp;
    c.ac = st.manualAc;
    enc.combatants.push_back(c);
    touchEncounter();
  }

  ImGui::Separator();
  if (enc.combatants.empty()) {
    ImGui::TextDisabled(TR("Sin combatientes. Agregá el party, monstruos o combatientes manuales."));
    ImGui::End();
    return;
  }

  if (ImGui::BeginTable("##init", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable)) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 1.5f);
    ImGui::TableSetupColumn(TR("Ini."), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 5);
    ImGui::TableSetupColumn(TR("Nombre"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
    ImGui::TableSetupColumn(TR("PV"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 13);
    ImGui::TableSetupColumn(TR("CA"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4);
    ImGui::TableSetupColumn(TR("Condiciones"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 9);
    ImGui::TableHeadersRow();
    int removeAt = -1;
    for (std::size_t i = 0; i < enc.combatants.size(); ++i) {
      Combatant& c = enc.combatants[i];
      ImGui::PushID(c.id.c_str());
      ImGui::TableNextRow();
      const bool active = static_cast<int>(i) == enc.active;
      if (active) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(ImGuiCol_Header, 0.8f));
      // PV de los PJ: la ficha es la fuente de verdad
      const Entity* pe = c.isPc && !c.entity.empty() ? idx.find(c.entity) : nullptr;
      if (pe) {
        c.hp = fieldInt(*pe, "hp");
        c.hpMax = fieldInt(*pe, "hp_max");
      }
      ImGui::TableSetColumnIndex(0);
      if (active) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float h = ImGui::GetTextLineHeight();
        ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(p.x + 2, p.y + 2), ImVec2(p.x + 2, p.y + h - 2), ImVec2(p.x + h * 0.8f, p.y + h * 0.5f),
                                                      ImGui::GetColorU32(ImGuiCol_CheckMark));
      }
      ImGui::Dummy(ImVec2(1, ImGui::GetTextLineHeight()));
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::InputInt("##init", &c.init, 0, 0)) touchEncounter();
      ImGui::TableSetColumnIndex(2);
      if (c.isPc) ImGui::TextColored(theme::palette().ok, "%s", c.name.c_str());
      else {
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##name", &c.name)) touchEncounter();
      }
      ImGui::TableSetColumnIndex(3);
      {
        const float frac = c.hpMax > 0 ? std::clamp(static_cast<float>(c.hp) / static_cast<float>(c.hpMax), 0.0f, 1.0f) : 0.0f;
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, hpColor(frac));
        char buf[32];
        std::snprintf(buf, sizeof buf, "%d / %d", c.hp, c.hpMax);
        ImGui::ProgressBar(frac, ImVec2(ImGui::GetFontSize() * 5.5f, 0), buf);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        int& amt = st.amount[c.id];
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 3.2f);
        ImGui::InputInt("##a", &amt, 0, 0);
        ImGui::SameLine();
        auto setHp = [&](int hp) {
          hp = std::clamp(hp, 0, std::max(c.hpMax, 0));
          if (pe) {
            Entity d = *pe;
            d.fields["hp"] = hp;
            project_->editEntity(d, c.entity + ":p:hp");
            project_->sealMerge();
          }
          c.hp = hp;
          touchEncounter();
        };
        if (ImGui::SmallButton("-")) setHp(c.hp - std::max(0, amt));
        ImGui::SameLine();
        if (ImGui::SmallButton("+")) setHp(c.hp + std::max(0, amt));
      }
      ImGui::TableSetColumnIndex(4);
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::InputInt("##ac", &c.ac, 0, 0)) touchEncounter();
      ImGui::TableSetColumnIndex(5);
      {
        std::string cond;
        for (std::size_t k = 0; k < c.conditions.size(); ++k) cond += (k ? ", " : "") + c.conditions[k];
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##cond", &cond)) {
          c.conditions.clear();
          std::size_t s = 0;
          while (s <= cond.size()) {
            std::size_t e2 = cond.find(',', s);
            if (e2 == std::string::npos) e2 = cond.size();
            const std::string t(text::trim(std::string_view(cond).substr(s, e2 - s)));
            if (!t.empty()) c.conditions.push_back(t);
            s = e2 + 1;
          }
          touchEncounter();
        }
      }
      ImGui::TableSetColumnIndex(6);
      if (!c.entity.empty() && ImGui::SmallButton(TR("Ficha"))) open(c.entity);
      if (!c.entity.empty()) ImGui::SameLine();
      if (!activeMap_.empty() && ImGui::SmallButton(TR("Mapa"))) {
        const MapDoc* md = project_->mapDoc(activeMap_);
        if (md) {
          MapDoc after = *md;
          MapToken t;
          t.id = "t" + text::randomHex(6);
          t.entity = c.entity;
          t.label = c.name;
          t.color = c.isPc ? "#4aa3e0" : "#e05a5a";
          t.x = static_cast<float>(md->imageW) * 0.5f + static_cast<float>(i) * 30.0f;
          t.y = static_cast<float>(md->imageH) * 0.5f;
          after.tokens.push_back(t);
          project_->editMap(activeMap_, after, TR("Agregar ficha de ") + c.name);
          project_->sealMerge();
        }
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip(TR("Agregar al mapa activo"));
      ImGui::SameLine();
      if (ImGui::SmallButton("x")) removeAt = static_cast<int>(i);
      ImGui::PopID();
    }
    ImGui::EndTable();
    if (removeAt >= 0) {
      enc.combatants.erase(enc.combatants.begin() + removeAt);
      if (enc.active >= static_cast<int>(enc.combatants.size())) enc.active = 0;
      touchEncounter();
    }
  }
  ImGui::End();
}

}  // namespace dw
