#pragma once
#include "imgui.h"

namespace dw::fonts {
// Fuente monoespaciada (código). La carga App::loadFonts().
extern ImFont* mono;
// Familias reales para negrita y cursiva (Roboto); pueden ser nullptr (entonces se imita)
extern ImFont* bold;
extern ImFont* italic;
extern ImFont* boldItalic;
// Escala que iguala el tamaño aparente de bold/italic con el cuerpo (mide un mismo texto en ambas familias)
float faceScale();
}  // namespace dw::fonts
