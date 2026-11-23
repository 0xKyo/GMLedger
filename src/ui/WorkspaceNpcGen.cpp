#include <algorithm>
#include <chrono>

#include "core/NpcGen.h"
#include "i18n/I18n.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "ui/Workspace.h"
#include "util/Text.h"

namespace dw {

namespace {

// Combo con «Al azar» (valor vacío) y una lista de valores.
bool optionCombo(const char* label, std::string& value, const std::vector<std::string>& items) {
  bool changed = false;
  ImGui::PushID(label);
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9);
  if (ImGui::BeginCombo(TR(label), value.empty() ? TR("Al azar") : value.c_str())) {
    if (ImGui::Selectable(TR("Al azar"), value.empty())) {
      value.clear();
      changed = true;
    }
    for (const auto& it : items)
      if (ImGui::Selectable(it.c_str(), value == it)) {
        value = it;
        changed = true;
      }
    ImGui::EndCombo();
  }
  ImGui::PopID();
  return changed;
}

}  // namespace

void Workspace::drawNpcGen() {
  ImGui::SetNextWindowSize(ImVec2(620, 700), ImGuiCond_FirstUseEver);
  if (!beginPanel("Generador de NPC", &showNpcGen_)) {
    ImGui::End();
    return;
  }
  NpcGenState& g = npcGen_;
  if (!g.seeded) {
    g.rng = NpcRng(static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    g.seeded = true;
  }
  auto generate = [&] {
    NpcTraits n = generateNpc(g.rng, g.opts);
    if (g.has)
      for (int p = 0; p < 13; ++p)
        if (g.lock[p]) copyNpcPart(n, g.t, static_cast<NpcPart>(p));
    g.t = std::move(n);
    g.has = true;
  };
  if (!g.has) generate();

  // opciones
  optionCombo("Raza", g.opts.race, npcRaces());
  ImGui::SameLine();
  optionCombo("Sexo", g.opts.sex, {"mujer", "hombre"});
  optionCombo("Edad", g.opts.ageBand, npcAgeBands());
  ImGui::SameLine();
  optionCombo("Reino", g.opts.realm, npcRealms());
  optionCombo("Alineamiento", g.opts.alignment, {"bueno", "neutral", "malo"});
  ImGui::Spacing();
  if (ImGui::Button(TR("Generar"))) generate();
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("Sortea todos los rasgos que no estén fijados"));
  ImGui::SameLine();
  ImGui::TextDisabled("%s", TR("Todo se puede editar; «Fijar» conserva un rasgo al volver a generar"));
  ImGui::Separator();

  NpcTraits& t = g.t;
  struct Row {
    NpcPart part;
    const char* label;
    std::string* text;
    bool multiline;
  };
  const Row rows[] = {
      {NpcPart::Name, "Nombre", &t.name, false},          {NpcPart::Sex, "Sexo", &t.sex, false},
      {NpcPart::Race, "Raza", &t.race, false},            {NpcPart::Role, "Oficio", &t.role, false},
      {NpcPart::Alignment, "Alineamiento", &t.alignment, false},
      {NpcPart::Appearance, "Aspecto", &t.appearance, true},   {NpcPart::Speech, "Cómo habla", &t.speech, true},
      {NpcPart::Personality, "Personalidad", &t.personality, true}, {NpcPart::Motivation, "Quiere", &t.motivation, true},
      {NpcPart::Flaw, "Defecto", &t.flaw, true},          {NpcPart::Secret, "Secreto", &t.secret, true},
      {NpcPart::Hook, "Gancho", &t.hook, true},
  };
  const float labelW = ImGui::GetFontSize() * 7.5f;
  auto lockAndReroll = [&](NpcPart part, const char* id) {
    ImGui::PushID(id);
    ImGui::Checkbox("##lock", &g.lock[static_cast<int>(part)]);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("Fijar: no cambia al generar"));
    ImGui::SameLine();
    if (ImGui::SmallButton(TR("Otra"))) rerollNpcPart(t, part, g.rng, g.opts);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("Sortear solo este rasgo"));
    ImGui::PopID();
  };
  for (const Row& r : rows) {
    ImGui::PushID(r.label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(TR(r.label));
    ImGui::SameLine(labelW);
    lockAndReroll(r.part, r.label);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (r.multiline) ImGui::InputTextMultiline("##v", r.text, ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 3.4f));
    else ImGui::InputText("##v", r.text);
    ImGui::PopID();
    if (r.part == NpcPart::Race) {  // la edad va junto a la raza (depende de ella)
      ImGui::PushID("age");
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted(TR("Edad"));
      ImGui::SameLine(labelW);
      lockAndReroll(NpcPart::Age, "age");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
      ImGui::InputInt("##age", &t.age, 1, 10);
      t.age = std::max(0, t.age);
      ImGui::SameLine();
      ImGui::TextDisabled("(%s)", t.ageBand.c_str());
      ImGui::PopID();
    }
  }

  ImGui::Separator();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(TR("Vive en"));
  ImGui::SameLine();
  ImGui::SetNextItemWidth(-FLT_MIN);
  entityPicker("##npcgenloc", g.location, "location");

  if (ImGui::Button(TR("Crear NPC"))) {
    const std::string id = project_->createEntity("npc", t.name);
    if (const Entity* e = project_->index().find(id)) {
      Entity d = *e;
      d.summary = npcSummary(t);
      d.body = npcBody(t);
      d.fields["race"] = t.race;
      d.fields["sex"] = t.sex;
      d.fields["role"] = t.role;
      d.fields["age"] = t.age;
      d.fields["alignment"] = t.alignment;
      d.fields["status"] = "vivo";
      const Resolution r = g.location.empty() ? Resolution{} : project_->index().resolve(g.location);
      if (r.kind == Resolution::Kind::Unique)
        if (const Entity* le = project_->index().find(r.id)) d.fields["location"] = le->name;
      d.tags.push_back(t.alignment);
      if (!t.realm.empty()) d.tags.push_back(text::slugify(t.realm));
      d.extra["imagePrompt"] = npcImagePrompt(t);
      project_->editEntity(d);
      project_->sealMerge();
    }
    open(id);
    setStatus(TR("NPC creado: ") + t.name);
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("Crea la ficha con estos rasgos (se puede ampliar después)"));
  ImGui::SameLine();
  if (ImGui::Button(TR("Copiar texto"))) {
    ImGui::SetClipboardText(npcBody(t).c_str());
    setStatus(TR("Ficha copiada al portapapeles"));
  }
  ImGui::End();
}

}  // namespace dw
