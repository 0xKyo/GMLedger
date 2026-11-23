#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>

#include <stb_image_write.h>

#include "imgui_internal.h"
#include "map/Dungeon.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "stb_image.h"
#include "ui/Theme.h"
#include "ui/Workspace.h"
#include "util/Log.h"
#include "util/Paths.h"
#include "util/Text.h"
#include "i18n/I18n.h"

namespace dw {

namespace {

using Tool = MapViewState::Tool;
using SelKind = MapViewState::SelKind;

ImU32 withAlpha(ImU32 c, float a) {
  const ImU32 alpha = static_cast<ImU32>(std::clamp(a, 0.0f, 1.0f) * 255.0f);
  return (c & 0x00FFFFFFu) | (alpha << IM_COL32_A_SHIFT);
}

std::string newId(const char* prefix) { return std::string(prefix) + text::randomHex(6); }

// Iconos de pin disponibles (formas simples dibujadas con la draw list)
constexpr const char* kPinIcons[] = {"label", "pin",     "city",  "capital",   "castle", "village", "port",   "lighthouse", "tower", "temple", "ruin", "dungeon",
                                     "cave",    "volcano", "lair",    "danger", "quest",   "poi",    "storm",      "whirlpool", "reef", "wreck"};

// Icono de un pin (formas simples dibujadas con la draw list)
void drawPinIcon(ImDrawList* dl, const std::string& icon, ImVec2 c, float r, ImU32 color) {
  const ImU32 outline = IM_COL32(20, 20, 20, 230);
  if (icon == "city") {
    dl->AddRectFilled(ImVec2(c.x - r, c.y - r * 0.2f), ImVec2(c.x + r, c.y + r), color);
    dl->AddTriangleFilled(ImVec2(c.x - r * 1.1f, c.y - r * 0.2f), ImVec2(c.x + r * 1.1f, c.y - r * 0.2f), ImVec2(c.x, c.y - r * 1.2f), color);
    dl->AddRect(ImVec2(c.x - r, c.y - r * 0.2f), ImVec2(c.x + r, c.y + r), outline);
  } else if (icon == "castle") {
    dl->AddRectFilled(ImVec2(c.x - r, c.y - r * 0.6f), ImVec2(c.x + r, c.y + r), color);
    for (int i = -1; i <= 1; ++i)
      dl->AddRectFilled(ImVec2(c.x + static_cast<float>(i) * r * 0.7f - r * 0.22f, c.y - r), ImVec2(c.x + static_cast<float>(i) * r * 0.7f + r * 0.22f, c.y - r * 0.6f), color);
    dl->AddRect(ImVec2(c.x - r, c.y - r * 0.6f), ImVec2(c.x + r, c.y + r), outline);
  } else if (icon == "dungeon") {
    dl->AddCircleFilled(c, r, IM_COL32(30, 30, 35, 255));
    dl->AddCircleFilled(c, r * 0.55f, color);
    dl->AddCircle(c, r, outline, 0, 1.5f);
  } else if (icon == "danger") {
    dl->AddTriangleFilled(ImVec2(c.x, c.y - r * 1.15f), ImVec2(c.x + r * 1.1f, c.y + r * 0.8f), ImVec2(c.x - r * 1.1f, c.y + r * 0.8f), color);
    dl->AddTriangle(ImVec2(c.x, c.y - r * 1.15f), ImVec2(c.x + r * 1.1f, c.y + r * 0.8f), ImVec2(c.x - r * 1.1f, c.y + r * 0.8f), outline, 1.5f);
    dl->AddRectFilled(ImVec2(c.x - r * 0.08f, c.y - r * 0.4f), ImVec2(c.x + r * 0.08f, c.y + r * 0.2f), outline);
  } else if (icon == "quest") {
    const ImVec2 pts[4] = {ImVec2(c.x, c.y - r * 1.2f), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r * 1.2f), ImVec2(c.x - r, c.y)};
    dl->AddConvexPolyFilled(pts, 4, color);
    dl->AddPolyline(pts, 4, outline, ImDrawFlags_Closed, 1.5f);
  } else if (icon == "poi") {
    dl->AddRectFilled(ImVec2(c.x - r * 0.8f, c.y - r * 0.8f), ImVec2(c.x + r * 0.8f, c.y + r * 0.8f), color, 3.0f);
    dl->AddRect(ImVec2(c.x - r * 0.8f, c.y - r * 0.8f), ImVec2(c.x + r * 0.8f, c.y + r * 0.8f), outline, 3.0f, 0, 1.5f);
  } else if (icon == "label") {  // solo el nombre
  } else if (icon == "capital") {  // estrella de cinco puntas
    ImVec2 pts[10];
    for (int i = 0; i < 10; ++i) {
      const float a = -1.5707963f + static_cast<float>(i) * 0.62831853f;
      const float rad = (i % 2 == 0) ? r * 1.35f : r * 0.58f;
      pts[i] = ImVec2(c.x + std::cos(a) * rad, c.y + std::sin(a) * rad);
    }
    for (int i = 0; i < 10; ++i) dl->AddTriangleFilled(c, pts[i], pts[(i + 1) % 10], color);
    dl->AddPolyline(pts, 10, outline, ImDrawFlags_Closed, 1.5f);
  } else if (icon == "village") {
    const float q = r * 0.75f;
    dl->AddRectFilled(ImVec2(c.x - q, c.y - q * 0.1f), ImVec2(c.x + q, c.y + q), color);
    dl->AddTriangleFilled(ImVec2(c.x - q * 1.2f, c.y - q * 0.1f), ImVec2(c.x + q * 1.2f, c.y - q * 0.1f), ImVec2(c.x, c.y - q * 1.1f), color);
    dl->AddRect(ImVec2(c.x - q, c.y - q * 0.1f), ImVec2(c.x + q, c.y + q), outline);
  } else if (icon == "port") {  // ancla
    dl->AddCircle(ImVec2(c.x, c.y - r * 0.7f), r * 0.3f, color, 0, 2.0f);
    dl->AddLine(ImVec2(c.x, c.y - r * 0.4f), ImVec2(c.x, c.y + r * 0.9f), color, 2.5f);
    dl->AddLine(ImVec2(c.x - r * 0.6f, c.y - r * 0.15f), ImVec2(c.x + r * 0.6f, c.y - r * 0.15f), color, 2.5f);
    dl->AddLine(ImVec2(c.x - r * 0.9f, c.y + r * 0.2f), ImVec2(c.x, c.y + r * 0.9f), color, 2.5f);
    dl->AddLine(ImVec2(c.x + r * 0.9f, c.y + r * 0.2f), ImVec2(c.x, c.y + r * 0.9f), color, 2.5f);
  } else if (icon == "lighthouse") {
    const ImVec2 t[4] = {ImVec2(c.x - r * 0.45f, c.y + r), ImVec2(c.x + r * 0.45f, c.y + r), ImVec2(c.x + r * 0.28f, c.y - r * 0.5f),
                         ImVec2(c.x - r * 0.28f, c.y - r * 0.5f)};
    dl->AddConvexPolyFilled(t, 4, color);
    dl->AddPolyline(t, 4, outline, ImDrawFlags_Closed, 1.2f);
    dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.8f), r * 0.32f, IM_COL32(255, 235, 120, 255));
    dl->AddCircle(ImVec2(c.x, c.y - r * 0.8f), r * 0.32f, outline, 0, 1.2f);
  } else if (icon == "tower") {
    dl->AddRectFilled(ImVec2(c.x - r * 0.45f, c.y - r * 0.7f), ImVec2(c.x + r * 0.45f, c.y + r), color);
    dl->AddRectFilled(ImVec2(c.x - r * 0.65f, c.y - r * 1.05f), ImVec2(c.x + r * 0.65f, c.y - r * 0.7f), color);
    dl->AddRect(ImVec2(c.x - r * 0.45f, c.y - r * 0.7f), ImVec2(c.x + r * 0.45f, c.y + r), outline);
  } else if (icon == "temple") {
    dl->AddTriangleFilled(ImVec2(c.x - r * 1.1f, c.y - r * 0.25f), ImVec2(c.x + r * 1.1f, c.y - r * 0.25f), ImVec2(c.x, c.y - r * 1.1f), color);
    for (int i = -1; i <= 1; ++i)
      dl->AddRectFilled(ImVec2(c.x + static_cast<float>(i) * r * 0.65f - r * 0.12f, c.y - r * 0.2f),
                        ImVec2(c.x + static_cast<float>(i) * r * 0.65f + r * 0.12f, c.y + r * 0.9f), color);
    dl->AddRectFilled(ImVec2(c.x - r * 1.0f, c.y + r * 0.9f), ImVec2(c.x + r * 1.0f, c.y + r * 1.05f), color);
  } else if (icon == "ruin") {
    dl->AddRectFilled(ImVec2(c.x - r * 0.8f, c.y - r * 0.2f), ImVec2(c.x - r * 0.35f, c.y + r), color);
    dl->AddRectFilled(ImVec2(c.x + r * 0.1f, c.y - r * 0.9f), ImVec2(c.x + r * 0.55f, c.y + r), color);
    dl->AddRectFilled(ImVec2(c.x - r * 0.9f, c.y + r * 0.8f), ImVec2(c.x + r * 0.9f, c.y + r), outline);
  } else if (icon == "cave") {
    dl->AddRectFilled(ImVec2(c.x - r, c.y - r * 0.1f), ImVec2(c.x + r, c.y + r), color);
    dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.1f), r, color);
    dl->AddRectFilled(ImVec2(c.x - r * 0.45f, c.y + r * 0.05f), ImVec2(c.x + r * 0.45f, c.y + r), outline);
    dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.05f), r * 0.45f, outline);
  } else if (icon == "volcano") {
    const ImVec2 t[3] = {ImVec2(c.x - r * 1.15f, c.y + r), ImVec2(c.x + r * 1.15f, c.y + r), ImVec2(c.x, c.y - r * 0.9f)};
    dl->AddTriangleFilled(t[0], t[1], t[2], color);
    dl->AddTriangle(t[0], t[1], t[2], outline, 1.5f);
    dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.95f), r * 0.28f, IM_COL32(255, 120, 30, 255));
  } else if (icon == "lair") {  // calavera
    dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.2f), r * 0.85f, color);
    dl->AddRectFilled(ImVec2(c.x - r * 0.45f, c.y + r * 0.35f), ImVec2(c.x + r * 0.45f, c.y + r), color);
    dl->AddCircleFilled(ImVec2(c.x - r * 0.35f, c.y - r * 0.2f), r * 0.22f, outline);
    dl->AddCircleFilled(ImVec2(c.x + r * 0.35f, c.y - r * 0.2f), r * 0.22f, outline);
  } else if (icon == "storm") {  // nube con rayo
    dl->AddCircleFilled(ImVec2(c.x - r * 0.45f, c.y - r * 0.1f), r * 0.5f, color);
    dl->AddCircleFilled(ImVec2(c.x + r * 0.2f, c.y - r * 0.35f), r * 0.6f, color);
    dl->AddCircleFilled(ImVec2(c.x + r * 0.6f, c.y), r * 0.45f, color);
    dl->AddRectFilled(ImVec2(c.x - r * 0.8f, c.y - r * 0.1f), ImVec2(c.x + r * 0.9f, c.y + r * 0.35f), color);
    const ImVec2 b[4] = {ImVec2(c.x + r * 0.15f, c.y + r * 0.2f), ImVec2(c.x - r * 0.15f, c.y + r * 0.6f), ImVec2(c.x + r * 0.05f, c.y + r * 0.6f),
                         ImVec2(c.x - r * 0.2f, c.y + r * 1.1f)};
    dl->AddPolyline(b, 4, IM_COL32(255, 235, 90, 255), 0, 2.2f);
  } else if (icon == "whirlpool") {  // espiral
    ImVec2 pts[24];
    for (int i = 0; i < 24; ++i) {
      const float a = static_cast<float>(i) * 0.55f, rad = r * (0.15f + 0.8f * static_cast<float>(i) / 23.0f);
      pts[i] = ImVec2(c.x + std::cos(a) * rad, c.y + std::sin(a) * rad);
    }
    dl->AddPolyline(pts, 24, color, 0, 2.4f);
  } else if (icon == "reef") {  // rocas a flor de agua
    for (int i = -1; i <= 1; ++i) {
      const float x = c.x + static_cast<float>(i) * r * 0.75f, h = (i == 0) ? r * 0.9f : r * 0.6f;
      dl->AddTriangleFilled(ImVec2(x - r * 0.4f, c.y + r * 0.7f), ImVec2(x + r * 0.4f, c.y + r * 0.7f), ImVec2(x, c.y + r * 0.7f - h * 1.2f), color);
      dl->AddTriangle(ImVec2(x - r * 0.4f, c.y + r * 0.7f), ImVec2(x + r * 0.4f, c.y + r * 0.7f), ImVec2(x, c.y + r * 0.7f - h * 1.2f), outline, 1.0f);
    }
  } else if (icon == "wreck") {  // casco partido con mástil
    const ImVec2 t[4] = {ImVec2(c.x - r, c.y + r * 0.1f), ImVec2(c.x + r, c.y + r * 0.1f), ImVec2(c.x + r * 0.6f, c.y + r * 0.8f),
                         ImVec2(c.x - r * 0.6f, c.y + r * 0.8f)};
    dl->AddConvexPolyFilled(t, 4, color);
    dl->AddPolyline(t, 4, outline, ImDrawFlags_Closed, 1.2f);
    dl->AddLine(ImVec2(c.x - r * 0.1f, c.y + r * 0.1f), ImVec2(c.x + r * 0.15f, c.y - r * 0.9f), outline, 2.0f);
    dl->AddLine(ImVec2(c.x + r * 0.15f, c.y - r * 0.9f), ImVec2(c.x + r * 0.7f, c.y - r * 0.55f), outline, 1.5f);
  } else {  // pin (gota)
    dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.5f), r * 0.8f, color);
    dl->AddTriangleFilled(ImVec2(c.x - r * 0.65f, c.y - r * 0.2f), ImVec2(c.x + r * 0.65f, c.y - r * 0.2f), ImVec2(c.x, c.y + r), color);
    dl->AddCircle(ImVec2(c.x, c.y - r * 0.5f), r * 0.8f, outline, 0, 1.5f);
    dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.5f), r * 0.28f, outline);
  }
}

ImU32 hexFill(const HexStyle& st, const HexCell& cell) {
  const unsigned rgb = st.cellColor(cell);
  return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255);
}

HexBrush hexBrushOf(const MapViewState& v) {
  HexBrush b;
  b.biome = v.hexBiome;
  b.feature = v.hexFeature;
  b.rot = v.hexRot;
  b.useBiome = v.hexUseBiome;
  b.useFeature = v.hexUseFeature;
  return b;
}

// Dibuja un tile del atlas centrado en `c`; `half` = medio tamaño de su caja en pantalla; `rot` = rotación ('0'..'5').
void drawAtlasTile(ImDrawList* dl, ImTextureID tex, ImVec2 c, ImVec2 half, char rot, ImVec2 uv0, ImVec2 uv1) {
  if (rot <= '0' || rot > '5') {
    dl->AddImage(tex, ImVec2(c.x - half.x, c.y - half.y), ImVec2(c.x + half.x, c.y + half.y), uv0, uv1);
    return;
  }
  const float a = 1.0471976f * static_cast<float>(rot - '0'), ca = std::cos(a), sa = std::sin(a);
  auto P = [&](float dx, float dy) { return ImVec2(c.x + dx * ca - dy * sa, c.y + dx * sa + dy * ca); };
  dl->AddImageQuad(tex, P(-half.x, -half.y), P(half.x, -half.y), P(half.x, half.y), P(-half.x, half.y), ImVec2(uv0.x, uv0.y),
                   ImVec2(uv1.x, uv0.y), ImVec2(uv1.x, uv1.y), ImVec2(uv0.x, uv1.y));
}

std::filesystem::path hexTilesDir(const std::filesystem::path& projectRoot, const MapHex& hex) {
  std::error_code ec;
  const std::filesystem::path p = projectRoot / paths::fromUtf8(hex.tiles);
  const auto canon = std::filesystem::weakly_canonical(p, ec);
  return ec ? p : canon;
}

void textOutlined(ImDrawList* dl, ImVec2 p, ImU32 color, const char* text) {
  const ImU32 o = IM_COL32(0, 0, 0, 220);
  dl->AddText(ImVec2(p.x - 1, p.y), o, text);
  dl->AddText(ImVec2(p.x + 1, p.y), o, text);
  dl->AddText(ImVec2(p.x, p.y - 1), o, text);
  dl->AddText(ImVec2(p.x, p.y + 1), o, text);
  dl->AddText(p, color, text);
}

