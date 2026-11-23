#include <algorithm>
#include <cmath>
#include <set>

#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "ui/Theme.h"
#include "ui/Workspace.h"
#include "util/Text.h"
#include "i18n/I18n.h"

namespace dw {

namespace {

using Edge = GraphEdge;

ImU32 withAlpha(ImU32 c, float a) {
  return (c & 0x00FFFFFFu) | (static_cast<ImU32>(std::clamp(a, 0.0f, 1.0f) * 255.0f) << IM_COL32_A_SHIFT);
}

ImU32 kindColor(const std::string& kind) {
  if (kind == "mention") return IM_COL32(150, 150, 160, 255);
  std::size_t h = std::hash<std::string>{}(kind);
  static const ImU32 palette[] = {IM_COL32(230, 120, 90, 255),  IM_COL32(90, 190, 140, 255),  IM_COL32(110, 160, 240, 255),
                                  IM_COL32(220, 190, 80, 255),  IM_COL32(190, 120, 230, 255), IM_COL32(90, 200, 210, 255),
                                  IM_COL32(230, 130, 170, 255), IM_COL32(160, 200, 90, 255)};
  return palette[h % (sizeof palette / sizeof palette[0])];
}

}  // namespace

void Workspace::drawGraph() {
  if (!beginPanel("Grafo", &showGraph_, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
    ImGui::End();
    return;
  }
  GraphState& g = graph_;
  const Index& idx = project_->index();
  const auto kinds = project_->linkKinds();

  // filtros por defecto
  for (const auto& t : entityTypes())
    if (!g.typeOn.contains(t.id)) g.typeOn[t.id] = true;

  // ---- barra de filtros
  if (ImGui::Button(TR("Tipos"))) ImGui::OpenPopup("##gtypes");
  if (ImGui::BeginPopup("##gtypes")) {
    for (const auto& t : entityTypes()) {
      bool on = g.typeOn[t.id];
      ImGui::PushStyleColor(ImGuiCol_Text, theme::typeColor(t.id));
      if (ImGui::Checkbox(TR(t.label), &on)) g.typeOn[t.id] = on;
      ImGui::PopStyleColor();
    }
    ImGui::EndPopup();
  }
  ImGui::SameLine();
  if (ImGui::Button(TR("Enlaces"))) ImGui::OpenPopup("##gkinds");
  if (ImGui::BeginPopup("##gkinds")) {
    ImGui::Checkbox(TR("Menciones en el texto"), &g.showMentions);
    for (const auto& k : kinds) {
      if (!g.kindOn.contains(k.id)) g.kindOn[k.id] = true;
      ImGui::PushStyleColor(ImGuiCol_Text, kindColor(k.id));
      ImGui::Checkbox(TR(k.label.c_str()), &g.kindOn[k.id]);
      ImGui::PopStyleColor();
    }
    ImGui::EndPopup();
  }
  ImGui::SameLine();
  ImGui::Checkbox(TR("Solo cercanos a la selección"), &g.onlyNeighborhood);
  if (g.onlyNeighborhood) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
    ImGui::SliderInt("##hops", &g.hops, 1, 4, TR("%d saltos"));
  }
  ImGui::SameLine();
  ImGui::Checkbox(TR("Simular"), &g.simulate);
  ImGui::SameLine();
  if (ImGui::Button(TR("Reorganizar"))) {
    g.nodes.clear();
    g.simulate = true;
    g.fit = true;
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
  ImGui::InputTextWithHint("##gs", TR("Resaltar…"), &g.search);

  // ---- nodos y aristas visibles
  // Las aristas se recalculan solo cuando cambia el contenido del proyecto o los filtros
  std::size_t filterSig = static_cast<std::size_t>(g.showMentions) * 31 + static_cast<std::size_t>(g.onlyNeighborhood) * 17 +
                          static_cast<std::size_t>(g.hops) * 13;
  for (const auto& [k, on] : g.typeOn) filterSig = filterSig * 131 + std::hash<std::string>{}(k) * (on ? 3 : 1);
  for (const auto& [k, on] : g.kindOn) filterSig = filterSig * 137 + std::hash<std::string>{}(k) * (on ? 5 : 2);
  if (g.onlyNeighborhood) filterSig ^= std::hash<std::string>{}(selected_);
  if (g.edgesRev != idx.revision() || g.edgesSig != filterSig || g.edgesStale) {
    g.edgesRev = idx.revision();
    g.edgesSig = filterSig;
    g.edgesStale = false;
    std::vector<Edge> edges;
    std::set<std::string> visible;
    // todas las aristas resueltas (sin duplicados)
    std::set<std::tuple<std::string, std::string, std::string>> seen;
    std::vector<Edge> all;
    for (const Entity* e : idx.all()) {
      if (!g.typeOn[e->type]) continue;
      for (const auto& l : idx.outLinks(e->id)) {
        if (l.resolution.kind != Resolution::Kind::Unique) continue;
        const Entity* t = idx.find(l.resolution.id);
        if (!t || !g.typeOn[t->type] || t->id == e->id) continue;
        if (l.kind == "mention" ? !g.showMentions : (g.kindOn.contains(l.kind) && !g.kindOn[l.kind])) continue;
        if (!seen.insert({e->id, t->id, l.kind}).second) continue;
        all.push_back({e->id, t->id, l.kind});
      }
    }
    if (g.onlyNeighborhood && !selected_.empty() && idx.find(selected_)) {
      std::set<std::string> frontier{selected_};
      visible.insert(selected_);
      for (int h = 0; h < g.hops; ++h) {
        std::set<std::string> next;
        for (const auto& ed : all) {
          if (frontier.contains(ed.from) && visible.insert(ed.to).second) next.insert(ed.to);
          if (frontier.contains(ed.to) && visible.insert(ed.from).second) next.insert(ed.from);
        }
        frontier = std::move(next);
      }
      for (const auto& ed : all)
        if (visible.contains(ed.from) && visible.contains(ed.to)) edges.push_back(ed);
    } else {
      // sin selección: entidades con al menos un enlace (los huérfanos no aportan)
      for (const auto& ed : all) {
        visible.insert(ed.from);
        visible.insert(ed.to);
      }
      edges = std::move(all);
    }
    g.edges = std::move(edges);
    g.visibleSet = std::move(visible);
  }
  const std::vector<Edge>& edges = g.edges;
  const std::set<std::string>& visible = g.visibleSet;
  if (visible.size() > 900 && !g.onlyNeighborhood) {
    ImGui::TextColored(theme::palette().warn, TR("Hay %zu nodos: activá «Solo cercanos a la selección» o filtrá tipos para mayor fluidez."), visible.size());
  }

  // firma del conjunto para reiniciar la simulación al cambiar
  std::size_t sig = visible.size() * 1315423911u + edges.size();
  for (const auto& id : visible) sig ^= std::hash<std::string>{}(id) + 0x9e3779b9 + (sig << 6) + (sig >> 2);
  if (sig != g.lastSignature) {
    g.lastSignature = sig;
    g.simulate = true;
    g.energy = 1e9f;
    g.visible.assign(visible.begin(), visible.end());
    // posiciones iniciales en espiral para nodos nuevos
    int i = 0;
    for (const auto& id : g.visible) {
      if (!g.nodes.contains(id)) {
        const float a = static_cast<float>(i) * 2.399963f;
        const float r = 18.0f * std::sqrt(static_cast<float>(i) + 1.0f);
        g.nodes[id] = GraphNode{std::cos(a) * r, std::sin(a) * r, 0, 0, false};
      }
      ++i;
    }
  }

  // ---- simulación de fuerzas (Fruchterman-Reingold simplificado)
  const std::size_t n = g.visible.size();
  if (g.simulate && n > 1) {
    const float k = 70.0f;  // distancia ideal
    std::vector<GraphNode*> nodes;
    nodes.reserve(n);
    for (const auto& id : g.visible) nodes.push_back(&g.nodes[id]);
    std::unordered_map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < n; ++i) index[g.visible[i]] = i;
    const int steps = n > 500 ? 1 : n > 200 ? 2 : 4;
    float energy = 0;
    for (int s = 0; s < steps; ++s) {
      std::vector<std::pair<float, float>> force(n, {0.0f, 0.0f});
      for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 1; j < n; ++j) {
          float dx = nodes[i]->x - nodes[j]->x, dy = nodes[i]->y - nodes[j]->y;
          float d2 = dx * dx + dy * dy;
          if (d2 < 0.01f) {
            dx = static_cast<float>((i * 7 + j) % 13) - 6.0f;
            dy = static_cast<float>((i * 3 + j) % 11) - 5.0f;
            d2 = dx * dx + dy * dy + 1.0f;
          }
          if (d2 > k * k * 36.0f) continue;
          const float d = std::sqrt(d2);
          const float f = k * k / d;
          force[i].first += dx / d * f;
          force[i].second += dy / d * f;
          force[j].first -= dx / d * f;
          force[j].second -= dy / d * f;
        }
      for (const auto& ed : edges) {
        const auto a = index.find(ed.from), b = index.find(ed.to);
        if (a == index.end() || b == index.end()) continue;
        const float dx = nodes[a->second]->x - nodes[b->second]->x, dy = nodes[a->second]->y - nodes[b->second]->y;
        const float d = std::max(0.1f, std::sqrt(dx * dx + dy * dy));
        const float f = d * d / k * (ed.kind == "mention" ? 0.5f : 1.0f);
        force[a->second].first -= dx / d * f;
        force[a->second].second -= dy / d * f;
        force[b->second].first += dx / d * f;
        force[b->second].second += dy / d * f;
      }
      for (std::size_t i = 0; i < n; ++i) {
        // gravedad suave hacia el centro
        force[i].first -= nodes[i]->x * 0.9f;
        force[i].second -= nodes[i]->y * 0.9f;
        if (nodes[i]->pinned || g.drag == g.visible[i]) continue;
        const float mag = std::sqrt(force[i].first * force[i].first + force[i].second * force[i].second);
        const float cap = 12.0f;
        const float sc = mag > cap ? cap / mag : 1.0f;
        nodes[i]->x += force[i].first * sc * 0.12f;
        nodes[i]->y += force[i].second * sc * 0.12f;
        energy += mag * sc;
      }
    }
    g.energy = energy / static_cast<float>(n);
    if (g.energy < 1.5f) g.simulate = false;
  }

