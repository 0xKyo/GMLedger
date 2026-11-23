#include "ui/Theme.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace dw::theme {

namespace {
Palette g_palette{};

ImVec4 rgb(int r, int g, int b, float a = 1.0f) {
  return ImVec4(static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f, a);
}
}  // namespace

const std::vector<std::string>& names() {
  static const std::vector<std::string> n = {"oscuro", "claro", "pergamino"};
  return n;
}

const Palette& palette() { return g_palette; }

void apply(const std::string& name) {
  ImGuiStyle& s = ImGui::GetStyle();
  if (name == "claro") ImGui::StyleColorsLight(&s);
  else ImGui::StyleColorsDark(&s);

  s.WindowRounding = 0.0f;
  s.FrameRounding = 3.0f;
  s.TabRounding = 3.0f;
  s.GrabRounding = 3.0f;
  s.ScrollbarRounding = 4.0f;
  s.PopupRounding = 4.0f;
  s.FramePadding = ImVec2(6, 4);
  s.ItemSpacing = ImVec2(8, 5);
  s.WindowBorderSize = 1.0f;
  s.TabBarBorderSize = 1.0f;

  ImVec4* c = s.Colors;
  if (name == "pergamino") {
    // Papel cálido con tinta marrón y acento rojo oxidado (en línea con la plantilla de los libros)
    const ImVec4 paper = rgb(246, 239, 224), paper2 = rgb(236, 226, 204), ink = rgb(43, 33, 24), rust = rgb(122, 42, 26),
                 ochre = rgb(168, 138, 82);
    c[ImGuiCol_Text] = ink;
    c[ImGuiCol_TextDisabled] = rgb(130, 112, 90);
    c[ImGuiCol_WindowBg] = paper;
    c[ImGuiCol_ChildBg] = rgb(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = rgb(250, 245, 232);
    c[ImGuiCol_Border] = rgb(200, 185, 155);
    c[ImGuiCol_FrameBg] = rgb(252, 249, 240);
    c[ImGuiCol_FrameBgHovered] = rgb(243, 232, 208);
    c[ImGuiCol_FrameBgActive] = rgb(236, 220, 188);
    c[ImGuiCol_TitleBg] = paper2;
    c[ImGuiCol_TitleBgActive] = rgb(224, 210, 180);
    c[ImGuiCol_MenuBarBg] = paper2;
    c[ImGuiCol_ScrollbarBg] = paper;
    c[ImGuiCol_ScrollbarGrab] = ochre;
    c[ImGuiCol_Button] = rgb(222, 205, 170);
    c[ImGuiCol_ButtonHovered] = rgb(205, 180, 130);
    c[ImGuiCol_ButtonActive] = rust;
    c[ImGuiCol_Header] = rgb(226, 208, 168);
    c[ImGuiCol_HeaderHovered] = rgb(210, 186, 138);
    c[ImGuiCol_HeaderActive] = rgb(196, 166, 110);
    c[ImGuiCol_Tab] = paper2;
    c[ImGuiCol_TabHovered] = rgb(214, 190, 142);
    c[ImGuiCol_TabSelected] = rgb(228, 210, 172);
    c[ImGuiCol_TabDimmed] = paper2;
    c[ImGuiCol_TabDimmedSelected] = rgb(224, 208, 174);
    c[ImGuiCol_CheckMark] = rust;
    c[ImGuiCol_SliderGrab] = rust;
    c[ImGuiCol_SliderGrabActive] = rgb(150, 50, 30);
    c[ImGuiCol_Separator] = rgb(200, 185, 155);
    c[ImGuiCol_DockingPreview] = rgb(122, 42, 26, 0.45f);
    c[ImGuiCol_PlotHistogram] = rust;
    c[ImGuiCol_TableHeaderBg] = paper2;
    c[ImGuiCol_TableBorderStrong] = rgb(200, 185, 155);
    c[ImGuiCol_TableBorderLight] = rgb(220, 206, 178);
    c[ImGuiCol_TableRowBgAlt] = rgb(0, 0, 0, 0.04f);
    g_palette = {rgb(30, 90, 150), rgb(170, 40, 30), rgb(160, 110, 0), rust, rgb(130, 112, 90),
                 rgb(40, 120, 60), rgb(160, 110, 0), rgb(170, 40, 30)};
  } else if (name == "claro") {
    g_palette = {rgb(0, 90, 170), rgb(190, 40, 40), rgb(170, 110, 0), rgb(0, 110, 200), rgb(120, 120, 120),
                 rgb(30, 130, 60), rgb(170, 110, 0), rgb(190, 40, 40)};
  } else {
    c[ImGuiCol_WindowBg] = rgb(26, 27, 31);
    c[ImGuiCol_ChildBg] = rgb(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = rgb(32, 33, 38, 0.98f);
    c[ImGuiCol_FrameBg] = rgb(40, 42, 50);
    c[ImGuiCol_TitleBg] = rgb(22, 23, 27);
    c[ImGuiCol_TitleBgActive] = rgb(34, 36, 44);
    c[ImGuiCol_MenuBarBg] = rgb(30, 31, 36);
    c[ImGuiCol_Header] = rgb(58, 66, 92);
    c[ImGuiCol_HeaderHovered] = rgb(72, 84, 120);
    c[ImGuiCol_HeaderActive] = rgb(86, 100, 146);
    c[ImGuiCol_Button] = rgb(54, 60, 82);
    c[ImGuiCol_ButtonHovered] = rgb(72, 84, 120);
    c[ImGuiCol_ButtonActive] = rgb(92, 106, 160);
    c[ImGuiCol_Tab] = rgb(34, 36, 44);
    c[ImGuiCol_TabHovered] = rgb(72, 84, 120);
    c[ImGuiCol_TabSelected] = rgb(58, 66, 92);
    c[ImGuiCol_TabDimmed] = rgb(30, 31, 36);
    c[ImGuiCol_TabDimmedSelected] = rgb(44, 48, 64);
    c[ImGuiCol_CheckMark] = rgb(130, 170, 255);
    c[ImGuiCol_SliderGrab] = rgb(110, 140, 220);
    c[ImGuiCol_TableRowBgAlt] = rgb(255, 255, 255, 0.03f);
    g_palette = {rgb(120, 175, 255), rgb(255, 110, 100), rgb(240, 190, 80), rgb(130, 170, 255), rgb(140, 142, 152),
                 rgb(110, 200, 130), rgb(240, 190, 80), rgb(255, 110, 100)};
  }
  if (name == "claro" || name == "pergamino") {
    // menos contraste en el fondo de ventanas flotantes: opacas
  }
  if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) c[ImGuiCol_WindowBg].w = 1.0f;
}

ImU32 typeColor(const std::string& type) {
  static const std::map<std::string, ImU32> m = {
      {"npc", IM_COL32(230, 160, 70, 255)},      {"pc", IM_COL32(110, 200, 130, 255)},
      {"monster", IM_COL32(220, 90, 90, 255)},   {"location", IM_COL32(100, 170, 240, 255)},
      {"faction", IM_COL32(180, 120, 230, 255)}, {"item", IM_COL32(220, 200, 90, 255)},
      {"session", IM_COL32(120, 210, 210, 255)}, {"map", IM_COL32(150, 200, 120, 255)},
      {"note", IM_COL32(170, 170, 180, 255)},    {"lore", IM_COL32(210, 140, 170, 255)},
      {"adventure", IM_COL32(240, 120, 150, 255)},
  };
  const auto it = m.find(type);
  return it == m.end() ? IM_COL32(180, 180, 180, 255) : it->second;
}

ImU32 parseHex(const std::string& hex, ImU32 fallback) {
  if (hex.size() != 7 || hex[0] != '#') return fallback;
  char* end = nullptr;
  const unsigned long v = std::strtoul(hex.c_str() + 1, &end, 16);
  if (end == hex.c_str() + 1) return fallback;
  return IM_COL32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, 255);
}