float distToSegment(ImVec2 p, ImVec2 a, ImVec2 b) {
  const float dx = b.x - a.x, dy = b.y - a.y;
  const float len2 = dx * dx + dy * dy;
  float t = len2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0;
  t = std::clamp(t, 0.0f, 1.0f);
  const float cx = a.x + t * dx - p.x, cy = a.y + t * dy - p.y;
  return std::sqrt(cx * cx + cy * cy);
}

// Número pseudoaleatorio estable en [0, 1) a partir de dos celdas (sin orden) y un índice: el mismo tramo se quiebra igual siempre.
float routeNoise(int c1, int r1, int c2, int r2, int k) {
  if (c2 < c1 || (c2 == c1 && r2 < r1)) {
    std::swap(c1, c2);
    std::swap(r1, r2);
  }
  unsigned h = static_cast<unsigned>(c1) * 73856093u ^ static_cast<unsigned>(r1) * 19349663u ^ static_cast<unsigned>(c2) * 83492791u ^
               static_cast<unsigned>(r2) * 2654435761u ^ static_cast<unsigned>(k) * 40503u;
  h ^= h >> 16;
  h *= 0x7feb352du;
  h ^= h >> 15;
  h *= 0x846ca68bu;
  h ^= h >> 16;
  return static_cast<float>(h & 0xFFFFu) / 65536.0f;
}

// Recorrido suave de un tramo de celdas (en coordenadas del mapa): pasa por los centros y, entre cada par, se desvía a un lado y al otro
// para que no sea una recta. Catmull-Rom sobre los puntos de control.
std::vector<ImVec2> routePath(const MapHex& hx, const std::vector<std::pair<int, int>>& cells, std::size_t a, std::size_t b, bool river) {
  std::vector<ImVec2> ctrl;
  const float amp = hx.size * 0.13f;
  for (std::size_t i = a; i < b; ++i) {
    const auto p0 = hx.center(cells[i].first, cells[i].second);
    if (i == a) ctrl.emplace_back(p0.first, p0.second);
    if (i + 1 >= b) break;
    const auto p1 = hx.center(cells[i + 1].first, cells[i + 1].second);
    const float dx = p1.first - p0.first, dy = p1.second - p0.second, len = std::max(1e-3f, std::hypot(dx, dy));
    const float nx = -dy / len, ny = dx / len;
    // el signo de cada desvío depende del sentido del tramo, así que se calcula con el orden canónico de las celdas
    const bool fwd = cells[i].first < cells[i + 1].first || (cells[i].first == cells[i + 1].first && cells[i].second < cells[i + 1].second);
    const float sgn = routeNoise(cells[i].first, cells[i].second, cells[i + 1].first, cells[i + 1].second, 0) < 0.5f ? 1.0f : -1.0f;
    const float o1 = sgn * amp * (0.45f + 0.55f * routeNoise(cells[i].first, cells[i].second, cells[i + 1].first, cells[i + 1].second, 1));
    const float o2 = -sgn * amp * (0.45f + 0.55f * routeNoise(cells[i].first, cells[i].second, cells[i + 1].first, cells[i + 1].second, 2));
    // o1/o2 son los desvíos canónicos (1/3 y 2/3 desde la celda «menor»); al recorrerlo al revés se intercambian y la normal cambia de signo
    const float f1 = fwd ? o1 : -o2, f2 = fwd ? o2 : -o1;
    ctrl.emplace_back(p0.first + dx / 3.0f + nx * f1, p0.second + dy / 3.0f + ny * f1);
    ctrl.emplace_back(p0.first + dx * 2.0f / 3.0f + nx * f2, p0.second + dy * 2.0f / 3.0f + ny * f2);
    ctrl.emplace_back(p1.first, p1.second);
  }
  // un río que llega al agua se extiende hasta el borde de esa casilla (no hasta su centro): el extremo se mueve a la arista compartida
  if (river && b - a >= 2 && ctrl.size() >= 2) {
    auto edgeTo = [&](bool atEnd) {
      const std::size_t idx = atEnd ? b - 1 : a, inner = atEnd ? b - 2 : a + 1;
      const auto c0 = hx.center(cells[idx].first, cells[idx].second), ci = hx.center(cells[inner].first, cells[inner].second);
      if (MapHex::isWater(hx.at(cells[idx].first, cells[idx].second))) {  // termina dentro del agua: se corta en la arista con la casilla anterior
        ImVec2& e = atEnd ? ctrl.back() : ctrl.front();
        e = ImVec2((c0.first + ci.first) * 0.5f, (c0.second + ci.second) * 0.5f);
        return;
      }
      const float dx = c0.first - ci.first, dy = c0.second - ci.second;  // sentido de avance hacia el extremo
      int bestC = -1, bestR = -1;
      float best = -2.0f;
      for (const auto& nb : hx.neighbors(cells[idx].first, cells[idx].second)) {
        if (!MapHex::isWater(hx.at(nb.first, nb.second))) continue;
        if (std::find(cells.begin() + static_cast<std::ptrdiff_t>(a), cells.begin() + static_cast<std::ptrdiff_t>(b), nb) != cells.begin() + static_cast<std::ptrdiff_t>(b)) continue;
        const auto cn = hx.center(nb.first, nb.second);
        const float vx = cn.first - c0.first, vy = cn.second - c0.second;
        const float dot = (vx * dx + vy * dy) / std::max(1e-3f, std::hypot(vx, vy) * std::hypot(dx, dy));
        if (dot > best) {
          best = dot;
          bestC = nb.first;
          bestR = nb.second;
        }
      }
      if (bestC < 0) return;
      const auto cn = hx.center(bestC, bestR);
      const ImVec2 m((c0.first + cn.first) * 0.5f, (c0.second + cn.second) * 0.5f);
      if (atEnd) ctrl.push_back(m);
      else ctrl.insert(ctrl.begin(), m);
    };
    edgeTo(true);
    edgeTo(false);
  }
  std::vector<ImVec2> out;
  if (ctrl.size() < 2) return out;
  constexpr int kSteps = 6;
  for (std::size_t i = 0; i + 1 < ctrl.size(); ++i) {
    const ImVec2 p0 = ctrl[i > 0 ? i - 1 : 0], p1 = ctrl[i], p2 = ctrl[i + 1], p3 = ctrl[i + 2 < ctrl.size() ? i + 2 : i + 1];
    for (int k = 0; k < kSteps; ++k) {
      const float t = static_cast<float>(k) / static_cast<float>(kSteps), t2 = t * t, t3 = t2 * t;
      out.emplace_back(0.5f * ((2 * p1.x) + (-p0.x + p2.x) * t + (2 * p0.x - 5 * p1.x + 4 * p2.x - p3.x) * t2 + (-p0.x + 3 * p1.x - 3 * p2.x + p3.x) * t3),
                       0.5f * ((2 * p1.y) + (-p0.y + p2.y) * t + (2 * p0.y - 5 * p1.y + 4 * p2.y - p3.y) * t2 + (-p0.y + 3 * p1.y - 3 * p2.y + p3.y) * t3));
    }
  }
  out.push_back(ctrl.back());
  return out;
}

}  // namespace

// ------------------------------------------------------------------------------------------ utilidades

void Workspace::fitMap(MapViewState& view, const MapDoc& doc) {
  if (doc.imageW <= 0 || doc.imageH <= 0 || view.canvasSize.x <= 1 || view.canvasSize.y <= 1) return;
  const float zx = view.canvasSize.x / static_cast<float>(doc.imageW);
  const float zy = view.canvasSize.y / static_cast<float>(doc.imageH);
  view.zoom = std::min(zx, zy) * 0.98f;
  view.panX = (view.canvasSize.x - static_cast<float>(doc.imageW) * view.zoom) * 0.5f;
  view.panY = (view.canvasSize.y - static_cast<float>(doc.imageH) * view.zoom) * 0.5f;
  view.needFit = false;
}

void Workspace::ensureFog(MapViewState& view, const MapDoc& doc) {
  if (!doc.fog.enabled || doc.imageW <= 0) return;
  const bool stale = view.maskMap != activeMap_ || view.maskInitial != doc.fog.initialHidden || view.maskEnabled != doc.fog.enabled ||
                     doc.fog.ops.size() < view.maskOps || view.mask.width() == 0;
  if (stale) {
    view.mask.rebuild(doc.fog, doc.imageW, doc.imageH);
    view.maskMap = activeMap_;
    view.maskInitial = doc.fog.initialHidden;
    view.maskEnabled = doc.fog.enabled;
    view.maskOps = doc.fog.ops.size();
    view.fogDirty = true;
  } else if (doc.fog.ops.size() > view.maskOps) {
    for (std::size_t i = view.maskOps; i < doc.fog.ops.size(); ++i) view.mask.apply(doc.fog.ops[i]);
    view.maskOps = doc.fog.ops.size();
    view.fogDirty = true;
  }
}

void Workspace::createMapFromImage(const std::string& absImage) {
  std::string err;
  const std::string rel = project_->importAsset(paths::fromUtf8(absImage), err);
  if (rel.empty()) {
    setStatus(err, true);
    return;
  }
  int w = 0, h = 0, n = 0;
  if (!stbi_info(absImage.c_str(), &w, &h, &n)) {
    setStatus(TR("No se pudo leer la imagen"), true);
    return;
  }
  const std::string name = paths::toUtf8(paths::fromUtf8(absImage).stem());
  const std::string id = project_->createMap(name, rel, w, h);
  open(id);
  mapView_.needFit = true;
  setStatus(TR("Mapa creado: ") + name);
}

void Workspace::exportHexImage(const std::string& mapId, int mode) {
  const MapDoc* doc = project_ ? project_->mapDoc(mapId) : nullptr;
  if (!doc || !doc->hex.enabled) return;
  namespace fs = std::filesystem;
  const HexStyle& hst = doc->hex.st();
  HexImage img;
  if (mode == 2) {
    // los tiles a resolución original, solo los que se usan; la imagen sale de ~4096 px de ancho como máximo
    const HexTileFolder folder = HexTileFolder::scan(hexTilesDir(project_->root(), doc->hex));
    HexTileSet set;
    set.style = &hst;
    set.rgba.resize(hst.tileCount());
    for (int r = 0; r < doc->hex.rows; ++r)
      for (int c = 0; c < doc->hex.cols; ++c) {
        const HexCell cell = doc->hex.at(c, r);
        const std::size_t idx = hst.tileIndex(cell);
        if (idx >= set.rgba.size() || !set.rgba[idx].empty()) continue;
        int w = 0, h = 0;
        std::vector<unsigned char> px;
        if (!loadHexTileFull(folder, hst, cell, w, h, px)) continue;
        if (set.w == 0) {
          set.w = w;
          set.h = h;
        }
        if (w == set.w && h == set.h) set.rgba[idx] = std::move(px);
      }
    if (set.w == 0) {
      setStatus(TR("No se encontraron los tiles en ") + doc->hex.tiles, true);
      return;
    }
    const float native = static_cast<float>(set.w) / doc->hex.tileBox().first;  // escala a la que 1 px de tile = 1 px de salida
    img = renderHexImageTiles(doc->hex, std::min(native, 4096.0f / std::max(1.0f, doc->hex.pixelWidth())), set);
  } else {
    img = renderHexImage(doc->hex, 2048.0f / std::max(1.0f, doc->hex.pixelWidth()), mode == 1);  // ~2048 px de ancho
  }
  if (img.w <= 0) return;
  const Entity* e = project_->index().find(mapId);
  const std::string rel = "assets/" + text::slugify(e ? e->name : std::string("mapa")) + (mode == 2 ? "-tiles.png" : mode == 1 ? "-hex.png" : "-guia.png");
  const fs::path abs = project_->root() / paths::fromUtf8(rel);
  std::error_code ec;
  fs::create_directories(abs.parent_path(), ec);
  std::ofstream out(abs, std::ios::binary);
  if (!out) {
    setStatus(TR("No se pudo escribir ") + rel, true);
    return;
  }
  stbi_write_png_to_func([](void* ctx, void* data, int size) { static_cast<std::ofstream*>(ctx)->write(static_cast<const char*>(data), size); }, &out, img.w,
                         img.h, 4, img.rgba.data(), img.w * 4);
  out.close();
  setStatus(TR("Imagen exportada: ") + rel + " (" + std::to_string(img.w) + "x" + std::to_string(img.h) + ")");
}

// Aplica la herramienta hexagonal activa (pincel o relleno) en la celda (col, fila). true si cambió algo.
bool Workspace::hexApplyTool(const std::string& mapId, int col, int row) {
  const MapDoc* docPtr = project_ ? project_->mapDoc(mapId) : nullptr;
  if (!docPtr || !docPtr->hex.enabled || !docPtr->hex.inBounds(col, row)) return false;
  MapViewState& v = mapView_;
  MapDoc after = *docPtr;
  if (v.tool == Tool::Zone) {
    int zi = -1;
    for (std::size_t k = 0; k < after.hex.zones.size(); ++k)
      if (after.hex.zones[k].id == v.zonePaint) zi = static_cast<int>(k);
    if (zi < 0) return false;
    if (v.zoneFillMode) {
      if (after.hex.fillZone(zi, col, row, v.zonePaintLevel) == 0) return false;
      project_->editMap(mapId, after, "Rellenar zona");
      project_->sealMerge();
      return true;
    }
    bool changed = false;
    for (const auto& cell : after.hex.disk(col, row, v.hexBrush)) changed |= after.hex.paintZone(zi, cell.first, cell.second, v.zonePaintLevel);
    if (!changed) return false;
    project_->editMap(mapId, after, "Pintar zona", "hexzone");
    v.hexPainting = true;
    return true;
  }
  if (v.tool == Tool::Road || v.tool == Tool::River) {
    const bool river = v.tool == Tool::River;
    const std::string kind = river ? "river" : "road";
    MapHex& hx = after.hex;
    if (v.routeActive.empty()) {  // primer paso del arrastre: continúa una ruta del mismo tipo si se empieza en uno de sus extremos
      if (!river && MapHex::isWater(hx.at(col, row))) return false;  // los caminos no empiezan en el agua
      int found = -1;
      for (std::size_t i = 0; i < hx.routes.size(); ++i) {
        const MapRoute& ro = hx.routes[i];
        if (ro.kind == kind && !ro.cells.empty() && (ro.cells.front() == std::make_pair(col, row) || ro.cells.back() == std::make_pair(col, row))) found = static_cast<int>(i);
      }
      if (found >= 0) {
        MapRoute& ro = hx.routes[static_cast<std::size_t>(found)];
        if (ro.cells.front() == std::make_pair(col, row) && ro.cells.back() != std::make_pair(col, row)) std::reverse(ro.cells.begin(), ro.cells.end());
        v.routeActive = ro.id;
      } else {
        MapRoute ro;
        ro.id = newId("rt");
        ro.kind = kind;
        int n = 1;
        for (const MapRoute& o : hx.routes) n += o.kind == kind ? 1 : 0;
        const std::string base = river ? TR("Río") : TR("Camino");
        auto taken = [&](const std::string& name) {
          for (const MapRoute& o : hx.routes)
            if (o.name == name) return true;
          return false;
        };
        while (taken(base + " " + std::to_string(n))) ++n;
        ro.name = base + " " + std::to_string(n);
        ro.cells.emplace_back(col, row);
        v.routeActive = ro.id;
        hx.routes.push_back(std::move(ro));
      }
      project_->editMap(mapId, after, river ? "Trazar río" : "Trazar camino", "hexroute");
      v.hexPainting = true;
      return true;
    }
    std::size_t idx = hx.routes.size();
    for (std::size_t i = 0; i < hx.routes.size(); ++i)
      if (hx.routes[i].id == v.routeActive) idx = i;
    if (idx >= hx.routes.size()) {
      v.routeActive.clear();
      return false;
    }
    if (!hx.routeAppend(idx, col, row)) return false;
    project_->editMap(mapId, after, river ? "Trazar río" : "Trazar camino", "hexroute");
    v.hexPainting = true;
    return true;
  }
  if (v.tool == Tool::RouteErase) {
    MapHex& hx = after.hex;
    bool changed = false;
    if (ImGui::GetIO().KeyCtrl) {  // Ctrl: borra la ruta entera que pasa por la celda
      const int ri = hx.routeAt(col, row);
      if (ri >= 0) {
        hx.routes.erase(hx.routes.begin() + ri);
        changed = true;
      }
    } else {
      changed = hx.removeFromRoutes(col, row);
    }
    if (!changed) return false;
    project_->editMap(mapId, after, "Quitar camino o río", "hexrouteerase");
    v.hexPainting = true;
    return true;
  }
  const HexBrush brush = hexBrushOf(v);
  if (v.tool == Tool::Fill) {
    if (after.hex.floodFill(col, row, brush) == 0) return false;
    project_->editMap(mapId, after, "Rellenar terreno");
    project_->sealMerge();
    return true;
  }
  bool changed = false;
  for (const auto& cell : after.hex.disk(col, row, v.hexBrush)) changed |= after.hex.paint(cell.first, cell.second, brush);
  if (!changed) return false;
  project_->editMap(mapId, after, "Pintar terreno", "hexpaint");  // las celdas de una pincelada comparten un paso de undo
  v.hexPainting = true;
  return true;
}