  // ---- lienzo
  ImGui::BeginChild("##graphcanvas", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  const ImVec2 cp = ImGui::GetCursorScreenPos();
  const ImVec2 cs = ImGui::GetContentRegionAvail();
  ImGui::InvisibleButton("##gc", cs, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
  const bool hovered = ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImGuiIO& io = ImGui::GetIO();

  if (g.fit && n > 0 && !g.simulate) {
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (const auto& id : g.visible) {
      const auto& nd = g.nodes[id];
      minX = std::min(minX, nd.x);
      maxX = std::max(maxX, nd.x);
      minY = std::min(minY, nd.y);
      maxY = std::max(maxY, nd.y);
    }
    const float w = std::max(1.0f, maxX - minX), h = std::max(1.0f, maxY - minY);
    g.zoom = std::clamp(std::min((cs.x - 80) / w, (cs.y - 80) / h), 0.05f, 3.0f);
    g.panX = cs.x * 0.5f - (minX + maxX) * 0.5f * g.zoom;
    g.panY = cs.y * 0.5f - (minY + maxY) * 0.5f * g.zoom;
    g.fit = false;
  }
  if (g.fit && g.simulate && n > 0) {  // mientras simula, ir ajustando suavemente
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (const auto& id : g.visible) {
      const auto& nd = g.nodes[id];
      minX = std::min(minX, nd.x);
      maxX = std::max(maxX, nd.x);
      minY = std::min(minY, nd.y);
      maxY = std::max(maxY, nd.y);
    }
    const float w = std::max(1.0f, maxX - minX), h = std::max(1.0f, maxY - minY);
    g.zoom = std::clamp(std::min((cs.x - 80) / w, (cs.y - 80) / h), 0.05f, 3.0f);
    g.panX = cs.x * 0.5f - (minX + maxX) * 0.5f * g.zoom;
    g.panY = cs.y * 0.5f - (minY + maxY) * 0.5f * g.zoom;
  }

  auto toScreen = [&](const GraphNode& nd) { return ImVec2(cp.x + g.panX + nd.x * g.zoom, cp.y + g.panY + nd.y * g.zoom); };

  if (hovered && io.MouseWheel != 0.0f) {
    const float nz = std::clamp(g.zoom * std::pow(1.15f, io.MouseWheel), 0.03f, 6.0f);
    g.panX = (io.MousePos.x - cp.x) - (io.MousePos.x - cp.x - g.panX) * (nz / g.zoom);
    g.panY = (io.MousePos.y - cp.y) - (io.MousePos.y - cp.y - g.panY) * (nz / g.zoom);
    g.zoom = nz;
    g.fit = false;
  }

  // nodo bajo el ratón
  std::string hover;
  {
    float best = 1e9f;
    for (const auto& id : g.visible) {
      const ImVec2 s = toScreen(g.nodes[id]);
      const float r = std::max(6.0f, 8.0f * std::min(1.0f, g.zoom * 1.5f)) + 3.0f;
      const float d = std::hypot(io.MousePos.x - s.x, io.MousePos.y - s.y);
      if (d < r && d < best) {
        best = d;
        hover = id;
      }
    }
  }
  if (hovered) {
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !hover.empty()) {
      g.drag = hover;
      select(hover);
    }
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !hover.empty()) open(hover);
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) || (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f) && g.drag.empty())) {
      g.panX += io.MouseDelta.x;
      g.panY += io.MouseDelta.y;
      g.fit = false;
    }
  }
  if (!g.drag.empty()) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      GraphNode& nd = g.nodes[g.drag];
      nd.x = (io.MousePos.x - cp.x - g.panX) / g.zoom;
      nd.y = (io.MousePos.y - cp.y - g.panY) / g.zoom;
      nd.pinned = true;
      if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f)) g.simulate = true;
    } else {
      g.drag.clear();
    }
  }

  dl->PushClipRect(cp, ImVec2(cp.x + cs.x, cp.y + cs.y), true);
  const std::string hl = text::foldAscii(text::trim(g.search));

  // aristas
  const bool dim = !selected_.empty();
  for (const auto& ed : edges) {
    const auto a = g.nodes.find(ed.from), b = g.nodes.find(ed.to);
    if (a == g.nodes.end() || b == g.nodes.end()) continue;
    const ImVec2 pa = toScreen(a->second), pb = toScreen(b->second);
    const bool touches = ed.from == selected_ || ed.to == selected_ || ed.from == hover || ed.to == hover;
    const ImU32 c = kindColor(ed.kind);
    const float alpha = touches ? 0.95f : dim ? 0.22f : 0.45f;
    dl->AddLine(pa, pb, withAlpha(c, alpha), touches ? 2.2f : ed.kind == "mention" ? 1.0f : 1.6f);
    if (touches && ed.kind != "mention") {
      // flecha
      const float dx = pb.x - pa.x, dy = pb.y - pa.y;
      const float len = std::max(1.0f, std::hypot(dx, dy));
      const ImVec2 u(dx / len, dy / len);
      const ImVec2 tip(pb.x - u.x * 11, pb.y - u.y * 11);
      dl->AddTriangleFilled(tip, ImVec2(tip.x - u.x * 8 - u.y * 4, tip.y - u.y * 8 + u.x * 4), ImVec2(tip.x - u.x * 8 + u.y * 4, tip.y - u.y * 8 - u.x * 4),
                            withAlpha(c, 0.95f));
    }
  }

  // grado de cada nodo: los hubs siempre llevan etiqueta
  std::unordered_map<std::string, int> degree;
  for (const auto& ed : edges) {
    ++degree[ed.from];
    ++degree[ed.to];
  }

  // nodos
  std::set<std::string> neighbors;
  if (!selected_.empty())
    for (const auto& ed : edges) {
      if (ed.from == selected_) neighbors.insert(ed.to);
      if (ed.to == selected_) neighbors.insert(ed.from);
    }
  for (const auto& id : g.visible) {
    const Entity* e = idx.find(id);
    if (!e) continue;
    const ImVec2 s = toScreen(g.nodes[id]);
    if (s.x < cp.x - 30 || s.x > cp.x + cs.x + 30 || s.y < cp.y - 30 || s.y > cp.y + cs.y + 30) continue;
    const bool isSel = id == selected_;
    const bool isHover = id == hover;
    const bool match = !hl.empty() && text::foldAscii(e->name).find(hl) != std::string::npos;
    const float r = std::max(4.0f, 8.0f * std::min(1.0f, g.zoom * 1.5f)) * (isSel ? 1.4f : 1.0f);
    float alpha = dim && !isSel && !neighbors.contains(id) && !isHover && !match ? 0.45f : 1.0f;
    if (!hl.empty() && !match) alpha = std::min(alpha, 0.3f);
    dl->AddCircleFilled(s, r, withAlpha(theme::typeColor(e->type), alpha));
    dl->AddCircle(s, r, isSel ? IM_COL32(255, 255, 255, 255) : match ? IM_COL32(255, 230, 80, 255) : IM_COL32(15, 15, 15, 200), 0, isSel || match ? 3.0f : 1.5f);
    const int deg = degree.contains(id) ? degree[id] : 0;
    const bool showLabel = isSel || isHover || match || neighbors.contains(id) || g.zoom > 1.4f || (deg >= 14 && g.zoom > 0.35f);
    if (showLabel) {
      const ImVec2 ts = ImGui::CalcTextSize(e->name.c_str());
      const ImVec2 tp(s.x - ts.x * 0.5f, s.y + r + 2);
      dl->AddRectFilled(ImVec2(tp.x - 2, tp.y), ImVec2(tp.x + ts.x + 2, tp.y + ts.y), IM_COL32(0, 0, 0, 120), 3.0f);
      dl->AddText(tp, IM_COL32(245, 245, 245, static_cast<int>(255 * alpha)), e->name.c_str());
    }
  }
  dl->PopClipRect();

  if (hovered && !hover.empty()) {
    const Entity* e = idx.find(hover);
    ImGui::BeginTooltip();
    ImGui::TextUnformatted(e->name.c_str());
    ImGui::TextDisabled("%s", typeLabel(e->type).c_str());
    if (!e->summary.empty()) ImGui::TextWrapped("%s", e->summary.c_str());
    ImGui::TextDisabled(TR("Doble clic para abrir"));
    ImGui::EndTooltip();
  }
  if (n == 0) {
    ImGui::SetCursorScreenPos(ImVec2(cp.x + 12, cp.y + 12));
    ImGui::TextDisabled(TR("No hay relaciones para mostrar con estos filtros."));
  }
  ImGui::SetCursorScreenPos(ImVec2(cp.x + 8, cp.y + cs.y - ImGui::GetTextLineHeight() - 8));
  ImGui::TextDisabled(TR("%zu nodos · %zu enlaces%s"), n, edges.size(), g.simulate ? TR(" · organizando…") : "");
  ImGui::EndChild();
  ImGui::End();
}

}  // namespace dw