std::string toHex(ImU32 color) {
  char buf[8];
  std::snprintf(buf, sizeof buf, "#%02x%02x%02x", (color >> IM_COL32_R_SHIFT) & 0xFF, (color >> IM_COL32_G_SHIFT) & 0xFF,
                (color >> IM_COL32_B_SHIFT) & 0xFF);
  return buf;
}

}  // namespace dw::theme

namespace dw::fonts {
ImFont* mono = nullptr;
ImFont* bold = nullptr;
ImFont* italic = nullptr;
ImFont* boldItalic = nullptr;

// Roboto Bold/Italic (v2.138) y el Roboto-Medium de ImGui no miden igual al mismo tamaño en píxeles; se iguala el tamaño
// aparente midiendo el ancho de un mismo texto (la cursiva tiene los mismos avances que la redonda).
float faceScale() {
  static float scale = 0.0f;
  if (scale == 0.0f) {
    scale = 1.0f;
    if (italic) {
      const char* sample = "abcdefghijklmnopqrstuvwxyz";
      const float body = ImGui::CalcTextSize(sample).x;
      ImGui::PushFont(italic, 0.0f);
      const float face = ImGui::CalcTextSize(sample).x;
      ImGui::PopFont();
      if (body > 1.0f && face > 1.0f) scale = std::clamp(body / face, 0.7f, 1.6f);
    }
  }
  return scale;
}
}  // namespace dw::fonts