bool Workspace::showOnMap(const std::string& entityId) {
  const Entity* e = project_ ? project_->index().find(entityId) : nullptr;
  if (!e || !e->fields.is_object() || !e->fields.contains("cell") || !e->fields["cell"].is_string()) return false;
  const std::string text = e->fields["cell"].get<std::string>();
  // la casilla puede ser un rango («AS14–AS16», «P–T × 11–14»): se toma la primera coordenada que haya
  std::string token;
  for (std::size_t i = 0; i < text.size() && token.empty(); ++i) {
    if (text[i] < 'A' || text[i] > 'Z') continue;
    std::size_t j = i;
    while (j < text.size() && text[j] >= 'A' && text[j] <= 'Z') ++j;
    std::size_t k = j;
    while (k < text.size() && text[k] >= '0' && text[k] <= '9') ++k;
    if (k > j) token = text.substr(i, k - i);
    i = std::max(j, k) - 1;
  }
  if (token.empty()) return false;
  // el mapa hexagonal: el activo si lo es, y si no el primero que haya
  std::string mapId;
  auto isHex = [&](const std::string& id) {
    const MapDoc* md = project_->mapDoc(id);
    return md && md->hex.enabled;
  };
  if (!activeMap_.empty() && isHex(activeMap_)) mapId = activeMap_;
  else
    for (const auto& id : project_->index().idsByType("map"))
      if (isHex(id)) {
        mapId = id;
        break;
      }
  if (mapId.empty()) return false;
  int c = 0, r = 0;
  if (!project_->mapDoc(mapId)->hex.parseCellName(token, c, r)) return false;
  open(mapId);
  mapView_.focusCol = c;
  mapView_.focusRow = r;
  mapView_.focusFrames = 6;
  mapView_.needFit = false;
  mapView_.fitFrames = 0;
  return true;
}

void Workspace::addPartyTokens(const std::string& mapId) {
  const MapDoc* cur = project_->mapDoc(mapId);
  if (!cur) return;
  MapDoc doc = *cur;
  const float base = doc.grid.type != "none" ? doc.grid.size : static_cast<float>(std::max(doc.imageW, doc.imageH)) / 40.0f;
  float x = static_cast<float>(doc.imageW) * 0.5f, y = static_cast<float>(doc.imageH) * 0.5f;
  int n = 0;
  for (const auto& pid : project_->index().idsByType("pc")) {
    const Entity* e = project_->index().find(pid);
    if (!e) continue;
    const bool exists = std::any_of(doc.tokens.begin(), doc.tokens.end(), [&](const MapToken& t) { return t.entity == pid; });
    if (exists) continue;
    MapToken t;
    t.id = newId("t");
    t.entity = pid;
    t.label = e->name;
    t.x = x + static_cast<float>(n) * base * 1.1f;
    t.y = y;
    t.color = "#4aa3e0";
    doc.tokens.push_back(t);
    ++n;
  }
  project_->editMap(mapId, doc, "Agregar party al mapa");
  project_->sealMerge();
  setStatus(std::to_string(n) + TR(" personajes agregados al mapa"));
}

// ------------------------------------------------------------------------------------------ panel del mapa (DM)

void Workspace::drawMapPanel() {
  if (!beginPanel("Mapa", &showMap_, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
    ImGui::End();
    return;
  }
  const Entity* me = activeMap_.empty() ? nullptr : project_->index().find(activeMap_);
  if (!me || me->type != "map") {
    ImGui::TextDisabled(TR("No hay un mapa activo."));
    if (ImGui::Button(TR("Nuevo mapa desde imagen…"))) requestImage(DialogPurpose::NewMapImage);
    ImGui::SameLine();
    if (ImGui::Button(TR("Nuevo mapa hexagonal…"))) openHexPopup_ = true;
    ImGui::SameLine();
    const auto& maps = project_->index().idsByType("map");
    if (!maps.empty() && ImGui::BeginCombo("##pick", TR("Abrir mapa…"))) {
      for (const auto& id : maps)
        if (ImGui::Selectable(project_->index().find(id)->name.c_str())) open(id);
      ImGui::EndCombo();
    }
    ImGui::TextDisabled(TR("También podés arrastrar una imagen al panel o elegir un mapa en el Navegador."));
    ImGui::End();
    return;
  }
  const MapDoc* docPtr = project_->mapDoc(activeMap_);
  if (!docPtr) {
    ImGui::End();
    return;
  }
  const MapDoc doc = *docPtr;
  MapViewState& v = mapView_;

  // barra de herramientas
  struct ToolBtn {
    Tool t;
    const char* label;
    const char* tip;
  };
  static const ToolBtn tools[] = {
      {Tool::Select, "Mover", "Seleccionar / mover (V)"},     {Tool::Pan, "Mano", "Desplazar (H o botón central)"},
      {Tool::Pen, "Lápiz", "Dibujo libre (P)"},               {Tool::Erase, "Borrar", "Borrar trazos (E)"},
      {Tool::Pin, "Pin", "Colocar pin (I)"},                  {Tool::Token, "Ficha@@token", "Colocar ficha (T)"},
      {Tool::Measure, "Regla", "Medir distancias (M)"},       {Tool::FogReveal, "Revelar", "Revelar niebla con pincel (R)"},
      {Tool::FogHide, "Ocultar", "Ocultar con pincel (O)"},   {Tool::FogRectReveal, "Rev. zona", "Revelar un rectángulo"},
      {Tool::FogRectHide, "Ocu. zona", "Ocultar un rectángulo"},
      {Tool::Terrain, "Terreno", "Pintar terreno hexagonal (B)"}, {Tool::Fill, "Rellenar", "Rellenar la zona contigua del mismo terreno (G)"},
      {Tool::Zone, "Zonas", "Pintar zonas de influencia de los Soberanos (Z)"},
      {Tool::Road, "Camino", "Trazar un camino: elige la casilla inicial y arrastra por las que quieres conectar (C)"},
      {Tool::River, "Río", "Trazar un río: elige la casilla inicial y arrastra por las que quieres conectar (W)"},
      {Tool::RouteErase, "Quitar", "Quitar tramos de caminos y ríos arrastrando (Ctrl+clic: la ruta entera) (X)"},
  };
  const ImGuiIO& io = ImGui::GetIO();
  if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput) {
    if (ImGui::IsKeyPressed(ImGuiKey_V, false)) v.tool = Tool::Select;
    if (ImGui::IsKeyPressed(ImGuiKey_H, false)) v.tool = Tool::Pan;
    if (ImGui::IsKeyPressed(ImGuiKey_P, false)) v.tool = Tool::Pen;
    if (ImGui::IsKeyPressed(ImGuiKey_E, false)) v.tool = Tool::Erase;
    if (ImGui::IsKeyPressed(ImGuiKey_I, false)) v.tool = Tool::Pin;
    if (ImGui::IsKeyPressed(ImGuiKey_T, false)) v.tool = Tool::Token;
    if (ImGui::IsKeyPressed(ImGuiKey_M, false)) v.tool = Tool::Measure;
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) v.tool = Tool::FogReveal;
    if (ImGui::IsKeyPressed(ImGuiKey_O, false)) v.tool = Tool::FogHide;
    if ((doc.hex.enabled || doc.dungeon.is_object()) && ImGui::IsKeyPressed(ImGuiKey_B, false)) v.tool = Tool::Terrain;
    if ((doc.hex.enabled || doc.dungeon.is_object()) && ImGui::IsKeyPressed(ImGuiKey_G, false)) v.tool = Tool::Fill;
    if (doc.hex.enabled && !doc.hex.zones.empty() && ImGui::IsKeyPressed(ImGuiKey_Z, false) && !io.KeyCtrl) v.tool = Tool::Zone;
    if (doc.hex.enabled && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) v.tool = Tool::Road;
    if (doc.hex.enabled && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_W, false)) v.tool = Tool::River;
    if (doc.hex.enabled && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_X, false)) v.tool = Tool::RouteErase;
    if (doc.hex.enabled && ImGui::IsKeyPressed(ImGuiKey_LeftBracket, false)) v.hexRot = static_cast<char>('0' + (v.hexRot - '0' + 5) % 6);
    if (doc.hex.enabled && ImGui::IsKeyPressed(ImGuiKey_RightBracket, false)) v.hexRot = static_cast<char>('0' + (v.hexRot - '0' + 1) % 6);
    if (doc.dungeon.is_object() && ImGui::IsKeyPressed(ImGuiKey_LeftBracket, false)) v.dgRot = (v.dgRot + 3) % 4;
    if (doc.dungeon.is_object() && ImGui::IsKeyPressed(ImGuiKey_RightBracket, false)) v.dgRot = (v.dgRot + 1) % 4;
    if (chordPressed("fit_map")) v.needFit = true;
  }
  for (const auto& b : tools) {
    const bool dgDoc = doc.dungeon.is_object();  // los planos de mazmorra reutilizan Terreno y Rellenar para editarse
    if ((b.t == Tool::Terrain || b.t == Tool::Fill) && !doc.hex.enabled && !dgDoc) continue;
    if (b.t == Tool::Zone && (!doc.hex.enabled || doc.hex.zones.empty())) continue;
    if ((b.t == Tool::Road || b.t == Tool::River || b.t == Tool::RouteErase) && !doc.hex.enabled) continue;
    const bool on = v.tool == b.t;
    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const bool plano = dgDoc && !doc.hex.enabled && b.t == Tool::Terrain;
    if (ImGui::Button(TR(plano ? "Plano" : b.label))) v.tool = b.t;
    if (on) ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR(plano ? "Editar el plano de la mazmorra: suelos, puertas y objetos (B)" : b.tip));
    ImGui::SameLine();
  }
  if (ImGui::Button(TR("Ajustar"))) v.needFit = true;
  ImGui::SameLine();
  ImGui::Checkbox(TR("Imán"), &v.snap);
  ImGui::SameLine();
  ImGui::Text("%.0f%%", v.zoom * 100.0f);

  // panel lateral + lienzo
  const float sideW = ImGui::GetFontSize() * 15;
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  ImGui::BeginChild("##canvas", ImVec2(avail.x - sideW - ImGui::GetStyle().ItemSpacing.x, 0), ImGuiChildFlags_Borders,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  drawMapCanvas(activeMap_, v, false);
  ImGui::EndChild();
  ImGui::SameLine();
  ImGui::BeginChild("##inspector", ImVec2(0, 0), ImGuiChildFlags_None);
  drawMapInspector(activeMap_, doc);
  ImGui::EndChild();
  ImGui::End();
}

// ------------------------------------------------------------------------------------------ lienzo

