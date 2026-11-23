#pragma once
#include <string>
#include <vector>

#include "imgui.h"

namespace dw::theme {

const std::vector<std::string>& names();
// Aplica colores y formas. No toca los tamaños escalados por DPI.
void apply(const std::string& name);

// Colores semánticos del tema actual (enlaces, roturas, acentos...)
struct Palette {
  ImVec4 link, linkBroken, linkAmbiguous, accent, muted, ok, warn, danger;
};
const Palette& palette();

// Color de un tipo de entidad (grafo, chips)
ImU32 typeColor(const std::string& type);
// "#rrggbb" <-> ImU32
ImU32 parseHex(const std::string& hex, ImU32 fallback = IM_COL32(255, 255, 255, 255));
std::string toHex(ImU32 color);

}  // namespace dw::theme