void Workspace::drawMapCanvas(const std::string& mapId, MapViewState& v, bool player) {
  const MapDoc* docPtr = project_->mapDoc(mapId);
  if (!docPtr) return;
  const MapDoc& doc = *docPtr;
  const ImGuiIO& io = ImGui::GetIO();
  ImDrawList* dl = ImGui::GetWindowDrawList();

  v.canvasPos = ImGui::GetCursorScreenPos();
  v.canvasSize = ImGui::GetContentRegionAvail();
  if (v.canvasSize.x < 10 || v.canvasSize.y < 10) return;
  const ImVec2 cp = v.canvasPos;
  const ImVec2 cs = v.canvasSize;

  // imagen de fondo
  const bool hexOnly = doc.hex.enabled && doc.image.empty();
  static const Texture noTex;
  const bool liveDg = !hexOnly && dungeonLiveSync(mapId, doc, player);  // plano de mazmorra editable: se dibuja desde memoria
  const Texture& tex = hexOnly || liveDg ? noTex : images_.get(doc.image, 0);
  if (tex.ready() && (doc.imageW != tex.srcW || doc.imageH != tex.srcH) && !player) {
    MapDoc fixed = doc;
    fixed.imageW = tex.srcW;
    fixed.imageH = tex.srcH;
    project_->applyMapDoc(mapId, fixed);  // dato derivado: sin historial de undo
    return;
  }
  // Ajuste a la ventana: se repite unos frames porque el tamaño del lienzo se asienta tras el primer layout
  if (v.needFit) {
    fitMap(v, doc);
    v.fitFrames = 4;
  } else if (v.fitFrames > 0) {
    const float oldZoom = v.zoom;
    fitMap(v, doc);
    (void)oldZoom;
    --v.fitFrames;
  }

  // «Ver en el mapa»: centra la vista en el hexágono pedido (con un zoom en que se lea el terreno)
  if (!player && v.focusFrames > 0 && doc.hex.enabled && doc.hex.inBounds(v.focusCol, v.focusRow)) {
    v.needFit = false;
    v.fitFrames = 0;
    const auto ctr = doc.hex.center(v.focusCol, v.focusRow);
    v.zoom = std::clamp(std::max(v.zoom, 56.0f / (doc.hex.size * MapHex::kSqrt3)), 0.02f, 40.0f);
    v.panX = cs.x * 0.5f - ctr.first * v.zoom;
    v.panY = cs.y * 0.5f - ctr.second * v.zoom;
    --v.focusFrames;
  }

  ImGui::InvisibleButton("##mapcanvas", cs, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();

  auto toScreen = [&](float x, float y) { return ImVec2(cp.x + v.panX + x * v.zoom, cp.y + v.panY + y * v.zoom); };
  auto toImage = [&](ImVec2 s) { return ImVec2((s.x - cp.x - v.panX) / v.zoom, (s.y - cp.y - v.panY) / v.zoom); };

  dl->PushClipRect(cp, ImVec2(cp.x + cs.x, cp.y + cs.y), true);
  dl->AddRectFilled(cp, ImVec2(cp.x + cs.x, cp.y + cs.y), player ? IM_COL32(0, 0, 0, 255) : IM_COL32(20, 20, 24, 255));

  const float W = static_cast<float>(doc.imageW), H = static_cast<float>(doc.imageH);
  if (hexOnly) {
    // el fondo es la capa hexagonal (se dibuja más abajo)
  } else if (liveDg) {
    dl->AddImage(static_cast<ImTextureID>(dgLive_.tex), toScreen(0, 0), toScreen(W, H));
  } else if (tex.ready()) {
    dl->AddImage(static_cast<ImTextureID>(tex.id), toScreen(0, 0), toScreen(W, H));
  } else if (tex.failed) {
    dl->AddText(ImVec2(cp.x + 10, cp.y + 10), IM_COL32(255, 120, 120, 255), (std::string(TR("No se pudo cargar la imagen: ")) + doc.image).c_str());
  } else {
    dl->AddText(ImVec2(cp.x + 10, cp.y + 10), IM_COL32(200, 200, 200, 255), TR("Cargando imagen…"));
  }

  // ---- interacción (solo DM)
  const ImVec2 mouse = io.MousePos;
  const ImVec2 mi = toImage(mouse);
  if (hovered && !player) {
    if (io.MouseWheel != 0.0f) {
      const float f = std::pow(1.15f, io.MouseWheel);
      const float nz = std::clamp(v.zoom * f, 0.02f, 40.0f);
      v.panX = (mouse.x - cp.x) - (mouse.x - cp.x - v.panX) * (nz / v.zoom);
      v.panY = (mouse.y - cp.y) - (mouse.y - cp.y - v.panY) * (nz / v.zoom);
      v.zoom = nz;
    }
  }
  if (hovered && !player && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
    v.panX += io.MouseDelta.x;
    v.panY += io.MouseDelta.y;
  }
  const bool panTool = v.tool == Tool::Pan || (hovered && io.KeyAlt);
  if (!player && active && panTool && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
    v.panX += io.MouseDelta.x;
    v.panY += io.MouseDelta.y;
  }

  const float tokenBase = doc.grid.type != "none" ? doc.grid.size : std::max(W, H) / 40.0f;
  auto tokenRadius = [&](const MapToken& t) { return t.size * tokenBase * 0.5f; };
  auto hitToken = [&](ImVec2 imgPos) -> const MapToken* {
    for (auto it = doc.tokens.rbegin(); it != doc.tokens.rend(); ++it) {
      const float dx = imgPos.x - it->x, dy = imgPos.y - it->y;
      if (dx * dx + dy * dy <= tokenRadius(*it) * tokenRadius(*it)) return &*it;
    }
    return nullptr;
  };
  auto hitPin = [&](ImVec2 screenPos) -> const MapPin* {
    for (auto it = doc.pins.rbegin(); it != doc.pins.rend(); ++it) {
      const ImVec2 s = toScreen(it->x, it->y);
      if (std::fabs(screenPos.x - s.x) < 14 && screenPos.y > s.y - 26 && screenPos.y < s.y + 8) return &*it;
    }
    return nullptr;
  };
  auto snapPoint = [&](float x, float y) {
    if (v.snap && doc.hex.enabled) {  // al centro del hexágono
      int hc = 0, hr = 0;
      if (!doc.hex.pixelToCell(x, y, hc, hr)) return ImVec2(x, y);
      const auto ctr = doc.hex.center(hc, hr);
      return ImVec2(ctr.first, ctr.second);
    }
    if (!v.snap || doc.grid.type != "square" || doc.grid.size <= 1) return ImVec2(x, y);
    const float s = doc.grid.size;
    return ImVec2(std::floor((x - doc.grid.offsetX) / s) * s + doc.grid.offsetX + s * 0.5f,
                  std::floor((y - doc.grid.offsetY) / s) * s + doc.grid.offsetY + s * 0.5f);
  };

  v.hoverCol = v.hoverRow = -1;
  if (!player && hovered && doc.hex.enabled) {
    int hc = 0, hr = 0;
    if (doc.hex.pixelToCell(mi.x, mi.y, hc, hr)) {
      v.hoverCol = hc;
      v.hoverRow = hr;
    }
  }
  // plano de mazmorra: la casilla cuadrada de 64 px bajo el cursor (y dónde cae dentro de ella)
  v.dgCols = v.dgRows = 0;
  float dgFx = 0.5f, dgFy = 0.5f;
  if (!player && doc.dungeon.is_object()) {
    const int pc = static_cast<int>(W / static_cast<float>(kDungeonCellPx)), pr = static_cast<int>(H / static_cast<float>(kDungeonCellPx));
    v.dgCols = pc;
    v.dgRows = pr;
    const float cx = mi.x / static_cast<float>(kDungeonCellPx), cy = mi.y / static_cast<float>(kDungeonCellPx);
    if (hovered && mi.x >= 0 && mi.y >= 0 && cx < static_cast<float>(pc) && cy < static_cast<float>(pr)) {
      v.hoverCol = static_cast<int>(cx);
      v.hoverRow = static_cast<int>(cy);
      dgFx = cx - std::floor(cx);
      dgFy = cy - std::floor(cy);
    }
  }
  if (!player && doc.hex.enabled && v.testHoverCol >= 0 && doc.hex.inBounds(v.testHoverCol, v.testHoverRow)) {  // pruebas: hover forzado
    v.hoverCol = v.testHoverCol;
    v.hoverRow = v.testHoverRow;
  }
  const bool snapHexPins = doc.hex.enabled && v.snap && !io.KeyShift;

  if (!player && hovered) {
    switch (v.tool) {
      case Tool::Select:
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt) {
          const MapToken* t = hitToken(mi);
          const MapPin* p = t ? nullptr : hitPin(mouse);
          if (t) {
            v.selKind = SelKind::Token;
            v.selId = t->id;
            v.dragging = true;
            v.dragGrab = ImVec2(t->x - mi.x, t->y - mi.y);
            if (!t->entity.empty() && io.KeyCtrl) open(t->entity);
          } else if (p) {
            v.selKind = SelKind::Pin;
            v.selId = p->id;
            v.dragging = true;
            v.dragGrab = ImVec2(p->x - mi.x, p->y - mi.y);
            if (io.KeyCtrl && !p->target.empty()) open(p->target);
          } else if (const int ri = doc.hex.enabled && v.hoverCol >= 0 ? doc.hex.routeAt(v.hoverCol, v.hoverRow) : -1; ri >= 0) {
            v.selKind = SelKind::Route;  // camino o río bajo el cursor
            v.selId = doc.hex.routes[static_cast<std::size_t>(ri)].id;
          } else {
            v.selKind = SelKind::None;
            v.selId.clear();
          }
        }
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
          if (v.selKind == SelKind::Pin) {
            for (const auto& p : doc.pins)
              if (p.id == v.selId && !p.target.empty()) open(p.target);
          } else if (v.selKind == SelKind::Token) {
            for (const auto& t : doc.tokens)
              if (t.id == v.selId && !t.entity.empty()) open(t.entity);
          }
        }
        break;
      case Tool::Pen:
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
          v.drawing = true;
          v.stroke.clear();
          v.stroke.push_back({mi.x, mi.y});
        }
        break;
      case Tool::Pin:
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
          MapDoc after = doc;
          MapPin p;
          p.id = newId("p");
          const ImVec2 sp = snapHexPins ? snapPoint(mi.x, mi.y) : mi;
          p.x = sp.x;
          p.y = sp.y;
          p.icon = v.newPinIcon;
          p.label = TR("Nuevo pin");
          after.pins.push_back(p);
          project_->editMap(mapId, after, "Agregar pin");
          project_->sealMerge();
          v.selKind = SelKind::Pin;
          v.selId = p.id;
          v.tool = Tool::Select;
        }
        break;
      case Tool::Token:
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
          MapDoc after = doc;
          MapToken t;
          t.id = newId("t");
          const ImVec2 sp = snapPoint(mi.x, mi.y);
          t.x = sp.x;
          t.y = sp.y;
          t.label = TR("Ficha@@token");
          after.tokens.push_back(t);
          project_->editMap(mapId, after, "Agregar ficha");
          project_->sealMerge();
          v.selKind = SelKind::Token;
          v.selId = t.id;
          v.tool = Tool::Select;
        }
        break;
      case Tool::Measure:
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
          v.measuring = true;
          v.measA = mi;
          v.measB = mi;
        }
        break;
      case Tool::Erase:
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          const float rad = 10.0f / v.zoom;
          for (std::size_t i = 0; i < doc.strokes.size(); ++i) {
            const auto& pts = doc.strokes[i].points;
            bool hit = false;
            for (std::size_t k = 0; k + 1 < pts.size() && !hit; ++k)
              hit = distToSegment(mi, ImVec2(pts[k][0], pts[k][1]), ImVec2(pts[k + 1][0], pts[k + 1][1])) <= rad + doc.strokes[i].width * 0.5f;
            if (pts.size() == 1) hit = std::hypot(mi.x - pts[0][0], mi.y - pts[0][1]) <= rad;
            if (hit) {
              MapDoc after = doc;
              after.strokes.erase(after.strokes.begin() + static_cast<std::ptrdiff_t>(i));
              project_->editMap(mapId, after, "Borrar trazo", "erase");
              v.hexPainting = true;  // se sella al soltar el ratón: cada pasada de la goma es un paso de undo
              break;
            }
          }
        }
        break;
      case Tool::FogReveal:
      case Tool::FogHide:
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && doc.fog.enabled) {
          const float spacing = v.brush * 0.3f;
          if (std::hypot(mi.x - v.lastFog[0], mi.y - v.lastFog[1]) >= spacing) {
            MapDoc after = doc;
            FogOp op;
            op.shape = FogOp::Shape::Circle;
            op.reveal = v.tool == Tool::FogReveal;
            op.x = mi.x;
            op.y = mi.y;
            op.r = v.brush;
            after.fog.ops.push_back(op);
            project_->editMap(mapId, after, op.reveal ? "Revelar niebla" : "Ocultar niebla", "fog");
            v.lastFog = {mi.x, mi.y};
          }
        }
        break;
      case Tool::FogRectReveal:
      case Tool::FogRectHide:
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && doc.fog.enabled) {
          v.rectDragging = true;
          v.rectA = mi;
        }
        break;
      case Tool::Terrain:
        if (v.dgCols > 0 && !io.KeyAlt && v.hoverCol >= 0) {
          if (io.KeyCtrl) {  // cuentagotas: toma el suelo (o el objeto) de la casilla
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
              const DungeonPlan pl = dungeonPlanFromJson(doc.dungeon.contains("plan") ? doc.dungeon["plan"] : Json());
              const std::string* objName = nullptr;
              for (const DungeonObj& o : pl.objs)
                if (o.c == v.hoverCol && o.r == v.hoverRow) objName = &o.tile;
              if (v.dgMode == MapViewState::DgMode::Object && objName) v.dgObj = *objName;
              else if (pl.isFloor(v.hoverCol, v.hoverRow)) {
                v.dgFloor = static_cast<int>(pl.at(v.hoverCol, v.hoverRow));
                v.dgMode = MapViewState::DgMode::Floor;
              }
            }
          } else if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            dungeonApplyTool(mapId, v.hoverCol, v.hoverRow, dgFx, dgFy, ImGui::IsMouseClicked(ImGuiMouseButton_Left));
          }
        } else if (doc.hex.enabled && !io.KeyAlt && v.hoverCol >= 0) {
          if (io.KeyCtrl) {  // cuentagotas
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
              const HexCell hc = doc.hex.at(v.hoverCol, v.hoverRow);
              v.hexBiome = hc.biome;
              v.hexFeature = hc.feature;
              v.hexRot = hc.rot;
            }
          } else if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            hexApplyTool(mapId, v.hoverCol, v.hoverRow);
          }
        }
        break;
      case Tool::Fill:
        if (v.dgCols > 0 && !io.KeyAlt && v.hoverCol >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) dungeonApplyTool(mapId, v.hoverCol, v.hoverRow, dgFx, dgFy, true);
        else if (doc.hex.enabled && !io.KeyAlt && v.hoverCol >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) hexApplyTool(mapId, v.hoverCol, v.hoverRow);
        break;
      case Tool::Zone:
        if (doc.hex.enabled && !io.KeyAlt && v.hoverCol >= 0) {
          if (io.KeyCtrl) {  // cuentagotas: toma la zona y el nivel de la celda
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
              int lv = 0;
              const int zi = doc.hex.zoneOwner(v.hoverCol, v.hoverRow, &lv);
              if (zi >= 0) {
                v.zonePaint = doc.hex.zones[static_cast<std::size_t>(zi)].id;
                v.zonePaintLevel = lv;
              }
            }
          } else if (v.zoneFillMode ? ImGui::IsMouseClicked(ImGuiMouseButton_Left) : ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            hexApplyTool(mapId, v.hoverCol, v.hoverRow);
          }
        }
        break;
      case Tool::Road:
      case Tool::River:
      case Tool::RouteErase:
        if (doc.hex.enabled && !io.KeyAlt && v.hoverCol >= 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left)) hexApplyTool(mapId, v.hoverCol, v.hoverRow);
        break;
      default: break;
    }
  }

  // arrastres en curso
  if (!player) {
    if (v.dragging && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      MapDoc after = doc;
      if (v.selKind == SelKind::Token) {
        for (auto& t : after.tokens)
          if (t.id == v.selId) {
            const ImVec2 p = (io.KeyShift || !v.snap) ? ImVec2(mi.x + v.dragGrab.x, mi.y + v.dragGrab.y) : snapPoint(mi.x + v.dragGrab.x, mi.y + v.dragGrab.y);
            t.x = p.x;
            t.y = p.y;
          }
        project_->editMap(mapId, after, "Mover ficha", "drag:" + v.selId);
      } else if (v.selKind == SelKind::Pin) {
        for (auto& p : after.pins)
          if (p.id == v.selId) {
            const ImVec2 q = snapHexPins ? snapPoint(mi.x + v.dragGrab.x, mi.y + v.dragGrab.y) : ImVec2(mi.x + v.dragGrab.x, mi.y + v.dragGrab.y);
            p.x = q.x;
            p.y = q.y;
          }
        project_->editMap(mapId, after, "Mover pin", "drag:" + v.selId);
      }
    }
    if (v.dragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
      v.dragging = false;
      project_->sealMerge();
    }
    if (v.drawing) {
      if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const auto& last = v.stroke.back();
        if (std::hypot(mi.x - last[0], mi.y - last[1]) * v.zoom > 2.5f) v.stroke.push_back({mi.x, mi.y});
      }
      if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        v.drawing = false;
        if (!v.stroke.empty()) {
          MapDoc after = doc;
          MapStroke s;
          s.color = v.penColor;
          s.width = v.penWidth;
          s.points = v.stroke;
          after.strokes.push_back(std::move(s));
          project_->editMap(mapId, after, "Dibujar");
          project_->sealMerge();
        }
        v.stroke.clear();
      }
    }
    if (v.measuring) {
      v.measB = mi;
      if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        v.measuring = false;
        v.lastMeasurePx = std::hypot(v.measB.x - v.measA.x, v.measB.y - v.measA.y);
      }
    }
    if (v.rectDragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
      v.rectDragging = false;
      MapDoc after = doc;
      FogOp op;
      op.shape = FogOp::Shape::Rect;
      op.reveal = v.tool == Tool::FogRectReveal;
      op.x = std::min(v.rectA.x, mi.x);
      op.y = std::min(v.rectA.y, mi.y);
      op.w = std::fabs(mi.x - v.rectA.x);
      op.h = std::fabs(mi.y - v.rectA.y);
      if (op.w > 2 && op.h > 2) {
        after.fog.ops.push_back(op);
        project_->editMap(mapId, after, op.reveal ? "Revelar zona" : "Ocultar zona");
        project_->sealMerge();
      }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      if (!v.routeActive.empty()) {  // soltó el arrastre: una ruta de una sola celda no existe; la demás queda seleccionada
        const std::string rid = v.routeActive;
        v.routeActive.clear();
        if (const MapDoc* cur = project_->mapDoc(mapId)) {
          const auto it = std::find_if(cur->hex.routes.begin(), cur->hex.routes.end(), [&](const MapRoute& ro) { return ro.id == rid; });
          if (it != cur->hex.routes.end()) {
            if (it->cells.size() < 2) {
              MapDoc after = *cur;
              after.hex.routes.erase(std::remove_if(after.hex.routes.begin(), after.hex.routes.end(), [&](const MapRoute& ro) { return ro.id == rid; }), after.hex.routes.end());
              project_->editMap(mapId, after, "Trazar camino", "hexroute");
            } else {
              v.selKind = SelKind::Route;
              v.selId = rid;
            }
          }
        }
      }
      if (v.hexPainting) {
        project_->sealMerge();
        v.hexPainting = false;
      }
      v.dgStrokeZone = -1;
      if (v.tool == Tool::FogReveal || v.tool == Tool::FogHide) {
        if (v.lastFog[0] > -1e8f) project_->sealMerge();
        v.lastFog = {-1e9f, -1e9f};
      }
    }
    if (hovered && ImGui::IsKeyPressed(ImGuiKey_Delete) && v.selKind != SelKind::None) {
      MapDoc after = doc;
      if (v.selKind == SelKind::Token)
        after.tokens.erase(std::remove_if(after.tokens.begin(), after.tokens.end(), [&](const MapToken& t) { return t.id == v.selId; }), after.tokens.end());
      else if (v.selKind == SelKind::Route)
        after.hex.routes.erase(std::remove_if(after.hex.routes.begin(), after.hex.routes.end(), [&](const MapRoute& ro) { return ro.id == v.selId; }), after.hex.routes.end());
      else
        after.pins.erase(std::remove_if(after.pins.begin(), after.pins.end(), [&](const MapPin& p) { return p.id == v.selId; }), after.pins.end());
      project_->editMap(mapId, after, "Eliminar elemento del mapa");
      project_->sealMerge();
      v.selKind = SelKind::None;
      v.selId.clear();
    }
    // soltar una entidad desde el Navegador
    if (ImGui::BeginDragDropTarget()) {
      if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("ENTITY")) {
        const std::string eid(static_cast<const char*>(pl->Data));
        if (const Entity* de = project_->index().find(eid)) {
          MapDoc after = doc;
          if (de->type == "pc" || de->type == "monster") {
            MapToken t;
            t.id = newId("t");
            t.entity = eid;
            t.label = de->name;
            t.color = de->type == "pc" ? "#4aa3e0" : "#e05a5a";
            const ImVec2 sp = snapPoint(mi.x, mi.y);
            t.x = sp.x;
            t.y = sp.y;
            after.tokens.push_back(t);
            project_->editMap(mapId, after, TR("Agregar ficha de ") + de->name);
          } else {
            MapPin p;
            p.id = newId("p");
            p.x = mi.x;
            p.y = mi.y;
            p.label = de->name;
            p.target = eid;
            p.icon = de->type == "location" ? "city" : de->type == "faction" ? "castle" : de->type == "monster" ? "danger" : "poi";
            after.pins.push_back(p);
            project_->editMap(mapId, after, TR("Agregar pin de ") + de->name);
          }
          project_->sealMerge();
        }
      }
      ImGui::EndDragDropTarget();
    }
    if (hovered) {
      if (v.tool == Tool::Pan || panTool) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
      else if (v.tool == Tool::Pen || v.tool == Tool::Measure) ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
    }
  }

  // ---- terreno hexagonal
  if (doc.hex.enabled) {
    const MapHex& hx = doc.hex;
    if (v.zoneMap != mapId) {  // otro mapa: las zonas arrancan ocultas y todas marcadas
      v.zoneMap = mapId;
      v.showZones = false;
      v.zoneOn.clear();
      for (const MapZone& z : hx.zones) v.zoneOn.insert(z.id);
    }
    const HexStyle& hst = hx.st();
    const bool pointy = hst.pointy;
    const float rs = hx.size * v.zoom;  // radio del hexágono en pantalla
    const ImVec2 va = toImage(cp), vb = toImage(ImVec2(cp.x + cs.x, cp.y + cs.y));
    int c0, c1, r0, r1;
    if (pointy) {
      const float w = MapHex::kSqrt3 * hx.size;
      c0 = std::max(0, static_cast<int>(std::floor((va.x - w * 0.5f) / w)) - 1);
      c1 = std::min(hx.cols - 1, static_cast<int>(std::ceil((vb.x - w * 0.5f) / w)) + 1);
      r0 = std::max(0, static_cast<int>(std::floor((va.y - hx.size) / (1.5f * hx.size))) - 1);
      r1 = std::min(hx.rows - 1, static_cast<int>(std::ceil((vb.y - hx.size) / (1.5f * hx.size))) + 1);
    } else {
      c0 = std::max(0, static_cast<int>(std::floor((va.x - hx.size) / (1.5f * hx.size))) - 1);
      c1 = std::min(hx.cols - 1, static_cast<int>(std::ceil((vb.x - hx.size) / (1.5f * hx.size))) + 1);
      r0 = std::max(0, static_cast<int>(std::floor(va.y / (MapHex::kSqrt3 * hx.size))) - 1);
      r1 = std::min(hx.rows - 1, static_cast<int>(std::ceil(vb.y / (MapHex::kSqrt3 * hx.size))) + 1);
    }
    const bool atlas = hexAtlas_.ensure(hexTilesDir(project_->root(), hx), hst);
    const bool tiled = atlas && rs >= 7.0f;  // más lejos que eso se dibuja el color medio del tile
    const bool detail = rs >= 5.0f;
    const bool lines = v.showHexLines && detail && !tiled;
    const float baseAng = pointy ? 0.5235988f : 0.0f;
    float cosv[6], sinv[6];
    for (int k = 0; k < 6; ++k) {
      cosv[k] = std::cos(baseAng + 1.0471976f * static_cast<float>(k));
      sinv[k] = std::sin(baseAng + 1.0471976f * static_cast<float>(k));
    }
    const auto box = hx.tileBox();
    const ImVec2 half(box.first * 0.5f * v.zoom, box.second * 0.5f * v.zoom);
    const ImTextureID atlasTex = static_cast<ImTextureID>(hexAtlas_.texture());
    // con caminos o ríos y capas sueltas en el atlas: terreno, luego las rutas y encima los dibujos; si no, el tile compuesto de una vez
    const bool layered = tiled && !pointy && !hx.routes.empty();
    auto layerUv = [&](const HexCell& cell, ImVec2& t0, ImVec2& t1, ImVec2& f0, ImVec2& f1) {
      return layered && hexAtlas_.uvTerrain(cell.biome, t0, t1) && hexAtlas_.uvFeature(cell.feature, f0, f1);
    };
    for (int r = r0; r <= r1; ++r)
      for (int c = c0; c <= c1; ++c) {
        const HexCell cell = hx.at(c, r);
        const auto ctr = hx.center(c, r);
        const ImVec2 sc = toScreen(ctr.first, ctr.second);
        ImVec2 uv0, uv1;
        {
          ImVec2 t0, t1, f0, f1;
          if (layerUv(cell, t0, t1, f0, f1)) {
            drawAtlasTile(dl, atlasTex, sc, half, '0', t0, t1);
            continue;
          }
        }
        const bool hasTile = tiled && hexAtlas_.uv(cell, uv0, uv1);
        if (hasTile && !pointy) {
          drawAtlasTile(dl, atlasTex, sc, half, cell.rot, uv0, uv1);
          continue;
        }
        // martins no trae mar ni el tile completo cubre el hexágono: se pone un fondo plano debajo
        ImU32 fill = (atlas && !hasTile) ? hexAtlas_.average(cell) : 0;
        if (fill == 0) fill = hexFill(hst, cell);
        if (detail) {
          ImVec2 pts[6];
          for (int k = 0; k < 6; ++k) pts[k] = ImVec2(sc.x + cosv[k] * rs, sc.y + sinv[k] * rs);
          dl->AddConvexPolyFilled(pts, 6, fill);
          if (lines) dl->AddPolyline(pts, 6, IM_COL32(0, 0, 0, 70), ImDrawFlags_Closed, 1.0f);
        } else {
          dl->AddRectFilled(ImVec2(sc.x - rs * 0.8f, sc.y - rs * 0.87f), ImVec2(sc.x + rs * 0.8f, sc.y + rs * 0.87f), fill);
        }
        if (hasTile) drawAtlasTile(dl, atlasTex, sc, half, cell.rot, uv0, uv1);
      }
    // caminos y ríos: entre el terreno y los dibujos
    if (!hx.routes.empty() && rs >= 2.0f) {
      const float zoom = v.zoom;
      auto drawRun = [&](const MapRoute& ro, std::size_t a, std::size_t b, bool selected) {
        const std::vector<ImVec2> mp = routePath(hx, ro.cells, a, b, ro.river());
        if (mp.size() < 2) return;
        std::vector<ImVec2> pts;
        pts.reserve(mp.size());
        for (const ImVec2& q : mp) pts.push_back(toScreen(q.x, q.y));
        const float w = std::max(1.5f, hx.size * (ro.river() ? 0.30f : 0.19f) * zoom);
        const int n = static_cast<int>(pts.size());
        const unsigned seed = static_cast<unsigned>(std::hash<std::string>{}(ro.id));
        auto stroke = [&](ImU32 col, float width) {
          dl->AddPolyline(pts.data(), n, col, 0, width);
          dl->AddCircleFilled(pts.front(), width * 0.5f, col);
          dl->AddCircleFilled(pts.back(), width * 0.5f, col);
        };
        // tramos cortos y alternados a lo largo de la línea (destellos del agua, huellas del camino)
        auto dashes = [&](ImU32 col, float width, int every, int len, float off) {
          for (int i = 0; i + 1 < n; ++i) {
            const unsigned h = (static_cast<unsigned>(i) * 2654435761u) ^ seed;
            if ((h >> 7) % static_cast<unsigned>(every) != 0) continue;
            const int j = std::min(n - 1, i + len);
            std::vector<ImVec2> seg(pts.begin() + i, pts.begin() + j + 1);
            const float side = ((h >> 13) & 1) ? off : -off;  // la mitad a cada lado del eje
            for (ImVec2& q : seg) {
              const ImVec2 d(pts[static_cast<std::size_t>(j)].x - pts[static_cast<std::size_t>(i)].x, pts[static_cast<std::size_t>(j)].y - pts[static_cast<std::size_t>(i)].y);
              const float dl2 = std::max(1e-3f, std::hypot(d.x, d.y));
              q.x += -d.y / dl2 * side * w;
              q.y += d.x / dl2 * side * w;
            }
            dl->AddPolyline(seg.data(), static_cast<int>(seg.size()), col, 0, width);
          }
        };
        const float bank = std::max(1.0f, 0.22f * w);
        if (selected) stroke(IM_COL32(255, 235, 90, 255), w + bank * 2 + 6.0f);
        if (ro.river()) {
          stroke(IM_COL32(116, 92, 56, 255), w + bank * 2);   // orilla de tierra
          stroke(IM_COL32(150, 128, 78, 255), w + bank * 0.9f);  // borde claro de la orilla
          stroke(IM_COL32(34, 86, 160, 255), w);              // agua profunda
          stroke(IM_COL32(52, 118, 198, 255), w * 0.72f);     // agua
          stroke(IM_COL32(74, 146, 222, 255), w * 0.40f);     // centro más claro
          dashes(IM_COL32(26, 70, 138, 200), std::max(1.0f, w * 0.10f), 3, 3, 0.28f);  // corriente oscura
          dashes(IM_COL32(176, 220, 250, 230), std::max(1.0f, w * 0.09f), 4, 2, 0.12f);  // destellos
        } else {
          stroke(IM_COL32(88, 70, 38, 255), w + bank * 2);    // borde oscuro, con hierba pisada
          stroke(IM_COL32(176, 140, 88, 255), w + bank * 0.7f);  // tierra del borde
          stroke(IM_COL32(204, 168, 112, 255), w);            // camino
          stroke(IM_COL32(222, 192, 140, 255), w * 0.50f);    // centro desgastado
          dashes(IM_COL32(150, 114, 70, 210), std::max(1.0f, w * 0.10f), 3, 1, 0.30f);  // huellas y piedritas
          dashes(IM_COL32(236, 212, 164, 200), std::max(1.0f, w * 0.09f), 4, 2, 0.06f);
        }
      };
      for (int pass = 0; pass < 2; ++pass)  // primero los ríos y luego los caminos (un puente queda por encima del agua)
        for (const MapRoute& ro : hx.routes) {
          if (ro.river() != (pass == 0) || ro.cells.size() < 2) continue;
          const bool selected = !player && v.selKind == SelKind::Route && v.selId == ro.id;
          std::size_t start = 0;
          for (std::size_t i = 0; i <= ro.cells.size(); ++i) {
            const bool cut = i == ro.cells.size() || (!ro.river() && MapHex::isWater(hx.at(ro.cells[i].first, ro.cells[i].second)));
            if (!cut) continue;
            if (i - start >= 2) drawRun(ro, start, i, selected);  // un camino no cruza agua: se parte en tramos
            start = i + 1;
          }
        }
    }
    if (layered) {  // los dibujos (features) por encima de las rutas
      for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1; ++c) {
          const HexCell cell = hx.at(c, r);
          ImVec2 t0, t1, f0, f1;
          if (!layerUv(cell, t0, t1, f0, f1)) continue;
          const auto ctr = hx.center(c, r);
          drawAtlasTile(dl, atlasTex, toScreen(ctr.first, ctr.second), half, cell.rot, f0, f1);
        }
    }
    // zonas de influencia: relleno según el nivel y contorno donde la zona termina
    if (!player && v.showZones && !hx.zones.empty()) {
      const float alphas[4] = {0.0f, 0.17f, 0.32f, 0.5f};
      const float probe = hx.size * 0.866f * 1.2f;
      for (const MapZone& z : hx.zones) {
        if (!v.zoneOn.count(z.id)) continue;
        const ImU32 base = theme::parseHex(z.color, IM_COL32(255, 255, 255, 255));
        for (int r = r0; r <= r1; ++r)
          for (int c = c0; c <= c1; ++c) {
            const int lvl = hx.zoneLevel(z, c, r);
            if (lvl <= 0) continue;
            const auto ctr = hx.center(c, r);
            const ImVec2 sc = toScreen(ctr.first, ctr.second);
            ImVec2 pts[6];
            for (int k = 0; k < 6; ++k) pts[k] = ImVec2(sc.x + cosv[k] * rs, sc.y + sinv[k] * rs);
            dl->AddConvexPolyFilled(pts, 6, withAlpha(base, std::min(1.0f, alphas[lvl] * v.zoneAlpha)));
            if (rs < 4.0f) continue;
            for (int k = 0; k < 6; ++k) {  // la arista k mira hacia la celda vecina en el ángulo medio entre los vértices k y k+1
              const float a = baseAng + 1.0471976f * static_cast<float>(k) + 0.5235988f;
              int nc = -1, nr = -1;
              hx.pixelToCell(ctr.first + std::cos(a) * probe, ctr.second + std::sin(a) * probe, nc, nr);
              const int nl = hx.zoneLevel(z, nc, nr);
              if (nl == 0) dl->AddLine(pts[k], pts[(k + 1) % 6], withAlpha(base, 1.0f), 3.0f);                     // borde exterior de la zona
              else if (lvl == 3 && nl < 3) dl->AddLine(pts[k], pts[(k + 1) % 6], withAlpha(base, 0.8f), 1.6f);  // límite del dominio directo
            }
          }
      }
    }
    // casilla resaltada desde una ficha («Ver en el mapa»): aro que late hasta que se pulsa Esc
    if (!player && v.focusCol >= 0 && hx.inBounds(v.focusCol, v.focusRow)) {
      if (hovered && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        v.focusCol = v.focusRow = -1;
      } else {
        const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f);
        const auto ctr = hx.center(v.focusCol, v.focusRow);
        const ImVec2 sc = toScreen(ctr.first, ctr.second);
        for (int ring = 0; ring < 2; ++ring) {
          const float k = 1.0f + (ring == 0 ? 0.0f : 0.55f * pulse);
          ImVec2 pts[6];
          for (int q = 0; q < 6; ++q) pts[q] = ImVec2(sc.x + cosv[q] * rs * k, sc.y + sinv[q] * rs * k);
          if (ring == 0) dl->AddConvexPolyFilled(pts, 6, IM_COL32(255, 220, 60, static_cast<int>(50 + 70 * pulse)));
          dl->AddPolyline(pts, 6, ring == 0 ? IM_COL32(255, 235, 90, 255) : IM_COL32(255, 235, 90, static_cast<int>(200 * (1.0f - pulse))), ImDrawFlags_Closed,
                          ring == 0 ? 3.5f : 2.0f);
        }
      }
    }
    if (!player && hovered && v.hoverCol >= 0 && v.routeActive.empty() &&
        (v.tool == Tool::Select || v.tool == Tool::Road || v.tool == Tool::River || v.tool == Tool::RouteErase)) {
      const int ri = hx.routeAt(v.hoverCol, v.hoverRow);
      if (ri >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const MapRoute& ro = hx.routes[static_cast<std::size_t>(ri)];
        ImGui::SetTooltip("%s (%s)", ro.name.empty() ? TR("Sin nombre") : ro.name.c_str(), ro.river() ? TR("Río") : TR("Camino"));
      }
    }
    // nombre de la ruta seleccionada, sobre su celda central
    if (!player && v.selKind == SelKind::Route) {
      for (const MapRoute& ro : hx.routes)
        if (ro.id == v.selId && !ro.name.empty() && !ro.cells.empty()) {
          const auto& mid = ro.cells[ro.cells.size() / 2];
          const auto ctr = hx.center(mid.first, mid.second);
          const ImVec2 sc = toScreen(ctr.first, ctr.second);
          const ImVec2 ts = ImGui::CalcTextSize(ro.name.c_str());
          textOutlined(dl, ImVec2(sc.x - ts.x * 0.5f, sc.y - rs * 0.9f - ts.y), IM_COL32(255, 245, 160, 255), ro.name.c_str());
        }
    }
    if (!player && v.hoverCol >= 0 && (v.tool == Tool::Terrain || v.tool == Tool::Fill || v.tool == Tool::Zone || v.tool == Tool::Road || v.tool == Tool::River || v.tool == Tool::RouteErase)) {
      const int br = v.tool == Tool::Terrain || (v.tool == Tool::Zone && !v.zoneFillMode) ? v.hexBrush : 0;  // las herramientas de rutas marcan una sola celda
      for (const auto& cell : hx.disk(v.hoverCol, v.hoverRow, br)) {
        const auto ctr = hx.center(cell.first, cell.second);
        const ImVec2 sc = toScreen(ctr.first, ctr.second);
        ImVec2 pts[6];
        for (int k = 0; k < 6; ++k) pts[k] = ImVec2(sc.x + cosv[k] * rs, sc.y + sinv[k] * rs);
        dl->AddPolyline(pts, 6, IM_COL32(255, 255, 255, 230), ImDrawFlags_Closed, 2.0f);
      }
      // coordenada de la celda bajo el cursor
      const std::string cn = hx.cellName(v.hoverCol, v.hoverRow);
      dl->AddText(ImVec2(cp.x + 8, cp.y + cs.y - 22), IM_COL32(255, 255, 255, 230), cn.c_str());
    }
  }

  // ---- editor de planos de mazmorra: casilla(s) bajo el cursor, lado de la puerta y vista previa del objeto
  if (!player && v.dgCols > 0 && v.hoverCol >= 0 && (v.tool == Tool::Terrain || v.tool == Tool::Fill)) {
    using Mode = MapViewState::DgMode;
    const float cell = static_cast<float>(kDungeonCellPx) * v.zoom;
    const bool single = v.tool == Tool::Fill || v.dgMode == Mode::Door || v.dgMode == Mode::Object;
    const int br = single ? 0 : v.hexBrush;
    const ImVec2 a0 = toScreen(static_cast<float>(v.hoverCol - br) * kDungeonCellPx, static_cast<float>(v.hoverRow - br) * kDungeonCellPx);
    const ImVec2 a1(a0.x + cell * static_cast<float>(2 * br + 1), a0.y + cell * static_cast<float>(2 * br + 1));
    if (v.tool == Tool::Terrain && v.dgMode == Mode::Object) {
      const Texture& ot = images_.get("../Tiles/Dungeon/" + v.dgObj + ".png", 128);
      if (ot.ready()) {
        const ImVec2 uv[4] = {ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1)};
        const ImVec2 q[4] = {a0, ImVec2(a1.x, a0.y), a1, ImVec2(a0.x, a1.y)};
        const int k = v.dgRot & 3;
        dl->AddImageQuad(static_cast<ImTextureID>(ot.id), q[0], q[1], q[2], q[3], uv[(0 - k + 4) % 4], uv[(1 - k + 4) % 4], uv[(2 - k + 4) % 4], uv[(3 - k + 4) % 4],
                         IM_COL32(255, 255, 255, 170));
      }
    }
    dl->AddRect(a0, a1, IM_COL32(255, 255, 255, 230), 0, 0, 2.0f);
    if (v.tool == Tool::Terrain && v.dgMode == Mode::Door) {
      const float m = std::min(std::min(dgFy, 1.0f - dgFy), std::min(dgFx, 1.0f - dgFx));
      const ImVec2 b1(a0.x + cell, a0.y + cell);
      const ImU32 hot = IM_COL32(255, 200, 60, 255);
      if (m == dgFy) dl->AddLine(a0, ImVec2(b1.x, a0.y), hot, 4.0f);
      else if (m == 1.0f - dgFx) dl->AddLine(ImVec2(b1.x, a0.y), b1, hot, 4.0f);
      else if (m == 1.0f - dgFy) dl->AddLine(ImVec2(a0.x, b1.y), b1, hot, 4.0f);
      else dl->AddLine(a0, ImVec2(a0.x, b1.y), hot, 4.0f);
    }
  }

  // ---- fondo: trazos
  if ((v.showStrokes || player)) {
    for (const auto& s : doc.strokes) {
      if (player && s.hidden) continue;
      std::vector<ImVec2> pts;
      pts.reserve(s.points.size());
      for (const auto& p : s.points) pts.push_back(toScreen(p[0], p[1]));
      const ImU32 c = theme::parseHex(s.color, IM_COL32(255, 80, 80, 255));
      if (pts.size() >= 2) dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), c, ImDrawFlags_RoundCornersAll, std::max(1.0f, s.width * v.zoom));
      else if (pts.size() == 1) dl->AddCircleFilled(pts[0], std::max(1.5f, s.width * v.zoom * 0.5f), c);
    }
    if (v.drawing && v.stroke.size() >= 1) {
      std::vector<ImVec2> pts;
      for (const auto& p : v.stroke) pts.push_back(toScreen(p[0], p[1]));
      const ImU32 c = theme::parseHex(v.penColor, IM_COL32(255, 80, 80, 255));
      if (pts.size() >= 2) dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), c, ImDrawFlags_RoundCornersAll, std::max(1.0f, v.penWidth * v.zoom));
    }
  }

  // ---- grilla
  if ((v.showGrid || player) && doc.grid.type != "none" && doc.grid.size > 2) {
    const ImU32 gc = withAlpha(theme::parseHex(doc.grid.color, IM_COL32(255, 255, 255, 255)), doc.grid.opacity);
    const float s = doc.grid.size;
    if (doc.grid.type == "square") {
      if (s * v.zoom >= 6.0f) {
        const ImVec2 a = toImage(cp), b = toImage(ImVec2(cp.x + cs.x, cp.y + cs.y));
        const float x0 = std::max(0.0f, a.x), x1 = std::min(W, b.x), y0 = std::max(0.0f, a.y), y1 = std::min(H, b.y);
        const float sx = std::floor((x0 - doc.grid.offsetX) / s) * s + doc.grid.offsetX;
        for (float x = sx; x <= x1; x += s) dl->AddLine(toScreen(x, y0), toScreen(x, y1), gc);
        const float sy = std::floor((y0 - doc.grid.offsetY) / s) * s + doc.grid.offsetY;
        for (float y = sy; y <= y1; y += s) dl->AddLine(toScreen(x0, y), toScreen(x1, y), gc);
      }
    } else if (doc.grid.type == "hex" && s * v.zoom >= 10.0f) {
      // hexágonos con punta hacia arriba; `size` = distancia entre centros de columnas adyacentes
      const float w = s, hgt = s * 1.1547f;  // 2/sqrt(3)
      const float rowH = hgt * 0.75f;
      const ImVec2 a = toImage(cp), b = toImage(ImVec2(cp.x + cs.x, cp.y + cs.y));
      const int r0 = std::max(0, static_cast<int>(std::floor((a.y - doc.grid.offsetY) / rowH)) - 1);
      const int r1 = static_cast<int>(std::ceil((std::min(H, b.y) - doc.grid.offsetY) / rowH)) + 1;
      const int c0 = std::max(0, static_cast<int>(std::floor((a.x - doc.grid.offsetX) / w)) - 1);
      const int c1 = static_cast<int>(std::ceil((std::min(W, b.x) - doc.grid.offsetX) / w)) + 1;
      if ((r1 - r0) * (c1 - c0) < 6000) {
        for (int r = r0; r <= r1; ++r)
          for (int c = c0; c <= c1; ++c) {
            const float cx = doc.grid.offsetX + static_cast<float>(c) * w + ((r & 1) ? w * 0.5f : 0.0f) + w * 0.5f;
            const float cy = doc.grid.offsetY + static_cast<float>(r) * rowH + hgt * 0.5f;
            ImVec2 pts[6];
            for (int k = 0; k < 6; ++k) {
              const float ang = 3.14159265f / 180.0f * (60.0f * static_cast<float>(k) - 30.0f);
              pts[k] = toScreen(cx + std::cos(ang) * hgt * 0.5f, cy + std::sin(ang) * hgt * 0.5f);
            }
            dl->AddPolyline(pts, 6, gc, ImDrawFlags_Closed, 1.0f);
          }
      }
    }
  }

  // ---- niebla
  if (doc.fog.enabled && (v.showFog || player)) {
    MapViewState& fv = v;
    ensureFog(fv, doc);
    if (fv.mask.width() > 0) {
      static std::vector<unsigned char> rgba;
      const float alpha = player ? 1.0f : v.fogAlpha;
      if (fv.fogDirty || fv.fogTexW != fv.mask.width() || fv.fogTexH != fv.mask.height() || fv.fogAlpha != alpha) {
        fv.mask.toRgba(rgba, alpha);
        if (fv.fogTex != 0 && (fv.fogTexW != fv.mask.width() || fv.fogTexH != fv.mask.height())) {
          ImageCache::destroy(fv.fogTex);
          fv.fogTex = 0;
        }
        fv.fogTex = ImageCache::uploadRgba(fv.fogTex, fv.mask.width(), fv.mask.height(), rgba.data(), true);
        fv.fogTexW = fv.mask.width();
        fv.fogTexH = fv.mask.height();
        fv.fogDirty = false;
        if (!player) fv.fogAlpha = alpha;
      }
      dl->AddImage(static_cast<ImTextureID>(fv.fogTex), toScreen(0, 0), toScreen(W, H));
    }
  }

  const bool fogOn = doc.fog.enabled;
  auto revealed = [&](float x, float y) { return !fogOn || v.mask.width() == 0 || v.mask.revealedAt(x, y); };

  // ---- pins
  if (v.showPins || player) {
    for (const auto& p : doc.pins) {
      if (player && (p.hidden || !revealed(p.x, p.y))) continue;
      const ImVec2 s = toScreen(p.x, p.y);
      if (s.x < cp.x - 50 || s.x > cp.x + cs.x + 50 || s.y < cp.y - 50 || s.y > cp.y + cs.y + 50) continue;
      if (p.icon == "label" && v.zoom < 0.55f &&
          std::any_of(p.label.begin(), p.label.end(), [](unsigned char ch) { return std::islower(ch) != 0; }))
        continue;  // con poco zoom solo se ven los nombres en MAYÚSCULAS (reinos y mares); los demás estorban
      const bool sel = !player && v.selKind == SelKind::Pin && v.selId == p.id;
      const float r = 9.0f;
      if (sel) dl->AddCircle(ImVec2(s.x, s.y - 8), r + 6, IM_COL32(255, 255, 255, 230), 0, 2.0f);
      drawPinIcon(dl, p.icon, ImVec2(s.x, s.y - 9), r, withAlpha(theme::parseHex(p.color, IM_COL32(224, 184, 74, 255)), p.hidden ? 0.5f : 1.0f));
      const bool minorLabel = v.zoom < 0.55f && p.icon != "label" && p.icon != "capital";  // con poco zoom, solo el icono
      if (!p.label.empty() && !minorLabel) {
        if (p.icon == "label") {  // solo texto, centrado sobre el punto
          const ImVec2 ts = ImGui::CalcTextSize(p.label.c_str());
          textOutlined(dl, ImVec2(s.x - ts.x * 0.5f, s.y - ts.y * 0.5f), IM_COL32(255, 255, 255, 255), p.label.c_str());
        } else {
          textOutlined(dl, ImVec2(s.x + r + 4, s.y - 16), IM_COL32(255, 255, 255, 255), p.label.c_str());
        }
      }
    }
  }

  // ---- tokens
  if (v.showTokens || player) {
    for (const auto& t : doc.tokens) {
      if (player && (t.hidden || !revealed(t.x, t.y))) continue;
      const ImVec2 s = toScreen(t.x, t.y);
      const float r = tokenRadius(t) * v.zoom;
      if (s.x < cp.x - r - 20 || s.x > cp.x + cs.x + r + 20 || s.y < cp.y - r - 20 || s.y > cp.y + cs.y + r + 20) continue;
      const bool sel = !player && v.selKind == SelKind::Token && v.selId == t.id;
      const ImU32 c = theme::parseHex(t.color, IM_COL32(74, 163, 224, 255));
      dl->AddCircleFilled(s, r, withAlpha(c, t.hidden ? 0.45f : 0.92f));
      dl->AddCircle(s, r, sel ? IM_COL32(255, 255, 255, 255) : IM_COL32(15, 15, 15, 255), 0, sel ? 3.0f : 2.0f);
      std::string label = t.label;
      if (const Entity* te = t.entity.empty() ? nullptr : project_->index().find(t.entity)) {
        if (label.empty()) label = te->name;
        // barra de PV
        if (te->fields.is_object() && te->fields.contains("hp") && te->fields.contains("hp_max") && te->fields["hp_max"].is_number() &&
            te->fields["hp_max"].get<int>() > 0) {
          const float frac = std::clamp(static_cast<float>(te->fields["hp"].get<int>()) / static_cast<float>(te->fields["hp_max"].get<int>()), 0.0f, 1.0f);
          const float bw = std::max(r * 1.6f, 16.0f), by = s.y + r + 3;
          dl->AddRectFilled(ImVec2(s.x - bw * 0.5f, by), ImVec2(s.x + bw * 0.5f, by + 5), IM_COL32(0, 0, 0, 200));
          dl->AddRectFilled(ImVec2(s.x - bw * 0.5f, by), ImVec2(s.x - bw * 0.5f + bw * frac, by + 5),
                            frac > 0.5f ? IM_COL32(80, 200, 100, 255) : frac > 0.25f ? IM_COL32(230, 190, 60, 255) : IM_COL32(230, 80, 70, 255));
        }
      }
      if (!label.empty()) {
        const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        textOutlined(dl, ImVec2(s.x - ts.x * 0.5f, s.y - ts.y * 0.5f), IM_COL32(255, 255, 255, 255), label.c_str());
      }
    }
  }

  // ---- medición y rectángulo de niebla en curso
  if (!player) {
    if (v.measuring || (v.tool == Tool::Measure && v.lastMeasurePx > 0)) {
      const ImVec2 a = toScreen(v.measA.x, v.measA.y), b = toScreen(v.measB.x, v.measB.y);
      dl->AddLine(a, b, IM_COL32(255, 230, 80, 255), 2.5f);
      dl->AddCircleFilled(a, 4, IM_COL32(255, 230, 80, 255));
      dl->AddCircleFilled(b, 4, IM_COL32(255, 230, 80, 255));
      const float px = std::hypot(v.measB.x - v.measA.x, v.measB.y - v.measA.y);
      std::string txt = std::to_string(static_cast<int>(px)) + " px";
      if (doc.grid.type == "square" && doc.grid.size > 0) {
        char buf[64];
        std::snprintf(buf, sizeof buf, TR("  %.1f casillas"), px / doc.grid.size);
        txt += buf;
        if (doc.scale.unitsPerCell > 0) {
          std::snprintf(buf, sizeof buf, "  %.1f %s", px / doc.grid.size * doc.scale.unitsPerCell, doc.scale.unit.c_str());
          txt += buf;
        }
      } else if (doc.scale.unitsPerPixel > 0) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "  %.2f %s", px * doc.scale.unitsPerPixel, doc.scale.unit.c_str());
        txt += buf;
      }
      textOutlined(dl, ImVec2((a.x + b.x) * 0.5f + 6, (a.y + b.y) * 0.5f - 18), IM_COL32(255, 240, 150, 255), txt.c_str());
    }
    if (v.rectDragging) {
      const ImVec2 a = toScreen(v.rectA.x, v.rectA.y);
      dl->AddRectFilled(a, mouse, IM_COL32(255, 255, 255, 40));
      dl->AddRect(a, mouse, IM_COL32(255, 255, 255, 200), 0, 0, 2.0f);
    }
    if (hovered && (v.tool == Tool::FogReveal || v.tool == Tool::FogHide)) {
      dl->AddCircle(mouse, v.brush * v.zoom, v.tool == Tool::FogReveal ? IM_COL32(120, 255, 140, 220) : IM_COL32(255, 120, 120, 220), 0, 2.0f);
    }
    if (hovered && v.tool == Tool::Pen) dl->AddCircle(mouse, std::max(2.0f, v.penWidth * v.zoom * 0.5f), theme::parseHex(v.penColor), 0, 1.5f);
    // tooltip del hexágono: qué terreno es, qué lugares hay y qué zonas lo alcanzan
    if ((hovered || v.testHoverCol >= 0) && doc.hex.enabled && v.hoverCol >= 0 && !v.dragging && !v.hexPainting && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !(v.tool == Tool::Select && (hitToken(mi) || hitPin(mouse)))) {
      const MapHex& hx = doc.hex;
      const HexStyle& hst = hx.st();
      const HexCell cell = hx.at(v.hoverCol, v.hoverRow);
      std::vector<const MapPin*> here;  // pins vinculados a una entidad que caen en este hexágono
      for (const auto& pn : doc.pins) {
        int pc = -1, pr = -1;
        if (!pn.target.empty() && hx.pixelToCell(pn.x, pn.y, pc, pr) && pc == v.hoverCol && pr == v.hoverRow) here.push_back(&pn);
      }
      ImGui::BeginTooltip();
      const std::string what = hst.describe(cell);
      ImGui::TextUnformatted(TR(what.c_str()));
      const int bi = hst.biomeIndex(cell.biome);
      ImGui::TextDisabled("%s · %s", hx.cellName(v.hoverCol, v.hoverRow).c_str(), bi >= 0 ? TR(hst.biomes[static_cast<std::size_t>(bi)].label) : "");
      for (const MapPin* pn : here)
        if (const Entity* te = project_->index().find(pn->target)) ImGui::Text("• %s (%s)", te->name.c_str(), typeLabel(te->type).c_str());
      if (here.empty() && hst.landmark(cell)) ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "%s", TR("Lugar singular sin entidad vinculada"));
      if (v.showZones)
        for (const MapZone& z : hx.zones) {
          const int lvl = hx.zoneLevel(z, v.hoverCol, v.hoverRow);
          if (lvl <= 0 || !v.zoneOn.count(z.id)) continue;
          ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::parseHex(z.color, IM_COL32(255, 255, 255, 255))), "%s: %s", z.name.c_str(),
                             lvl >= 3 ? TR("dominio directo") : lvl == 2 ? TR("influencia fuerte") : TR("presencia"));
        }
      ImGui::EndTooltip();
    }
    // tooltip de pins/tokens enlazados
    if (hovered && v.tool == Tool::Select && !v.dragging) {
      const MapToken* t = hitToken(mi);
      const MapPin* p = t ? nullptr : hitPin(mouse);
      const std::string tid = t ? t->entity : p ? p->target : std::string{};
      if (const Entity* te = tid.empty() ? nullptr : project_->index().find(tid)) {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(te->name.c_str());
        ImGui::TextDisabled(TR("%s — doble clic o Ctrl+clic para abrir"), typeLabel(te->type).c_str());
        if (!te->summary.empty()) ImGui::TextWrapped("%s", te->summary.c_str());
        ImGui::EndTooltip();
      } else if (t || p) {
        ImGui::SetTooltip("%s", t ? t->label.c_str() : p->label.c_str());
      }
    }
  }
  dl->PopClipRect();

  // menú contextual (clic derecho)
  if (!player && hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !ImGui::IsMouseDragging(ImGuiMouseButton_Right, 4.0f)) {
    const MapToken* t = hitToken(mi);
    const MapPin* p = t ? nullptr : hitPin(mouse);
    if (t) {
      v.selKind = SelKind::Token;
      v.selId = t->id;
    } else if (p) {
      v.selKind = SelKind::Pin;
      v.selId = p->id;
    } else if (const int ri = doc.hex.enabled && v.hoverCol >= 0 ? doc.hex.routeAt(v.hoverCol, v.hoverRow) : -1; ri >= 0) {
      v.selKind = SelKind::Route;
      v.selId = doc.hex.routes[static_cast<std::size_t>(ri)].id;
    }
    ImGui::OpenPopup("##mapctx");
  }
  if (!player && ImGui::BeginPopup("##mapctx")) {
    if (v.selKind != SelKind::None) {
      if (v.selKind != SelKind::Route && ImGui::MenuItem(TR("Ocultar/mostrar a los jugadores"))) {
        MapDoc after = doc;
        for (auto& t : after.tokens)
          if (v.selKind == SelKind::Token && t.id == v.selId) t.hidden = !t.hidden;
        for (auto& p : after.pins)
          if (v.selKind == SelKind::Pin && p.id == v.selId) p.hidden = !p.hidden;
        project_->editMap(mapId, after, "Visibilidad para jugadores");
        project_->sealMerge();
      }
      if (ImGui::MenuItem(TR("Eliminar"), "Supr")) {
        MapDoc after = doc;
        after.tokens.erase(std::remove_if(after.tokens.begin(), after.tokens.end(), [&](const MapToken& t) { return v.selKind == SelKind::Token && t.id == v.selId; }), after.tokens.end());
        after.pins.erase(std::remove_if(after.pins.begin(), after.pins.end(), [&](const MapPin& p) { return v.selKind == SelKind::Pin && p.id == v.selId; }), after.pins.end());
        after.hex.routes.erase(std::remove_if(after.hex.routes.begin(), after.hex.routes.end(), [&](const MapRoute& ro) { return v.selKind == SelKind::Route && ro.id == v.selId; }), after.hex.routes.end());
        project_->editMap(mapId, after, "Eliminar elemento del mapa");
        project_->sealMerge();
        v.selKind = SelKind::None;
      }
      ImGui::Separator();
    }
    if (ImGui::MenuItem(TR("Ajustar a la ventana"))) v.needFit = true;
    ImGui::EndPopup();
  }
}

// ------------------------------------------------------------------------------------------ inspector

void Workspace::drawMapInspector(const std::string& mapId, const MapDoc& doc) {
  MapViewState& v = mapView_;
  auto edit = [&](MapDoc after, const char* label, const char* key = "") {
    project_->editMap(mapId, std::move(after), label, key);
  };
  auto endField = [&] {
    if (ImGui::IsItemDeactivated()) project_->sealMerge();
  };

  ImGui::SeparatorText(TR("Selección"));
  if (v.selKind == SelKind::Pin) {
    const auto it = std::find_if(doc.pins.begin(), doc.pins.end(), [&](const MapPin& p) { return p.id == v.selId; });
    if (it != doc.pins.end()) {
      MapPin p = *it;
      bool changed = false;
      ImGui::SetNextItemWidth(-FLT_MIN);
      changed |= ImGui::InputText("##plabel", &p.label);
      endField();
      const auto& icons = kPinIcons;
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::BeginCombo("##picon", p.icon.c_str())) {
        for (const char* ic : icons)
          if (ImGui::Selectable(ic, p.icon == ic)) {
            p.icon = ic;
            changed = true;
          }
        ImGui::EndCombo();
      }
      ImVec4 c = ImGui::ColorConvertU32ToFloat4(theme::parseHex(p.color));
      if (ImGui::ColorEdit3(TR("Color##pin"), &c.x, ImGuiColorEditFlags_NoInputs)) {
        p.color = theme::toHex(ImGui::ColorConvertFloat4ToU32(c));
        changed = true;
      }
      changed |= ImGui::Checkbox(TR("Oculto para jugadores##pin"), &p.hidden);
      std::string target;
      if (const Entity* te = p.target.empty() ? nullptr : project_->index().find(p.target)) target = te->name;
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (entityPicker("##ptarget", target)) {
        const Resolution r = project_->index().resolve(target);
        p.target = r.kind == Resolution::Kind::Unique ? r.id : std::string{};
        changed = true;
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip(TR("Entidad enlazada (clic en el pin con Ctrl o doble clic)"));
      if (!p.target.empty() && ImGui::Button(TR("Ir a la entidad"))) open(p.target);
      if (changed) {
        MapDoc after = doc;
        for (auto& q : after.pins)
          if (q.id == p.id) q = p;
        edit(after, "Editar pin", ("pin:" + p.id).c_str());
      }
    }
  } else if (v.selKind == SelKind::Token) {
    const auto it = std::find_if(doc.tokens.begin(), doc.tokens.end(), [&](const MapToken& t) { return t.id == v.selId; });
    if (it != doc.tokens.end()) {
      MapToken t = *it;
      bool changed = false;
      ImGui::SetNextItemWidth(-FLT_MIN);
      changed |= ImGui::InputText("##tlabel", &t.label);
      endField();
      ImGui::SetNextItemWidth(-FLT_MIN);
      changed |= ImGui::SliderFloat("##tsize", &t.size, 0.5f, 6.0f, TR("Tamaño %.1f casillas"));
      endField();
      ImVec4 c = ImGui::ColorConvertU32ToFloat4(theme::parseHex(t.color));
      if (ImGui::ColorEdit3(TR("Color##tok"), &c.x, ImGuiColorEditFlags_NoInputs)) {
        t.color = theme::toHex(ImGui::ColorConvertFloat4ToU32(c));
        changed = true;
      }
      changed |= ImGui::Checkbox(TR("Oculto para jugadores##tok"), &t.hidden);
      std::string target;
      if (const Entity* te = t.entity.empty() ? nullptr : project_->index().find(t.entity)) target = te->name;
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (entityPicker("##tent", target)) {
        const Resolution r = project_->index().resolve(target);
        t.entity = r.kind == Resolution::Kind::Unique ? r.id : std::string{};
        changed = true;
      }
      if (!t.entity.empty() && ImGui::Button(TR("Ir a la entidad"))) open(t.entity);
      if (changed) {
        MapDoc after = doc;
        for (auto& q : after.tokens)
          if (q.id == t.id) q = t;
        edit(after, "Editar ficha", ("tok:" + t.id).c_str());
      }
    }
  } else if (v.selKind == SelKind::Route) {
    const auto it = std::find_if(doc.hex.routes.begin(), doc.hex.routes.end(), [&](const MapRoute& ro) { return ro.id == v.selId; });
    if (it != doc.hex.routes.end()) {
      MapRoute ro = *it;
      bool changed = false;
      ImGui::TextDisabled("%s · %d %s", ro.river() ? TR("Río") : TR("Camino"), static_cast<int>(ro.cells.size()), TR("casillas"));
      ImGui::SetNextItemWidth(-FLT_MIN);
      changed |= ImGui::InputTextWithHint("##rname", TR("Nombre"), &ro.name);
      endField();
      std::string target;
      if (const Entity* te = ro.entity.empty() ? nullptr : project_->index().find(ro.entity)) target = te->name;
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (entityPicker("##rent", target)) {
        const Resolution r = project_->index().resolve(target);
        ro.entity = r.kind == Resolution::Kind::Unique ? r.id : std::string{};
        changed = true;
      }
      if (!ro.entity.empty() && ImGui::Button(TR("Ir a la entidad"))) open(ro.entity);
      if (changed) {
        MapDoc after = doc;
        for (auto& q : after.hex.routes)
          if (q.id == ro.id) q = ro;
        edit(after, "Editar camino o río", ("route:" + ro.id).c_str());
      }
      if (ImGui::Button(TR("Eliminar"))) {
        MapDoc after = doc;
        after.hex.routes.erase(std::remove_if(after.hex.routes.begin(), after.hex.routes.end(), [&](const MapRoute& q) { return q.id == ro.id; }), after.hex.routes.end());
        edit(after, "Eliminar camino o río");
        project_->sealMerge();
        v.selKind = SelKind::None;
        v.selId.clear();
      }
    } else {
      v.selKind = SelKind::None;
      v.selId.clear();
    }
  } else {
    ImGui::TextDisabled(TR("Nada seleccionado."));
  }

  if (v.tool == Tool::Pin) {
    ImGui::SeparatorText(TR("Nuevo pin"));
    const auto& icons = kPinIcons;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##npicon", v.newPinIcon.c_str())) {
      for (const char* ic : icons)
        if (ImGui::Selectable(ic, v.newPinIcon == ic)) v.newPinIcon = ic;
      ImGui::EndCombo();
    }
  }
  if (v.tool == Tool::Pen) {
    ImGui::SeparatorText(TR("Lápiz"));
    ImVec4 c = ImGui::ColorConvertU32ToFloat4(theme::parseHex(v.penColor));
    if (ImGui::ColorEdit3(TR("Color##pen"), &c.x, ImGuiColorEditFlags_NoInputs)) v.penColor = theme::toHex(ImGui::ColorConvertFloat4ToU32(c));
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderFloat("##pw", &v.penWidth, 1, 20, TR("Grosor %.0f"));
  }
  if (v.tool == Tool::Measure) {
    ImGui::SeparatorText(TR("Regla"));
    ImGui::TextDisabled(TR("Última medición: %.0f px"), v.lastMeasurePx);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
    ImGui::InputFloat("##real", &v.calibrateValue);
    ImGui::SameLine();
    ImGui::Text("%s", doc.scale.unit.c_str());
    ImGui::BeginDisabled(v.lastMeasurePx <= 0 || v.calibrateValue <= 0);
    if (ImGui::Button(TR("Calibrar escala con esta medida"))) {
      MapDoc after = doc;
      after.scale.unitsPerPixel = v.calibrateValue / v.lastMeasurePx;
      edit(after, "Calibrar escala");
      project_->sealMerge();
    }
    ImGui::EndDisabled();
  }

  if (doc.dungeon.is_object()) {
    ImGui::SeparatorText(TR("Mazmorra generada"));
    const DungeonSpec ds = DungeonSpec::fromJson(doc.dungeon);
    ImGui::TextDisabled(TR("%d salas · tema %s · semilla %u"), static_cast<int>(ds.rooms.size()), TR(dungeonTheme(ds.theme).label), ds.seed);
    if (ImGui::Button(TR("Nueva semilla"), ImVec2(-FLT_MIN, 0))) regenerateDungeon(mapId, ds.seed + 1 + static_cast<std::uint32_t>(ImGui::GetFrameCount() % 997));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("Vuelve a generar el plano con otra distribución (las chinchetas y fichas del generador se reemplazan; lo demás se conserva)"));
    if (ImGui::Button(TR("Descartar ediciones"), ImVec2(-FLT_MIN, 0))) regenerateDungeon(mapId, ds.seed, true);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("Vuelve al plano tal como lo generó la descripción (se puede deshacer con Ctrl+Z)"));
    drawDungeonPalette(mapId, v);
  }

  if (doc.hex.enabled) {
    ImGui::SeparatorText(TR("Terreno hexagonal"));
    const HexStyle& hst = doc.hex.st();
    const bool atlas = hexAtlas_.ensure(hexTilesDir(project_->root(), doc.hex), hst);
    ImGui::TextDisabled("%s", TR(hst.label));
    if (!atlas && hexAtlas_.loading()) ImGui::TextDisabled("%s", TR("Cargando tiles…"));
    else if (!atlas) ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.4f, 1.0f), "%s", TR("No se encontraron los tiles; se usan colores planos."));
    else if (hexAtlas_.missing() > 0) ImGui::TextDisabled(TR("Faltan %d tiles en la carpeta."), hexAtlas_.missing());
    if (hst.biomeIndex(v.hexBiome) < 0) v.hexBiome = hst.biomes.front().code;
    if (hst.featureIndex(v.hexFeature) < 0) v.hexFeature = hst.features[std::min<std::size_t>(2, hst.features.size() - 1)].code;

    // pincel actual: el tile que se va a pintar, con su rotación
    {
      const float pv = ImGui::GetFontSize() * 4.0f;
      const ImVec2 p0 = ImGui::GetCursorScreenPos();
      ImGui::Dummy(ImVec2(pv, pv));
      ImDrawList* pdl = ImGui::GetWindowDrawList();
      const HexCell cur{v.hexBiome, v.hexFeature, v.hexRot};
      const ImVec2 mid(p0.x + pv * 0.5f, p0.y + pv * 0.5f);
      const auto bx = doc.hex.tileBox();
      const float k = pv * 0.9f / std::max(bx.first, bx.second);
      ImVec2 uv0, uv1;
      if (atlas && hexAtlas_.uv(cur, uv0, uv1)) {
        drawAtlasTile(pdl, static_cast<ImTextureID>(hexAtlas_.texture()), mid, ImVec2(bx.first * 0.5f * k, bx.second * 0.5f * k), v.hexRot, uv0, uv1);
      } else {
        pdl->AddCircleFilled(mid, pv * 0.4f, hexFill(hst, cur));
      }
      ImGui::SameLine();
      ImGui::BeginGroup();
      ImGui::Text("%s", TR("Rotación"));
      if (ImGui::Button("<##rotl")) v.hexRot = static_cast<char>('0' + (v.hexRot - '0' + 5) % 6);
      ImGui::SameLine();
      ImGui::Text("%d°", (v.hexRot - '0') * 60);
      ImGui::SameLine();
      if (ImGui::Button(">##rotr")) v.hexRot = static_cast<char>('0' + (v.hexRot - '0' + 1) % 6);
      ImGui::EndGroup();
    }

    // bioma (el color de fondo del tile)
    ImGui::Checkbox(TR("Bioma##hexuse"), &v.hexUseBiome);
    const float sw = ImGui::GetFontSize() * 1.9f;
    for (std::size_t i = 0; i < hst.biomes.size(); ++i) {
      const HexBiome& b = hst.biomes[i];
      ImGui::PushID(b.code);
      const unsigned rgb = b.rgb;
      const ImVec4 col(static_cast<float>((rgb >> 16) & 255) / 255.0f, static_cast<float>((rgb >> 8) & 255) / 255.0f, static_cast<float>(rgb & 255) / 255.0f, 1.0f);
      if (ImGui::ColorButton("##b", col, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoAlpha, ImVec2(sw, sw))) {
        v.hexBiome = b.code;
        v.hexUseBiome = true;
        if (v.tool != Tool::Terrain && v.tool != Tool::Fill) v.tool = Tool::Terrain;
      }
      if (v.hexBiome == b.code) ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 255, 255, 255), 0, 0, 2.5f);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR(b.label));
      ImGui::PopID();
      const int perRowB = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (sw + ImGui::GetStyle().ItemSpacing.x)));
      if (i + 1 < hst.biomes.size() && static_cast<int>(i + 1) % perRowB != 0) ImGui::SameLine();
    }

    // elemento (el dibujo del tile)
    ImGui::Checkbox(TR("Elemento##hexuse"), &v.hexUseFeature);
    const auto tbox = doc.hex.tileBox();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderFloat("##hicon", &v.hexIconScale, 0.6f, 3.0f, TR("Tamaño de íconos: ×%.1f"));
    const float tw = ImGui::GetFontSize() * 2.4f * v.hexIconScale, thh = tw * tbox.second / tbox.first;
    const float availW = ImGui::GetContentRegionAvail().x;
    const int perRow = std::max(1, static_cast<int>(availW / (tw + ImGui::GetStyle().ItemSpacing.x)));
    int idx = 0;
    for (const auto& f : hst.features) {
      const HexCell shown{v.hexBiome, f.code, '0'};
      ImVec2 uv0, uv1;
      if (atlas && !hexAtlas_.uv(shown, uv0, uv1)) continue;  // sin archivo en «features/»: no se ofrece (las celdas que ya lo usan conservan su código)
      ImGui::PushID(static_cast<unsigned char>(f.code));
      bool clicked;
      if (atlas && hexAtlas_.uv(shown, uv0, uv1))
        clicked = ImGui::ImageButton("##f", static_cast<ImTextureID>(hexAtlas_.texture()), ImVec2(tw, thh), uv0, uv1);
      else
        clicked = ImGui::Button(std::string(1, f.code).c_str(), ImVec2(tw, thh));
      if (clicked) {
        v.hexFeature = f.code;
        v.hexUseFeature = true;
        if (v.tool != Tool::Terrain && v.tool != Tool::Fill) v.tool = Tool::Terrain;
      }
      if (v.hexFeature == f.code) ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 255, 255, 255), 0, 0, 2.5f);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR(f.label));
      ImGui::PopID();
      if (++idx % perRow != 0) ImGui::SameLine();
    }
    if (idx % perRow != 0) ImGui::NewLine();

    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderInt("##hb", &v.hexBrush, 0, 4, TR("Pincel: radio %d"));
    ImGui::TextDisabled("%s", TR("B pincel · G rellenar · [ ] rota · Ctrl+clic toma el tile"));
    ImGui::Checkbox(TR("Líneas##hex"), &v.showHexLines);

    if (!doc.hex.zones.empty()) {
      ImGui::SeparatorText(TR("Zonas de influencia"));
      ImGui::Checkbox(TR("Mostrar zonas##zones"), &v.showZones);
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::SliderFloat("##zalpha", &v.zoneAlpha, 0.3f, 2.0f, TR("Opacidad %.1f"));
      for (const MapZone& z : doc.hex.zones) {
        ImGui::PushID(z.id.c_str());
        const ImVec4 zc = ImGui::ColorConvertU32ToFloat4(theme::parseHex(z.color, IM_COL32(255, 255, 255, 255)));
        ImGui::ColorButton("##zc", zc, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoPicker,
                           ImVec2(ImGui::GetFontSize(), ImGui::GetFontSize()));
        ImGui::SameLine();
        bool on = v.zoneOn.count(z.id) > 0;
        if (ImGui::Checkbox(z.name.c_str(), &on)) {
          if (on) {
            v.zoneOn.insert(z.id);
            v.showZones = true;
          } else {
            v.zoneOn.erase(z.id);
          }
        }
        ImGui::PopID();
      }
      if (ImGui::SmallButton(TR("Todas"))) {
        for (const MapZone& z : doc.hex.zones) v.zoneOn.insert(z.id);
        v.showZones = true;
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(TR("Ninguna"))) v.zoneOn.clear();
      ImGui::TextDisabled("%s", TR("Tono fuerte: dominio · medio: influencia · tenue: presencia"));

      // edición: cada hexágono es de un solo Soberano; pintarlo se lo quita al anterior
      if (v.tool != Tool::Zone) {
        if (ImGui::SmallButton(TR("Editar zonas (Z)"))) v.tool = Tool::Zone;
      } else {
        v.showZones = true;  // se ve lo que se pinta
        for (const MapZone& z : doc.hex.zones) v.zoneOn.insert(z.id);
        bool known = false;
        for (const MapZone& z : doc.hex.zones) known |= z.id == v.zonePaint;
        if (!known) v.zonePaint = doc.hex.zones.front().id;
        const MapZone* cur = nullptr;
        for (const MapZone& z : doc.hex.zones)
          if (z.id == v.zonePaint) cur = &z;
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##zpaint", cur ? cur->name.c_str() : "")) {
          for (const MapZone& z : doc.hex.zones)
            if (ImGui::Selectable(z.name.c_str(), z.id == v.zonePaint)) v.zonePaint = z.id;
          ImGui::EndCombo();
        }
        static const char* lvNames[] = {"Presencia", "Influencia fuerte", "Dominio directo"};
        for (int i = 1; i <= 3; ++i) {
          if (i > 1) ImGui::SameLine();
          if (ImGui::RadioButton(TR(lvNames[i - 1]), v.zonePaintLevel == i)) v.zonePaintLevel = i;
        }
        ImGui::Checkbox(TR("Rellenar región##zfill"), &v.zoneFillMode);
        if (!v.zoneFillMode) {
          ImGui::SetNextItemWidth(-FLT_MIN);
          ImGui::SliderInt("##zhb", &v.hexBrush, 0, 4, TR("Pincel: radio %d"));
        }
        ImGui::TextDisabled("%s", TR("Z zonas · Ctrl+clic toma la zona y el nivel de la celda"));
      }
    }

    int hcols = doc.hex.cols, hrows = doc.hex.rows;
    float hsize = doc.hex.size;
    bool hch = false;
    ImGui::SetNextItemWidth(-FLT_MIN);
    hch |= ImGui::DragInt("##hcols", &hcols, 0.3f, 1, 500, TR("%d columnas"));
    endField();
    ImGui::SetNextItemWidth(-FLT_MIN);
    hch |= ImGui::DragInt("##hrows", &hrows, 0.3f, 1, 500, TR("%d filas"));
    endField();
    ImGui::SetNextItemWidth(-FLT_MIN);
    hch |= ImGui::DragFloat("##hsize", &hsize, 0.5f, 6.0f, 200.0f, TR("%.0f px por hexágono"));
    endField();
    MapDoc hd = doc;
    if (hch) {
      hd.hex.resize(hcols, hrows);
      hd.hex.size = std::clamp(hsize, 6.0f, 200.0f);
      hd.syncHexExtent();
      hd.scale.unitsPerPixel = hd.scale.unitsPerCell / (MapHex::kSqrt3 * hd.hex.size);
    }
    float upc = doc.scale.unitsPerCell;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
    const bool upcCh = ImGui::InputFloat("##hupc", &upc);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
    std::string unit = doc.scale.unit;
    const bool unitCh = ImGui::InputText("##hunit", &unit);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", TR("por hexágono"));
    endField();
    if (upcCh || unitCh) {
      hd.scale.unitsPerCell = std::max(0.0f, upc);
      hd.scale.unit = unit;
      hd.scale.unitsPerPixel = hd.scale.unitsPerCell / (MapHex::kSqrt3 * hd.hex.size);
      hch = true;
    }
    std::string tilesPath = doc.hex.tiles;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##htiles", &tilesPath)) {
      hd.hex.tiles = tilesPath;
      hch = true;
    }
    endField();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("Carpeta de tiles, relativa a la carpeta del proyecto"));
    if (hch) edit(hd, "Editar mapa hexagonal", "hexcfg");

    if (ImGui::TreeNode(TR("Resumen##hex"))) {
      for (const auto& cnt : doc.hex.featureCounts()) {
        const int fi = hst.featureIndex(cnt.first);
        if (fi >= 0) ImGui::Text("%s: %d", TR(hst.features[static_cast<std::size_t>(fi)].label), cnt.second);
      }
      ImGui::TreePop();
    }
    if (ImGui::Button(TR("Exportar con tiles"))) exportHexImage(mapId, 2);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("PNG grande con los dibujos de los tiles, en assets/"));
    if (ImGui::Button(TR("Exportar guía PNG"))) exportHexImage(mapId, 0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("Colores planos por elemento en assets/ (sirve de guía de composición)"));
    ImGui::SameLine();
    if (ImGui::Button(TR("Con líneas"))) exportHexImage(mapId, 1);
  }

  ImGui::SeparatorText(TR("Capas"));
  ImGui::Checkbox(TR("Grilla"), &v.showGrid);
  ImGui::SameLine();
  ImGui::Checkbox(TR("Trazos"), &v.showStrokes);
  ImGui::Checkbox(TR("Pins"), &v.showPins);
  ImGui::SameLine();
  ImGui::Checkbox(TR("Fichas"), &v.showTokens);
  ImGui::SameLine();
  ImGui::Checkbox(TR("Niebla"), &v.showFog);

  if (!doc.hex.enabled) ImGui::SeparatorText(TR("Grilla y escala"));
  if (!doc.hex.enabled) {
    MapDoc g = doc;
    bool ch = false;
    static const char* types[] = {"none", "square", "hex"};
    const char* names[] = {TR("Sin grilla"), TR("Cuadrada"), TR("Hexagonal")};
    int ti = g.grid.type == "square" ? 1 : g.grid.type == "hex" ? 2 : 0;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##gt", &ti, names, 3)) {
      g.grid.type = types[ti];
      ch = true;
    }
    if (g.grid.type != "none") {
      ImGui::SetNextItemWidth(-FLT_MIN);
      ch |= ImGui::DragFloat("##gs", &g.grid.size, 0.5f, 4, 2000, TR("%.1f px por casilla"));
      endField();
      ImGui::SetNextItemWidth(-FLT_MIN);
      ch |= ImGui::DragFloat2("##go", &g.grid.offsetX, 0.5f, -1000, 1000, TR("desfase %.0f"));
      endField();
      ImGui::SetNextItemWidth(-FLT_MIN);
      ch |= ImGui::SliderFloat("##ga", &g.grid.opacity, 0.05f, 1.0f, TR("opacidad %.2f"));
      endField();
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
      ch |= ImGui::InputFloat("##gu", &g.scale.unitsPerCell);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
      ch |= ImGui::InputText("##unit", &g.scale.unit);
      ImGui::SameLine();
      ImGui::TextDisabled(TR("por casilla"));
      endField();
    } else {
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
      ch |= ImGui::InputFloat("##upp", &g.scale.unitsPerPixel, 0, 0, "%.4f");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
      ch |= ImGui::InputText("##unit2", &g.scale.unit);
      ImGui::SameLine();
      ImGui::TextDisabled(TR("por px"));
      endField();
    }
    if (ch) edit(g, "Editar grilla/escala", "grid");
  }

  ImGui::SeparatorText(TR("Niebla de guerra"));
  {
    bool en = doc.fog.enabled;
    if (ImGui::Checkbox(TR("Activar niebla"), &en)) {
      MapDoc after = doc;
      after.fog.enabled = en;
      edit(after, en ? "Activar niebla" : "Desactivar niebla");
      project_->sealMerge();
    }
    if (doc.fog.enabled) {
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::SliderFloat("##brush", &v.brush, 20, 600, TR("Pincel %.0f px"));
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::SliderFloat("##fa", &v.fogAlpha, 0.1f, 1.0f, TR("Opacidad (DM) %.2f"));
      if (ImGui::Button(TR("Ocultar todo"))) {
        MapDoc after = doc;
        FogOp op;
        op.shape = FogOp::Shape::All;
        op.reveal = false;
        after.fog.ops.push_back(op);
        edit(after, "Ocultar todo");
        project_->sealMerge();
      }
      ImGui::SameLine();
      if (ImGui::Button(TR("Revelar todo"))) {
        MapDoc after = doc;
        FogOp op;
        op.shape = FogOp::Shape::All;
        op.reveal = true;
        after.fog.ops.push_back(op);
        edit(after, "Revelar todo");
        project_->sealMerge();
      }
      ImGui::TextDisabled(TR("%zu operaciones"), doc.fog.ops.size());
    }
  }

  ImGui::SeparatorText(TR("Acciones"));
  if (ImGui::Button(TR("Agregar party al mapa"))) addPartyTokens(mapId);
  if (ImGui::Button(TR("Enviar a vista de jugadores"))) {
    showPlayer_ = true;
    playerMode_ = 0;
    playerView_.needFit = true;
  }
  ImGui::TextDisabled(TR("Pins: %zu  Fichas: %zu  Trazos: %zu"), doc.pins.size(), doc.tokens.size(), doc.strokes.size());
  ImGui::TextDisabled(TR("Imagen: %dx%d"), doc.imageW, doc.imageH);
  if (doc.hex.enabled && doc.image.empty()) {
    // sin imagen de fondo
  } else if (const Texture& t = images_.get(doc.image, 0); t.ready() && (t.w != t.srcW || t.h != t.srcH))
    ImGui::TextDisabled(TR("Se muestra reducida a %dx%d"), t.w, t.h);
}

// ------------------------------------------------------------------------------------------ vista de jugadores

void Workspace::pushToPlayers(bool fullscreen) {
  showPlayer_ = true;
  playerFullscreenRequest_ = fullscreen;
}

void Workspace::drawPlayerView() {
  const ImGuiViewport* mainVp = ImGui::GetMainViewport();
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
  if (playerFullscreenRequest_) {
    // Lleva la ventana al monitor secundario (o al mismo si hay uno solo) sin decoraciones
    ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    const ImGuiPlatformMonitor* target = nullptr;
    for (const auto& m : pio.Monitors) {
      const bool overlapsMain = mainVp->Pos.x >= m.MainPos.x && mainVp->Pos.x < m.MainPos.x + m.MainSize.x &&
                                mainVp->Pos.y >= m.MainPos.y && mainVp->Pos.y < m.MainPos.y + m.MainSize.y;
      if (!overlapsMain) target = &m;
    }
    if (!target && !pio.Monitors.empty()) target = &pio.Monitors[0];
    if (target) {
      ImGui::SetNextWindowPos(target->MainPos);
      ImGui::SetNextWindowSize(target->MainSize);
      flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse;
    }
    playerFullscreenRequest_ = false;
  } else {
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 40, ImGui::GetFontSize() * 26), ImGuiCond_FirstUseEver);
  }
  ImGui::SetNextWindowBgAlpha(1.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 255));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  if (ImGui::Begin(i18n::winTitle("Vista de jugadores"), &showPlayer_, flags)) {
    if (playerMode_ == 0 && !activeMap_.empty() && project_->mapDoc(activeMap_)) {
      const MapDoc* doc = project_->mapDoc(activeMap_);
      MapViewState& pv = playerView_;
      pv.canvasSize = ImGui::GetContentRegionAvail();
      if (playerSync_ && doc->imageW > 0 && mapView_.canvasSize.x > 1 && pv.canvasSize.x > 1) {
        // mostrar la misma región que ve el DM
        const float cx = (mapView_.canvasSize.x * 0.5f - mapView_.panX) / mapView_.zoom;
        const float cy = (mapView_.canvasSize.y * 0.5f - mapView_.panY) / mapView_.zoom;
        const float rw = mapView_.canvasSize.x / mapView_.zoom, rh = mapView_.canvasSize.y / mapView_.zoom;
        pv.zoom = std::min(pv.canvasSize.x / rw, pv.canvasSize.y / rh);
        pv.panX = pv.canvasSize.x * 0.5f - cx * pv.zoom;
        pv.panY = pv.canvasSize.y * 0.5f - cy * pv.zoom;
        pv.needFit = false;
      } else if (pv.needFit) {
        fitMap(pv, *doc);
      }
      drawMapCanvas(activeMap_, pv, true);
    } else if (playerMode_ == 1 && !playerImage_.empty()) {
      const Texture& t = images_.get(playerImage_, 0);
      const ImVec2 avail = ImGui::GetContentRegionAvail();
      if (t.ready()) {
        const float s = std::min(avail.x / static_cast<float>(t.w), avail.y / static_cast<float>(t.h));
        const ImVec2 sz(static_cast<float>(t.w) * s, static_cast<float>(t.h) * s);
        ImGui::SetCursorPos(ImVec2((avail.x - sz.x) * 0.5f, (avail.y - sz.y) * 0.5f));
        ImGui::Image(static_cast<ImTextureID>(t.id), sz);
      }
    }
    // controles discretos del DM (sobre la ventana, solo con el ratón encima)
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows)) {
      ImGui::SetCursorPos(ImVec2(8, 8));
      ImGui::BeginGroup();
      ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 160));
      if (ImGui::SmallButton(playerMode_ == 0 ? TR("Pausar") : TR("Mapa"))) playerMode_ = playerMode_ == 0 ? 2 : 0;
      ImGui::SameLine();
      ImGui::Checkbox(TR("Seguir al DM"), &playerSync_);
      ImGui::SameLine();
      if (ImGui::SmallButton(TR("Pantalla completa"))) playerFullscreenRequest_ = true;
      if (const Entity* se = selectedEntity(); se && !se->portrait.empty() && se->type != "map") {
        ImGui::SameLine();
        if (ImGui::SmallButton((TR("Mostrar «") + se->name + "»").c_str())) {
          playerImage_ = se->portrait;
          playerMode_ = 1;
        }
      }
      ImGui::PopStyleColor();
      ImGui::EndGroup();
    }
  }
  ImGui::End();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
}

}  // namespace dw
