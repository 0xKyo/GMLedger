// Editor visual de notas (etapa 1): el documento se ve formateado y el bloque donde estás se edita en el lugar.
// El archivo sigue siendo Markdown; el modelo de bloques (doc/Document) garantiza que abrir y no tocar no cambia nada.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "imgui.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include "doc/Inline.h"
#include "i18n/I18n.h"
#include "ui/Fonts.h"
#include "ui/RichEdit.h"
#include "ui/Theme.h"
#include "ui/Workspace.h"
#include "util/Log.h"
#include "util/Text.h"

namespace dw {

using doc::Block;
using doc::BlockType;
using doc::Caret;
using doc::DocPos;
using doc::Document;

namespace {

constexpr std::size_t kEnd = std::numeric_limits<std::size_t>::max();

// Acción pedida durante el dibujado; se aplica después del bucle para no invalidar índices a mitad de frame.
struct Op {
  enum class Kind {
    None, Activate, Split, Merge, MergeNext, Paste, Convert, Indent, Insert, Duplicate, Remove, Move, Finalize, Inline, WikiLink,
    // documento único: selección y edición que cruzan bloques
    Select,       // pa = extremo fijo, pf = extremo móvil
    ExtendSel,    // a = dirección (-1/+1), b = 0 carácter · 1 línea (↑/↓) · 2 inicio/fin de línea · 3 palabra, x = columna de pantalla
    SelectAll,
    RangeDelete,  // borra la selección (Supr, Retroceso, Ctrl+X)
    RangeType,    // escribe `pendingText` reemplazando la selección
    RangeEnter,   // Enter con selección
    RangePaste,   // pega (portapapeles interno o del sistema) reemplazando la selección
    RangeToggle,  // negrita/cursiva/código en toda la selección (marker)
    RangeConvert, // convierte en título/lista/cita todos los bloques de texto del rango
    RangeIndent,  // Tab / Mayús+Tab: sangría (level = ±1) de todos los ítems de lista del rango
    DragMove      // suelta la selección en pa (mueve; con `ordered` copia)
  };
  Kind kind = Kind::None;
  int a = -1, b = -1;
  std::size_t pos = 0;
  BlockType type = BlockType::Paragraph;
  int level = 1;
  bool ordered = false;
  const char* marker = "";
  bool keyNav = false;
  doc::DocPos pa{}, pf{};
  float x = 0;
};

ImU32 col(const ImVec4& v) { return ImGui::ColorConvertFloat4ToU32(v); }

// Opciones del menú "/" (se filtran por etiqueta y palabras clave, sin acentos)
struct SlashItem {
  const char* label;
  const char* keys;
  BlockType type;
  int level;
  bool ordered;
};
const SlashItem kSlashItems[] = {
    {"Párrafo", "texto normal", BlockType::Paragraph, 1, false},
    {"Título 1", "titulo encabezado h1", BlockType::Heading, 1, false},
    {"Título 2", "titulo encabezado h2", BlockType::Heading, 2, false},
    {"Título 3", "titulo encabezado h3", BlockType::Heading, 3, false},
    {"Lista", "viñetas vinetas puntos bullet", BlockType::ListItem, 1, false},
    {"Numerada", "lista ordenada numeros", BlockType::ListItem, 1, true},
    {"Cita", "quote", BlockType::Quote, 1, false},
    {"Código", "codigo code", BlockType::Code, 1, false},
    {"Línea", "linea separador divisor", BlockType::Rule, 1, false},
    {"Tabla", "grilla filas columnas", BlockType::Table, 1, false},
    {"Imagen", "foto picture", BlockType::Image, 1, false},
};

}  // namespace

// ------------------------------------------------------------------------------------------ callback del bloque activo

int Workspace::richCallback(ImGuiInputTextCallbackData* data) {
  auto* ws = static_cast<Workspace*>(data->UserData);
  NotesState& n = ws->notes_;

  if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {  // Tab
    if (n.acActive) {
      const auto sugg = ws->project_->index().suggestIds(n.acQuery, 1);
      if (!sugg.empty()) {
        if (const Entity* se = ws->project_->index().find(sugg.front())) {
          data->DeleteChars(n.acStart, data->CursorPos - n.acStart);
          data->InsertChars(n.acStart, (se->name + "]]").c_str());
          n.acActive = false;
        }
      }
    } else {
      n.tabAction = ImGui::GetIO().KeyShift ? -1 : 1;
    }
    return 0;
  }

  if (n.pendingCursor >= 0) {
    const int c = std::min(n.pendingCursor, data->BufTextLen);
    data->CursorPos = c;
    if (n.pendingSelA >= 0) {
      data->SelectionStart = std::min(n.pendingSelA, data->BufTextLen);
      data->SelectionEnd = std::min(n.pendingSelB, data->BufTextLen);
      data->CursorPos = data->SelectionEnd;
    } else {
      data->SelectionStart = data->SelectionEnd = c;
    }
    n.pendingCursor = -1;
    n.pendingSelA = n.pendingSelB = -1;
  }
  n.lastCursor = data->CursorPos;
  n.lastSelA = data->SelectionStart;
  n.lastSelB = data->SelectionEnd;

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

// ------------------------------------------------------------------------------------------ insertar imagen (desde el diálogo)

void Workspace::richInsertImage(const std::string& relPath) {
  const Entity* e = selectedEntity();
  if (!e) return;
  Entity d = *e;
  Document document = Document::parse(d.body);
  int at = static_cast<int>(document.blocks.size()) - 1;
  if (notes_.docValid && notes_.docFor == e->id && notes_.active >= 0 && notes_.active < static_cast<int>(document.blocks.size())) at = notes_.active;
  const Caret c = document.insertAfter(at, BlockType::Paragraph);
  document.blocks[static_cast<std::size_t>(c.block)].raw = "![](" + relPath + ")";
  document.retype(c.block);
  d.body = document.serialize();
  project_->editEntity(d);
  project_->sealMerge();
}

// ------------------------------------------------------------------------------------------ editor

void Workspace::drawRichEditor(const Entity& e, Entity& d) {
  NotesState& n = notes_;
  ImGuiIO& io = ImGui::GetIO();
  const ImGuiStyle& style = ImGui::GetStyle();
  const std::string id = e.id;

  // ---- sincronizar con el cuerpo de la entidad (cambia por undo/redo o ediciones externas)
  if (!n.docValid || n.docFor != id || n.docSource != e.body) {
    const bool sameEntity = n.docValid && n.docFor == id;
    n.doc = Document::parse(e.body);
    n.docSource = e.body;
    n.docFor = id;
    n.docValid = true;
    ++n.version;
    n.acActive = false;
    n.rng.on = false;
    n.dragOn = false;
    if (!sameEntity) n.inls.clear();
    if (!sameEntity || n.active >= static_cast<int>(n.doc.blocks.size())) {
      n.active = -1;
    } else if (n.active >= 0) {
      n.focus = true;
      n.pendingCursor = 1 << 30;  // al final del bloque (bloques de texto plano)
      n.ed.valid = false;         // el editor WYSIWYG se reconstruye desde el texto
      n.ed.wantCaret = kEnd;
      n.ed.activeSeen = false;
    }
  }

  const bool ro = n.readOnly;  // Lectura: sin edición ni barra de herramientas; solo selección, copia y enlaces
  if (ro) {
    n.active = -1;
    n.ed.valid = false;
  }
  Op op;
  const int blockCount = [&] { return static_cast<int>(n.doc.blocks.size()); }();
  const bool hasActive = n.active >= 0 && n.active < blockCount;
  const bool rangeOn = n.rng.on && blockCount > 0;
  const bool hasSel = hasActive || rangeOn;
  const DocPos rngLo = std::min(n.rng.anchor, n.rng.focus), rngHi = std::max(n.rng.anchor, n.rng.focus);

  // ---- barra de herramientas
  const float startX = ImGui::GetCursorPosX();
  auto tb = [&](const char* labelEs, const char* tipEs, bool enabled = true, bool on = false) -> bool {
    const char* label = TR(labelEs);
    const char* tip = TR(tipEs);
    const float w = ImGui::CalcTextSize(label).x + style.FramePadding.x * 2;
    if (ImGui::GetCursorPosX() > startX && ImGui::GetContentRegionAvail().x < w + style.ItemSpacing.x) ImGui::NewLine();
    ImGui::BeginDisabled(!enabled);
    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const bool pressed = ImGui::SmallButton(label);
    if (on) ImGui::PopStyleColor();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tip);
    ImGui::SameLine();
    return pressed;
  };
  const int abIdx = hasActive ? n.active : rangeOn ? std::clamp(rngLo.block, 0, blockCount - 1) : -1;
  const Block* ab = abIdx >= 0 ? &n.doc.blocks[static_cast<std::size_t>(abIdx)] : nullptr;
  auto isType = [&](BlockType t, int level = -1) { return ab && ab->type == t && (level < 0 || ab->level == level); };
  auto blockButton = [&](const char* label, const char* tip, BlockType t, int level, bool ordered, bool on) {
    if (tb(label, tip, true, on)) {
      const bool convertible = t == BlockType::Paragraph || t == BlockType::Heading || t == BlockType::ListItem || t == BlockType::Quote || t == BlockType::Code;
      if (rangeOn && convertible) {
        op = {Op::Kind::RangeConvert, rngLo.block, rngHi.block, 0, on ? BlockType::Paragraph : t, level, ordered, "", false};
        return;
      }
      op.kind = hasActive && convertible ? Op::Kind::Convert : Op::Kind::Insert;
      op.a = hasActive ? n.active : blockCount - 1;
      op.type = on ? BlockType::Paragraph : t;  // pulsar de nuevo el formato activo lo quita
      op.level = level;
      op.ordered = ordered;
    }
  };
  if (!ro) {
  if (tb("B", "Negrita (Ctrl+B)", hasSel)) op = {Op::Kind::Inline, -1, -1, 0, BlockType::Paragraph, 1, false, "**", false};
  if (tb("I", "Cursiva (Ctrl+I)", hasSel)) op = {Op::Kind::Inline, -1, -1, 0, BlockType::Paragraph, 1, false, "*", false};
  if (tb("<>", "Código en línea", hasSel)) op = {Op::Kind::Inline, -1, -1, 0, BlockType::Paragraph, 1, false, "`", false};
  if (tb("[[ ]]", "Enlazar a una entidad (también: escribí [[)", hasActive)) op.kind = Op::Kind::WikiLink;
  ImGui::TextDisabled("|");
  ImGui::SameLine();
  blockButton("T1", "Título 1", BlockType::Heading, 1, false, isType(BlockType::Heading, 1));
  blockButton("T2", "Título 2", BlockType::Heading, 2, false, isType(BlockType::Heading, 2));
  blockButton("T3", "Título 3", BlockType::Heading, 3, false, isType(BlockType::Heading, 3));
  blockButton("Párrafo", "Párrafo normal", BlockType::Paragraph, 1, false, false);
  blockButton("Lista", "Lista con viñetas", BlockType::ListItem, 1, false, isType(BlockType::ListItem) && ab && !ab->ordered);
  blockButton("1.", "Lista numerada", BlockType::ListItem, 1, true, isType(BlockType::ListItem) && ab && ab->ordered);
  blockButton("Cita", "Cita", BlockType::Quote, 1, false, isType(BlockType::Quote));
  blockButton("Código", "Bloque de código", BlockType::Code, 1, false, isType(BlockType::Code));
  if (tb("Línea", "Línea separadora")) op = {Op::Kind::Insert, hasActive ? n.active : blockCount - 1, -1, 0, BlockType::Rule, 1, false, "", false};
  if (tb("Tabla", "Insertar tabla")) op = {Op::Kind::Insert, hasActive ? n.active : blockCount - 1, -1, 0, BlockType::Table, 1, false, "", false};
  if (tb("Imagen", "Insertar imagen…")) requestImage(DialogPurpose::InsertImage);
  ImGui::NewLine();
  ImGui::Separator();
  }

  // comandos de prueba (--script: `ui rich.…`): equivalen a pulsar la barra o hacer clic en un bloque
  if (!testCmds_.empty() && testCmds_.front().rfind("rich.", 0) == 0 && op.kind == Op::Kind::None) {
    const std::string cmd = testCmds_.front();
    testCmds_.pop_front();
    const int cur = hasActive ? n.active : std::max(0, blockCount - 1);
    if (cmd.rfind("rich.activate ", 0) == 0) {
      op = {Op::Kind::Activate, std::atoi(cmd.c_str() + 14), -1, cmd.find("start") != std::string::npos ? std::size_t{0} : kEnd,
            BlockType::Paragraph, 1, false, "", false};
    } else if (cmd.rfind("rich.select ", 0) == 0) {  // rich.select <bloque1> <car1> <bloque2> <car2>
      int b1 = 0, c1 = 0, b2 = 0, c2 = 0;
      std::sscanf(cmd.c_str() + 12, "%d %d %d %d", &b1, &c1, &b2, &c2);
      op = {Op::Kind::Select, -1, -1, 0, BlockType::Paragraph, 1, false, "", false};
      op.pa = {b1, static_cast<std::size_t>(c1)};
      op.pf = {b2, static_cast<std::size_t>(c2)};
    } else if (cmd == "rich.selectall") {
      op.kind = Op::Kind::SelectAll;
    } else if (cmd.rfind("rich.format ", 0) == 0) {
      const std::string f = cmd.substr(12);
      auto convert = [&](BlockType t, int level = 1, bool ordered = false) {
        if (rangeOn) op = {Op::Kind::RangeConvert, rngLo.block, rngHi.block, 0, t, level, ordered, "", false};
        else op = {hasActive ? Op::Kind::Convert : Op::Kind::Insert, cur, -1, 0, t, level, ordered, "", false};
      };
      if (f == "bold") op = {Op::Kind::Inline, -1, -1, 0, BlockType::Paragraph, 1, false, "**", false};
      else if (f == "italic") op = {Op::Kind::Inline, -1, -1, 0, BlockType::Paragraph, 1, false, "*", false};
      else if (f == "code") op = {Op::Kind::Inline, -1, -1, 0, BlockType::Paragraph, 1, false, "`", false};
      else if (f == "link") op.kind = Op::Kind::WikiLink;
      else if (f == "h1") convert(BlockType::Heading, 1);
      else if (f == "h2") convert(BlockType::Heading, 2);
      else if (f == "h3") convert(BlockType::Heading, 3);
      else if (f == "para") convert(BlockType::Paragraph);
      else if (f == "list") convert(BlockType::ListItem);
      else if (f == "olist") convert(BlockType::ListItem, 1, true);
      else if (f == "quote") convert(BlockType::Quote);
      else if (f == "code-block") convert(BlockType::Code);
      else if (f == "rule") op = {Op::Kind::Insert, cur, -1, 0, BlockType::Rule, 1, false, "", false};
      else if (f == "table") op = {Op::Kind::Insert, cur, -1, 0, BlockType::Table, 1, false, "", false};
    }
  }

  // ---- bloques
  ImGui::BeginChild("##rich", ImVec2(0, 0), ImGuiChildFlags_None);
  const float fs = ImGui::GetFontSize();
  const float gutter = ro ? 0.0f : fs * 1.5f;
  const float fullW = ImGui::GetContentRegionAvail().x;
  ui::MarkdownCtx ctx = markdownCtx();
  ctx.linkClicked = &n.linkClicked;
  n.linkClicked = false;
  n.rects.resize(static_cast<std::size_t>(blockCount));
  n.geoms.assign(static_cast<std::size_t>(blockCount), ui::RichGeom{});
  bool anyHandleHover = false;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  bool textChanged = false;
  bool wantUndo = false, wantRedo = false;
  bool enterHandled = false;

  for (int i = 0; i < blockCount; ++i) {
    Block& b = n.doc.blocks[static_cast<std::size_t>(i)];
    const bool isActive = i == n.active;
    ImGui::PushID(static_cast<int>(b.uid));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const auto& pr = n.rects[static_cast<std::size_t>(i)];
    const bool rowHoverPrev = ImGui::IsMouseHoveringRect(ImVec2(pr[0], pr[1]), ImVec2(pr[2], pr[3]), false) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

    // asa de bloque (clic = menú, arrastrar = reordenar)
    bool handleHover = false;
    if (!ro) {
    ImGui::InvisibleButton("##h", ImVec2(gutter - 4, ImGui::GetTextLineHeight() + 2));
    handleHover = ImGui::IsItemHovered();
    anyHandleHover = anyHandleHover || handleHover;
    if (ImGui::BeginPopupContextItem("##blkmenu", ImGuiPopupFlags_MouseButtonLeft)) {
      if (ImGui::BeginMenu(TR("Convertir en"))) {
        auto conv = [&](const char* label, BlockType t, int level = 1, bool ordered = false) {
          if (ImGui::MenuItem(TR(label))) op = {Op::Kind::Convert, i, -1, 0, t, level, ordered, "", false};
        };
        conv("Párrafo", BlockType::Paragraph);
        conv("Título 1", BlockType::Heading, 1);
        conv("Título 2", BlockType::Heading, 2);
        conv("Título 3", BlockType::Heading, 3);
        conv("Lista con viñetas", BlockType::ListItem);
        conv("Lista numerada", BlockType::ListItem, 1, true);
        conv("Cita", BlockType::Quote);
        conv("Bloque de código", BlockType::Code);
        ImGui::EndMenu();
      }
      if (ImGui::MenuItem(TR("Insertar párrafo debajo"))) op = {Op::Kind::Insert, i, -1, 0, BlockType::Paragraph, 1, false, "", false};
      if (ImGui::MenuItem(TR("Duplicar"))) op = {Op::Kind::Duplicate, i, -1, 0, BlockType::Paragraph, 1, false, "", false};
      if (ImGui::MenuItem(TR("Subir"), nullptr, false, i > 0)) op = {Op::Kind::Move, i, i - 1, 0, BlockType::Paragraph, 1, false, "", false};
      if (ImGui::MenuItem(TR("Bajar"), nullptr, false, i + 1 < blockCount)) op = {Op::Kind::Move, i, i + 1, 0, BlockType::Paragraph, 1, false, "", false};
      ImGui::Separator();
      if (ImGui::MenuItem(TR("Eliminar bloque"))) op = {Op::Kind::Remove, i, -1, 0, BlockType::Paragraph, 1, false, "", false};
      ImGui::EndPopup();
    }
    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip)) {
      ImGui::SetDragDropPayload("RICHBLOCK", &i, sizeof(int));
      ImGui::EndDragDropSource();
    }
    if (rowHoverPrev || isActive || handleHover) {  // seis puntos
      const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
      const ImU32 dc = ImGui::GetColorU32(ImGuiCol_TextDisabled, handleHover ? 1.0f : 0.7f);
      const float cx = (r0.x + r1.x) * 0.5f, cy = (r0.y + r1.y) * 0.5f;
      for (int cxi = -1; cxi <= 1; cxi += 2)
        for (int cyi = -1; cyi <= 1; ++cyi) dl->AddCircleFilled(ImVec2(cx + static_cast<float>(cxi) * 2.5f, cy + static_cast<float>(cyi) * 4.5f), 1.5f, dc);
    }
    if (handleHover) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    ImGui::SameLine(0, 0);
    }

    ImGui::BeginGroup();
    int clickIdx = -1;  // carácter visible bajo el clic (para ubicar el cursor al activar el bloque)
    if (isActive && b.type == BlockType::Table) {
      // ---- tabla en edición: una celda de texto por casilla
      Document::TableData t = Document::parseTable(b.raw);
      const int cols = t.cols();
      const bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
      bool tchanged = false;
      ImGui::PushID(n.version);
      if (ImGui::BeginTable("##cells", cols, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_RowBg)) {
        const int focusRow = t.rows.size() > 1 ? 1 : 0;
        for (int r = 0; r < static_cast<int>(t.rows.size()); ++r) {
          ImGui::TableNextRow();
          for (int c = 0; c < cols; ++c) {
            ImGui::TableSetColumnIndex(c);
            ImGui::PushID(r * 4096 + c);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (n.focus && r == focusRow && c == 0) {
              ImGui::SetKeyboardFocusHere();
              n.focus = false;
            }
            if (r == 0) ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetStyleColorVec4(ImGuiCol_TableHeaderBg));
            if (ImGui::InputText("##c", &t.rows[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)])) tchanged = true;
            if (r == 0) ImGui::PopStyleColor();
            ImGui::PopID();
          }
        }
        ImGui::EndTable();
      }
      ImGui::PopID();
      if (ImGui::SmallButton(TR("+ Fila"))) {
        t.rows.push_back(std::vector<std::string>(static_cast<std::size_t>(cols)));
        tchanged = true;
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(TR("+ Columna"))) {
        for (auto& row : t.rows) row.emplace_back();
        t.seps.emplace_back("---");
        tchanged = true;
      }
      ImGui::SameLine();
      ImGui::BeginDisabled(t.rows.size() <= 1);
      if (ImGui::SmallButton(TR("- Fila"))) {
        t.rows.pop_back();
        tchanged = true;
      }
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::BeginDisabled(cols <= 1);
      if (ImGui::SmallButton(TR("- Columna"))) {
        for (auto& row : t.rows) row.pop_back();
        t.seps.pop_back();
        tchanged = true;
      }
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::TextDisabled(TR("(Tab = siguiente celda · Esc = terminar)"));
      // Esc de ImGui revierte la celda; como cada edición ya se guardó en `raw`, basta con no volver a escribirla
      if (tchanged && !esc) {
        b.raw = Document::buildTable(t);
        textChanged = true;
      }
      if (esc && op.kind == Op::Kind::None) op.kind = Op::Kind::Finalize;
    } else if (isActive && Document::isTextBlock(b)) {
      // ---- bloque de texto en edición WYSIWYG: el contenedor (viñeta, título, cita) lo dibuja el mismo renderizador de
      // lectura y solo el texto en línea lo reemplaza el editor (sin marcadores Markdown, con cursor y selección).
      ui::RichEditState& ed = n.ed;
      const Document::SplitBlock sp = Document::splitPrefix(b);
      if (!ed.valid || ed.raw != b.raw) {
        ed.inl = doc::Inline::parse(sp.content);
        ed.raw = b.raw;
        ed.caret = ed.anchor = ed.wantCaret == kEnd ? ed.inl.size() : std::min(ed.wantCaret, ed.inl.size());
        if (ed.wantAnchor != kEnd) ed.anchor = std::min(ed.wantAnchor, ed.inl.size());  // selección pedida (doble clic, Mayús+clic…)
        ed.valid = true;
        ed.wantCaret = kEnd;
        ed.wantAnchor = kEnd;
        ed.pendingActive = false;
        ed.prefX = -1.0f;
        ed.dragging = false;
      }
      ui::RichEditParams prm;
      prm.takeFocus = n.focus;
      prm.index = &project_->index();
      prm.forceBold = b.type == BlockType::Heading;
      prm.mouse = false;  // el ratón lo resuelve el documento (selección entre bloques)
      prm.clip = &n.clip;
      n.focus = false;
      ui::RichEditResult rr;
      ctx.clickWanted = false;
      ctx.inlineOverride = [&](float wrapW, bool) {
        prm.wrapW = wrapW;
        rr = ui::drawRichEdit(ed, prm);
      };
      ui::renderMarkdown(sp.prefix + "x", ctx, "rb");
      ctx.inlineOverride = nullptr;
      n.geoms[static_cast<std::size_t>(i)] = ed.geom;
      if (rr.copied) {  // lo copiado dentro de un bloque conserva su formato al pegarlo en la aplicación
        doc::Block cb;
        cb.raw = rr.copyInl.serialize(true);
        n.clip.blocks.assign(1, cb);
        n.clip.plain = rr.copyInl.plain();
      }

      auto commitRaw = [&] {
        b.raw = sp.prefix + ed.inl.serialize(b.type == BlockType::Paragraph);
        ed.raw = b.raw;
        textChanged = true;
      };
      if (rr.changed) commitRaw();

      // atajos tipo Markdown al escribir un espacio: "# ", "- ", "> ", "1. " al comienzo de un párrafo
      if (rr.typedSpace && b.type == BlockType::Paragraph && op.kind == Op::Kind::None) {
        const std::string pl = ed.inl.plain();
        BlockType t = BlockType::Paragraph;
        int level = 1;
        bool ordered = false;
        if (pl == "- " || pl == "* " || pl == "+ ") t = BlockType::ListItem;
        else if (pl == "> ") t = BlockType::Quote;
        else if (pl.size() >= 3 && pl.size() <= 8 && pl.back() == ' ' && pl[0] == '#' && pl.find_first_not_of('#') == pl.size() - 1) {
          t = BlockType::Heading;
          level = static_cast<int>(pl.size()) - 1;
          if (level > 6) t = BlockType::Paragraph;
        } else if (pl.size() >= 3 && pl.size() <= 6 && std::isdigit(static_cast<unsigned char>(pl[0])) && (pl[pl.size() - 2] == '.' || pl[pl.size() - 2] == ')') &&
                   pl.find_first_not_of("0123456789") == pl.size() - 2) {
          t = BlockType::ListItem;
          ordered = true;
        }
        if (t != BlockType::Paragraph) {
          b.raw.clear();
          ed.raw.clear();
          textChanged = true;
          op = {Op::Kind::Convert, i, -1, 0, t, level, ordered, "", false};
        }
      }

      // menú "/": un párrafo que empieza con "/" ofrece insertar bloques
      std::vector<const SlashItem*> slash;
      const std::string plainNow = ed.inl.plain();
      const bool slashActive = b.type == BlockType::Paragraph && !plainNow.empty() && plainNow[0] == '/';
      if (slashActive) {
        const std::string q = text::foldAscii(plainNow.substr(1));
        for (const auto& it : kSlashItems)  // se busca en español, en inglés y en las palabras clave
          if (q.empty() || text::foldAscii(std::string(it.label) + " " + TR(it.label) + " " + it.keys).find(q) != std::string::npos) slash.push_back(&it);
      }
      auto applySlash = [&](const SlashItem& it) {
        b.raw.clear();
        ed.raw.clear();
        textChanged = true;
        if (it.type == BlockType::Rule || it.type == BlockType::Table) op = {Op::Kind::Insert, i, -1, 0, it.type, 1, false, "", false};
        else if (it.type == BlockType::Image) requestImage(DialogPurpose::InsertImage);
        else op = {Op::Kind::Convert, i, -1, 0, it.type, it.level, it.ordered, "", false};
      };

      // sugerencias de [[ (Tab = la primera) y del menú "/"
      std::vector<std::string> sugg;
      if (ed.acActive) sugg = project_->index().suggestIds(ed.acQuery, 6);
      if (rr.action == ui::RichAction::Indent && ed.acActive && !sugg.empty()) {
        if (const Entity* se = project_->index().find(sugg.front())) {
          ui::richInsertLink(ed, se->name);
          commitRaw();
        }
        rr.action = ui::RichAction::None;
      }
      if (ed.acActive && !sugg.empty()) {
        ImGui::TextDisabled("%s", TR("Enlazar:"));
        for (const auto& sid : sugg) {
          const Entity* se = project_->index().find(sid);
          if (!se) continue;
          ImGui::SameLine();
          ImGui::PushID(sid.c_str());
          if (ImGui::SmallButton(se->name.c_str())) {
            ui::richInsertLink(ed, se->name);
            commitRaw();
            n.focus = true;
          }
          ImGui::PopID();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", TR("(Tab = primera)"));
      } else if (!slash.empty() && rr.focused) {
        ImGui::TextDisabled("%s", TR("Insertar:"));
        for (const SlashItem* it : slash) {
          ImGui::SameLine();
          ImGui::PushID(it->label);
          if (ImGui::SmallButton(TR(it->label))) applySlash(*it);
          ImGui::PopID();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", TR("(Enter = primero)"));
      }

      // acciones pedidas por el editor
      if (op.kind == Op::Kind::None) {
        switch (rr.action) {
          case ui::RichAction::Enter:
            if (!slash.empty()) applySlash(*slash.front());
            else op = {Op::Kind::Split, i, -1, 0, BlockType::Paragraph, 1, false, "", false};
            break;
          case ui::RichAction::BackspaceAtStart: op = {Op::Kind::Merge, i, -1, 0, BlockType::Paragraph, 1, false, "", true}; break;
          case ui::RichAction::DeleteAtEnd:
            if (i + 1 < blockCount) op = {Op::Kind::MergeNext, i, -1, 0, BlockType::Paragraph, 1, false, "", true};
            break;
          case ui::RichAction::UpFromFirst:
            if (i > 0) op = {Op::Kind::Activate, i - 1, -1, kEnd, BlockType::Paragraph, 1, false, "", true};
            break;
          case ui::RichAction::DownFromLast:
            if (i + 1 < blockCount) op = {Op::Kind::Activate, i + 1, -1, 0, BlockType::Paragraph, 1, false, "", true};
            break;
          case ui::RichAction::Indent:
          case ui::RichAction::Outdent:
            if (b.type == BlockType::ListItem) op = {Op::Kind::Indent, i, -1, 0, BlockType::Paragraph, rr.action == ui::RichAction::Indent ? 1 : -1, false, "", false};
            break;
          case ui::RichAction::Escape: op.kind = Op::Kind::Finalize; break;
          case ui::RichAction::ExtendPrev:
          case ui::RichAction::ExtendNext:
            op = {Op::Kind::ExtendSel, rr.action == ui::RichAction::ExtendPrev ? -1 : 1, rr.extendVertical ? 1 : 0, 0, BlockType::Paragraph, 1, false, "", false};
            op.x = rr.extendX;
            break;
          case ui::RichAction::SelectAll: op.kind = Op::Kind::SelectAll; break;
          case ui::RichAction::None: break;
        }
        if (op.kind == Op::Kind::None && rr.richPaste) op.kind = Op::Kind::RangePaste;
        if (op.kind == Op::Kind::None && !rr.paste.empty()) {
          n.pasteLines = rr.paste;
          op = {Op::Kind::Paste, i, -1, 0, BlockType::Paragraph, 1, false, "", false};
        }
      }
      if (rr.focused) {
        if (chordPressed("undo")) wantUndo = true;
        if (chordPressed("redo") || (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false))) wantRedo = true;
      }
      // clic fuera del editor (ningún otro control activo): se cierra el bloque
      if (rr.lostFocus && ImGui::GetActiveID() == 0 && !n.focus && op.kind == Op::Kind::None) op.kind = Op::Kind::Finalize;
      if (n.scrollToActive) {
        ImGui::SetScrollHereY(0.5f);
        n.scrollToActive = false;
      }
    } else if (Document::isTextBlock(b)) {
      // ---- bloque de texto sin el cursor: se dibuja con el mismo motor que el editor (así la selección puede cruzar bloques)
      const Document::SplitBlock sp = Document::splitPrefix(b);
      auto& cache = n.inls[b.uid];
      if (cache.raw != b.raw || (cache.raw.empty() && !cache.inl.empty())) {
        cache.inl = doc::Inline::parse(sp.content);
        cache.raw = b.raw;
        cache.geom.valid = false;
      }
      ui::RichStaticParams sprm;
      sprm.index = &project_->index();
      sprm.forceBold = b.type == BlockType::Heading;
      sprm.cache = &cache.geom;
      if (!ro && b.raw.empty() && blockCount == 1) sprm.placeholder = TR("Clic para escribir… ([[ para enlazar)");
      if (rangeOn && i >= rngLo.block && i <= rngHi.block) {
        const std::size_t len = cache.inl.size();
        sprm.selA = i == rngLo.block ? std::min(rngLo.idx, len) : 0;
        sprm.selB = i == rngHi.block ? std::min(rngHi.idx, len) : len;
        sprm.selNewline = i < rngHi.block;
      }
      ctx.inlineOverride = [&](float wrapW, bool) {
        sprm.wrapW = wrapW;
        n.geoms[static_cast<std::size_t>(i)] = ui::drawRichStatic(cache.inl, sprm);
      };
      ui::renderMarkdown(sp.prefix + "x", ctx, "rb");
      ctx.inlineOverride = nullptr;
    } else if (isActive) {
      // ---- bloque en edición (código, imagen, línea): texto plano
      n.doc.retype(i);
      const bool splittable = b.type != BlockType::Code && b.type != BlockType::Table;
      const float wrapW = ImGui::GetContentRegionAvail().x - style.FramePadding.x * 2 - 6;
      const float lh = ImGui::GetTextLineHeight();
      const ImVec2 ts = ImGui::CalcTextSize(b.raw.c_str(), b.raw.c_str() + b.raw.size(), false, wrapW);
      float h = ts.y + style.FramePadding.y * 2 + lh * ((b.raw.empty() || b.raw.back() == '\n') ? 1.0f : 0.2f);
      h = std::max(h, lh + style.FramePadding.y * 2);
      ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackAlways | ImGuiInputTextFlags_CallbackCompletion |
                                  ImGuiInputTextFlags_WordWrap | ImGuiInputTextFlags_NoUndoRedo;
      if (splittable) flags |= ImGuiInputTextFlags_CtrlEnterForNewLine;

      ImGui::PushID(n.version);
      if (n.focus) {
        ImGui::SetKeyboardFocusHere();
        n.focus = false;
        n.activeSeen = false;
      }
      // En ImGui, Esc dentro de un campo REVIERTE lo escrito desde que se activó; aquí Esc solo debe cerrar el bloque.
      const bool escPressed = n.activeSeen && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
      const std::string beforeEsc = escPressed ? b.raw : std::string();
      const bool edited = ImGui::InputTextMultiline("##blk", &b.raw, ImVec2(-FLT_MIN, h), flags, &Workspace::richCallback, this);
      if (escPressed) b.raw = beforeEsc;
      ImGui::PopID();
      const bool itemActive = ImGui::IsItemActive();
      if (itemActive) n.activeSeen = true;
      if (edited) textChanged = true;

      // ---- menú "/" : un párrafo que empieza con "/" ofrece insertar bloques (Enter = el primero)
      std::vector<const SlashItem*> slash;
      const bool slashActive = b.type == BlockType::Paragraph && !b.raw.empty() && b.raw[0] == '/' && b.raw.find('\n') == std::string::npos;
      if (slashActive) {
        const std::string q = text::foldAscii(b.raw.substr(1));
        for (const auto& it : kSlashItems)  // se busca en español, en inglés y en las palabras clave
          if (q.empty() || text::foldAscii(std::string(it.label) + " " + TR(it.label) + " " + it.keys).find(q) != std::string::npos) slash.push_back(&it);
      }
      auto applySlash = [&](const SlashItem& it) {
        b.raw.clear();  // se borra el "/…" y el bloque queda vacío
        textChanged = true;
        if (it.type == BlockType::Rule || it.type == BlockType::Table) {
          op = {Op::Kind::Insert, i, -1, 0, it.type, 1, false, "", false};
        } else if (it.type == BlockType::Image) {
          requestImage(DialogPurpose::InsertImage);
        } else {
          op = {Op::Kind::Convert, i, -1, 0, it.type, it.level, it.ordered, "", false};
        }
      };
      const bool enterKey = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
      if (!slash.empty() && n.activeSeen && !itemActive && !io.KeyCtrl && op.kind == Op::Kind::None && enterKey) {
        applySlash(*slash.front());
        enterHandled = true;
      }
      if (splittable && n.activeSeen && !itemActive && !io.KeyCtrl && op.kind == Op::Kind::None && !enterHandled && enterKey) {
        op = {Op::Kind::Split, i, -1, static_cast<std::size_t>(std::max(0, n.lastCursor)), BlockType::Paragraph, 1, false, "", false};
        enterHandled = true;
      }
      if (itemActive && op.kind == Op::Kind::None) {
        if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_B, false)) op = {Op::Kind::Inline, -1, -1, 0, BlockType::Paragraph, 1, false, "**", false};
        else if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_I, false)) op = {Op::Kind::Inline, -1, -1, 0, BlockType::Paragraph, 1, false, "*", false};
        else if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && n.lastCursor == 0 && n.lastSelA == n.lastSelB) op = {Op::Kind::Merge, i, -1, 0, BlockType::Paragraph, 1, false, "", true};
        else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, false) && n.lastCursor == 0 && i > 0) op = {Op::Kind::Activate, i - 1, -1, kEnd, BlockType::Paragraph, 1, false, "", true};
        else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, false) && n.lastCursor >= static_cast<int>(b.raw.size()) && i + 1 < blockCount)
          op = {Op::Kind::Activate, i + 1, -1, 0, BlockType::Paragraph, 1, false, "", true};
        else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) op.kind = Op::Kind::Finalize;
        if (n.tabAction != 0 && b.type == BlockType::ListItem && op.kind == Op::Kind::None)
          op = {Op::Kind::Indent, i, -1, 0, BlockType::Paragraph, n.tabAction, false, "", false};
        n.tabAction = 0;
        if (chordPressed("undo")) wantUndo = true;
        if (chordPressed("redo") || (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false))) wantRedo = true;
      }
      // desactivación (clic fuera): se cierra el bloque salvo que haya otra acción pendiente o un botón retenga el ratón
      if (n.activeSeen && !itemActive && !ImGui::IsAnyItemActive() && !n.focus && op.kind == Op::Kind::None && !enterHandled)
        op.kind = Op::Kind::Finalize;

      // sugerencias para [[
      if (n.acActive && (itemActive || ImGui::IsAnyItemActive())) {
        const auto sugg = project_->index().suggestIds(n.acQuery, 6);
        ImGui::TextDisabled(TR("Enlazar:"));
        for (const auto& sid : sugg) {
          const Entity* se = project_->index().find(sid);
          if (!se) continue;
          ImGui::SameLine();
          ImGui::PushID(sid.c_str());
          if (ImGui::SmallButton(se->name.c_str())) {
            const std::string ins = se->name + "]]";
            b.raw.replace(static_cast<std::size_t>(n.acStart), static_cast<std::size_t>(std::max(0, n.acCursor - n.acStart)), ins);
            n.pendingCursor = n.acStart + static_cast<int>(ins.size());
            n.focus = true;
            n.acActive = false;
            ++n.version;
            textChanged = true;
          }
          ImGui::PopID();
        }
        if (!sugg.empty()) {
          ImGui::SameLine();
          ImGui::TextDisabled(TR("(Tab = primera)"));
        }
      } else if (!slash.empty() && (itemActive || ImGui::IsAnyItemActive())) {
        ImGui::TextDisabled(TR("Insertar:"));
        for (const SlashItem* it : slash) {
          ImGui::SameLine();
          ImGui::PushID(it->label);
          if (ImGui::SmallButton(it->label)) applySlash(*it);
          ImGui::PopID();
        }
        ImGui::SameLine();
        ImGui::TextDisabled(TR("(Enter = primero)"));
      }
      if (n.scrollToActive) {
        ImGui::SetScrollHereY(0.5f);
        n.scrollToActive = false;
      }
    } else {
      // ---- bloque en lectura (formateado)
      if (b.raw.empty()) {
        ImGui::TextDisabled(i == 0 && blockCount == 1 ? TR("Clic para escribir… ([[ para enlazar)") : " ");
        ImGui::Dummy(ImVec2(0, 2));
      } else {
        ctx.clickWanted = rowHoverPrev && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        ctx.clickPos = io.MousePos;
        ui::renderMarkdown(b.raw, ctx, "rb");
        clickIdx = ctx.clickIndex;
        ctx.clickWanted = false;
      }
    }
    ImGui::EndGroup();

    const ImVec2 mn(p0.x, ImGui::GetItemRectMin().y);
    const ImVec2 mx(p0.x + fullW, std::max(ImGui::GetItemRectMax().y, mn.y + ImGui::GetTextLineHeight()));
    n.rects[static_cast<std::size_t>(i)] = {mn.x, mn.y, mx.x, mx.y};

    if (rangeOn && !Document::isTextBlock(b) && i >= rngLo.block && i <= rngHi.block)  // bloque especial dentro de la selección
      dl->AddRectFilled(mn, mx, ImGui::GetColorU32(ImGuiCol_TextSelectedBg));
    const bool hoveredNow = ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    if (isActive) dl->AddRect(ImVec2(mn.x + gutter - 3, mn.y - 1), ImVec2(mx.x, mx.y + 1), col(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark)) & 0x66FFFFFFu, 4.0f);
    else if (!ro && hoveredNow && !handleHover) dl->AddRectFilled(ImVec2(mn.x + gutter - 3, mn.y - 1), ImVec2(mx.x, mx.y + 1), IM_COL32(128, 128, 128, 20), 4.0f);
    if (!ro && !isActive && !Document::isTextBlock(b) && hoveredNow && !handleHover && !n.linkClicked && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && op.kind == Op::Kind::None)
    {
      std::size_t where = kEnd;
      if (clickIdx >= 0) {
        // bloques de texto: índice de carácter del modelo WYSIWYG · el resto: desplazamiento en el texto fuente
        where = Document::isTextBlock(b) ? doc::Inline::parse(Document::splitPrefix(b).content).indexForNonSpace(static_cast<std::size_t>(clickIdx))
                                         : Document::caretForVisible(b, static_cast<std::size_t>(clickIdx));
      }
      op = {Op::Kind::Activate, i, -1, where, BlockType::Paragraph, 1, false, "", false};
    }

    // soltar un bloque arrastrado aquí
    if (!ro && ImGui::BeginDragDropTargetCustom(ImRect(mn, mx), ImGui::GetID("##drop"))) {
      if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("RICHBLOCK")) {
        const int from = *static_cast<const int*>(pl->Data);
        op = {Op::Kind::Move, from, i, 0, BlockType::Paragraph, 1, false, "", false};
      }
      ImGui::EndDragDropTarget();
    }
    ImGui::PopID();
  }

  // zona vacía al final: clic = nuevo párrafo (o seguir en el último si está vacío)
  if (!ro) {
    const float rest = std::max(ImGui::GetFontSize() * 3, ImGui::GetContentRegionAvail().y);
    ImGui::InvisibleButton("##tail", ImVec2(-FLT_MIN, rest));
    if (ImGui::IsItemHovered() && blockCount > 0) ImGui::SetTooltip(TR("Clic para agregar texto al final"));
    if (ImGui::IsItemClicked() && op.kind == Op::Kind::None) {
      const Block* last = blockCount > 0 ? &n.doc.blocks.back() : nullptr;
      if (last && last->type == BlockType::Paragraph && last->raw.empty())
        op = {Op::Kind::Activate, blockCount - 1, -1, kEnd, BlockType::Paragraph, 1, false, "", false};
      else
        op = {Op::Kind::Insert, blockCount - 1, -1, 0, BlockType::Paragraph, 1, false, "", false};
    }
  }

  // ---- el documento es uno solo: ratón (clic, arrastre, doble y triple clic, Mayús+clic) y teclado con selección entre bloques
  {
    const ImVec2 m = io.MousePos;
    const auto blockInlOf = [&](int bi) -> const doc::Inline* {
      if (bi < 0 || bi >= blockCount) return nullptr;
      if (bi == n.active && n.ed.valid) return &n.ed.inl;
      const Block& bb = n.doc.blocks[static_cast<std::size_t>(bi)];
      if (!Document::isTextBlock(bb)) return nullptr;
      const auto it = n.inls.find(bb.uid);
      return it == n.inls.end() ? nullptr : &it->second.inl;
    };
    // bloque bajo el ratón (o el más cercano en vertical: arrastrar por encima/debajo de todo selecciona hasta el borde)
    const auto blockAt = [&](ImVec2 pt) {
      int best = -1;
      float bestD = 1e9f;
      for (int k = 0; k < blockCount; ++k) {
        const auto& r = n.rects[static_cast<std::size_t>(k)];
        const float d = pt.y < r[1] ? r[1] - pt.y : pt.y > r[3] ? pt.y - r[3] : 0.0f;
        if (d < bestD) {
          bestD = d;
          best = k;
        }
      }
      return best;
    };
    const auto posAt = [&](int bi, ImVec2 pt) -> DocPos {
      const doc::Inline* inl = blockInlOf(bi);
      const ui::RichGeom& g = n.geoms[static_cast<std::size_t>(bi)];
      if (!inl || !g.valid) return {bi, 0};
      return {bi, ui::richHit(g.L(), *inl, ImVec2(pt.x - g.origin.x, pt.y - g.origin.y))};
    };

    // selección actual (en un bloque o entre bloques): sirve para arrastrar y soltar el texto seleccionado
    bool selOn = false;
    DocPos selLo{}, selHi{};
    if (n.rng.on && !ro) {
      selOn = true;
      selLo = rngLo;
      selHi = rngHi;
    } else if (!ro && hasActive && n.ed.valid && n.ed.hasSelection()) {
      selOn = true;
      selLo = {n.active, n.ed.selA()};
      selHi = {n.active, n.ed.selB()};
    }
    const bool childHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const int hb = childHovered && !anyHandleHover && blockCount > 0 ? blockAt(m) : -1;
    // cursor y tooltip de enlaces
    if (hb >= 0 && !n.dragOn) {
      const auto& r = n.rects[static_cast<std::size_t>(hb)];
      const bool inside = m.y >= r[1] && m.y <= r[3] && m.x >= r[0];
      const doc::Inline* inl = blockInlOf(hb);
      const ui::RichGeom& g = n.geoms[static_cast<std::size_t>(hb)];
      if (inside && inl && g.valid) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
        const int ci = ui::richCharAt(g.L(), *inl, ImVec2(m.x - g.origin.x, m.y - g.origin.y));
        if (ci >= 0 && inl->chars[static_cast<std::size_t>(ci)].link >= 0) {
          const doc::LinkInfo& li = inl->links[static_cast<std::size_t>(inl->chars[static_cast<std::size_t>(ci)].link)];
          if (hb != n.active) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
          if (li.kind == doc::LinkInfo::Kind::Wiki) ui::showLinkTooltip(li.target, ctx);
        }
      }
    }

    if (op.kind == Op::Kind::None && hb >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      const auto& r = n.rects[static_cast<std::size_t>(hb)];
      const Block& hbk = n.doc.blocks[static_cast<std::size_t>(hb)];
      const bool inside = m.y >= r[1] && m.y <= r[3];
      if (Document::isTextBlock(hbk) && inside) {
        const doc::Inline* inl = blockInlOf(hb);
        const ui::RichGeom& g = n.geoms[static_cast<std::size_t>(hb)];
        const DocPos p = posAt(hb, m);
        int ci = -1;
        if (inl && g.valid) ci = ui::richCharAt(g.L(), *inl, ImVec2(m.x - g.origin.x, m.y - g.origin.y));
        if (ci >= 0 && inl->chars[static_cast<std::size_t>(ci)].link >= 0 && hb != n.active && !io.KeyShift) {
          // clic simple sobre un enlace de un bloque que no se está editando: lo sigue
          const doc::LinkInfo& li = inl->links[static_cast<std::size_t>(inl->chars[static_cast<std::size_t>(ci)].link)];
          ui::followLink(li.kind == doc::LinkInfo::Kind::Wiki, li.target, ctx);
          n.linkClicked = true;
        } else if (selOn && !io.KeyShift && io.MouseClickedCount[0] == 1 && !(p < selLo) && p < selHi) {
          // pulsar dentro de lo seleccionado: puede ser un arrastre (mover el texto) o un simple clic (se resuelve al soltar)
          n.dnd = {};
          n.dnd.pending = true;
          n.dnd.sx = m.x;
          n.dnd.sy = m.y;
        } else {
          DocPos anchor = p;
          if (io.KeyShift) {
            if (n.rng.on) anchor = n.rng.anchor;
            else if (hasActive && n.ed.valid) anchor = {n.active, n.ed.anchor};
          }
          DocPos focus = p;
          const int count = io.MouseClickedCount[0];
          if (!io.KeyShift && count == 2 && inl) {  // palabra
            std::size_t a = 0, b2 = 0;
            ui::richWordAt(*inl, p.idx, a, b2);
            anchor = {hb, a};
            focus = {hb, b2};
          } else if (!io.KeyShift && count >= 3 && inl) {  // párrafo entero
            anchor = {hb, 0};
            focus = {hb, inl->size()};
          }
          n.dragOn = count == 1;
          n.dragAnchor = anchor;
          n.lastFocus = focus;
          op = {Op::Kind::Select, -1, -1, 0, BlockType::Paragraph, 1, false, "", false};
          op.pa = anchor;
          op.pf = focus;
        }
      } else if (!Document::isTextBlock(hbk) && inside && io.KeyShift && (n.rng.on || hasActive)) {
        // un bloque especial (código, tabla, imagen, línea) con Mayús: extiende la selección hasta él
        op = {Op::Kind::Select, -1, -1, 0, BlockType::Paragraph, 1, false, "", false};
        op.pa = n.rng.on ? n.rng.anchor : DocPos{n.active, n.ed.valid ? n.ed.anchor : 0};
        op.pf = {hb, 0};
      }
    } else if (n.dragOn) {
      if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (op.kind == Op::Kind::None && blockCount > 0) {
          const int bi = blockAt(m);
          const DocPos f = posAt(bi, m);
          if (!(f == n.lastFocus)) {
            n.lastFocus = f;
            op = {Op::Kind::Select, -1, -1, 0, BlockType::Paragraph, 1, false, "", false};
            op.pa = n.dragAnchor;
            op.pf = f;
          }
        }
        // al arrastrar contra el borde de la ventana, el documento se desplaza
        const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
        if (m.y < wp.y + 12) ImGui::SetScrollY(ImGui::GetScrollY() - std::min(30.0f, (wp.y + 12 - m.y) * 0.5f + 2.0f));
        else if (m.y > wp.y + ws.y - 12) ImGui::SetScrollY(ImGui::GetScrollY() + std::min(30.0f, (m.y - (wp.y + ws.y - 12)) * 0.5f + 2.0f));
      } else {
        n.dragOn = false;
      }
    }

    // menú contextual (clic derecho sobre el texto): Copiar · Cortar · Pegar · Seleccionar todo
    {
      const auto currentSel = [&](DocPos& lo, DocPos& hi) {
        if (n.rng.on) {
          lo = rngLo;
          hi = rngHi;
          return true;
        }
        if (!ro && hasActive && n.ed.valid && n.ed.hasSelection()) {
          lo = {n.active, n.ed.selA()};
          hi = {n.active, n.ed.selB()};
          return true;
        }
        return false;
      };
      if (hb >= 0 && !n.dragOn && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        const auto& r = n.rects[static_cast<std::size_t>(hb)];
        if (m.y >= r[1] && m.y <= r[3] && Document::isTextBlock(n.doc.blocks[static_cast<std::size_t>(hb)])) {
          DocPos lo, hi;
          const DocPos p = posAt(hb, m);
          // sobre lo seleccionado se conserva la selección; fuera de ella el clic derecho coloca el cursor (como en Google Docs)
          if (!(currentSel(lo, hi) && !(p < lo) && !(hi < p)) && op.kind == Op::Kind::None) {
            op = {Op::Kind::Select, -1, -1, 0, BlockType::Paragraph, 1, false, "", false};
            op.pa = op.pf = p;
          }
          ImGui::OpenPopup("##textctx");
        }
      }
      if (ImGui::BeginPopup("##textctx")) {
        DocPos lo, hi;
        const bool has = currentSel(lo, hi);
        const auto doCopy = [&] {
          if (n.rng.on) {
            n.clip = n.doc.copyRange(lo, hi);
          } else if (n.ed.valid) {
            const doc::Inline sel = n.ed.inl.slice(n.ed.selA(), n.ed.selB());
            doc::Block cb;
            cb.raw = sel.serialize(true);
            n.clip.blocks.assign(1, cb);
            n.clip.plain = sel.plain();
          }
          ImGui::SetClipboardText(n.clip.plain.c_str());
        };
        if (ImGui::MenuItem(TR("Copiar"), "Ctrl+C", false, has)) {
          doCopy();
          if (!ro && hasActive) n.focus = true;  // el menú tomó el foco: se devuelve al editor
        }
        if (!ro) {
          if (ImGui::MenuItem(TR("Cortar"), "Ctrl+X", false, has)) {
            doCopy();
            if (op.kind == Op::Kind::None) op.kind = Op::Kind::RangeDelete;
          }
          if (ImGui::MenuItem(TR("Pegar"), "Ctrl+V", false, ImGui::GetClipboardText() != nullptr && *ImGui::GetClipboardText() != 0) && op.kind == Op::Kind::None)
            op.kind = Op::Kind::RangePaste;
        }
        if (ImGui::MenuItem(TR("Seleccionar todo"), "Ctrl+A") && op.kind == Op::Kind::None) op.kind = Op::Kind::SelectAll;
        ImGui::EndPopup();
      }
    }

    // arrastrar y soltar texto seleccionado: mueve (con Ctrl, copia) · Esc cancela · un simple clic colapsa la selección
    if (n.dnd.pending || n.dnd.active) {
      if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        n.dnd = {};
      } else if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (!n.dnd.active && std::hypot(m.x - n.dnd.sx, m.y - n.dnd.sy) > 5.0f) n.dnd.active = true;
        if (n.dnd.active && blockCount > 0) {
          const int bi = blockAt(m);
          n.dnd.valid = childHovered && Document::isTextBlock(n.doc.blocks[static_cast<std::size_t>(bi)]);
          ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
          if (n.dnd.valid) {
            n.dnd.drop = posAt(bi, m);
            const ui::RichGeom& g = n.geoms[static_cast<std::size_t>(bi)];
            const doc::Inline* inl = blockInlOf(bi);
            if (g.valid && inl) {
              const ImVec2 cp = g.L().pos[std::min(n.dnd.drop.idx, inl->size())];
              const float x = std::round(g.origin.x + cp.x), y = g.origin.y + cp.y;
              ImGui::GetWindowDrawList()->AddLine(ImVec2(x, y), ImVec2(x, y + g.L().lineH), ImGui::GetColorU32(ImGuiCol_PlotLinesHovered), 2.0f);
            }
          }
          const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
          if (m.y < wp.y + 12) ImGui::SetScrollY(ImGui::GetScrollY() - std::min(30.0f, (wp.y + 12 - m.y) * 0.5f + 2.0f));
          else if (m.y > wp.y + ws.y - 12) ImGui::SetScrollY(ImGui::GetScrollY() + std::min(30.0f, (m.y - (wp.y + ws.y - 12)) * 0.5f + 2.0f));
        }
      } else {  // soltó el botón
        if (n.dnd.active) {
          if (n.dnd.valid && op.kind == Op::Kind::None) {
            op = {Op::Kind::DragMove, -1, -1, 0, BlockType::Paragraph, 1, io.KeyCtrl, "", false};
            op.pa = n.dnd.drop;
          }
        } else if (op.kind == Op::Kind::None && blockCount > 0 && childHovered) {
          op = {Op::Kind::Select, -1, -1, 0, BlockType::Paragraph, 1, false, "", false};
          op.pa = op.pf = posAt(blockAt(m), m);
        }
        n.dnd = {};
      }
    }

    // teclado con una selección que cruza bloques (dentro de un solo bloque lo atiende el editor del bloque)
    if (n.rng.on && blockCount > 0 && op.kind == Op::Kind::None && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive()) {
      ImGuiContext& gctx = *ImGui::GetCurrentContext();
      if (!ro) {
        gctx.WantTextInputNextFrame = 1;
        gctx.PlatformImeData.WantTextInput = true;
      }
      const bool ctrl = io.KeyCtrl, shift = io.KeyShift, alt = io.KeyAlt;
      const auto pressed = [&](ImGuiKey k, bool repeat = false) { return ImGui::IsKeyPressed(k, repeat); };
      const DocPos lo = rngLo, hi = rngHi;
      const auto collapse = [&](DocPos at) {
        op = {Op::Kind::Select, -1, -1, 0, BlockType::Paragraph, 1, false, "", false};
        op.pa = op.pf = at;
      };
      const auto extend = [&](int dir, int kind) {
        op = {Op::Kind::ExtendSel, dir, kind, 0, BlockType::Paragraph, 1, false, "", false};
        op.x = n.rng.prefX;
      };
      std::string typed;
      for (int k = 0; k < io.InputQueueCharacters.Size; ++k) {
        const char32_t c = static_cast<char32_t>(io.InputQueueCharacters[k]);
        if (c < 32 || c == 127 || (c >= 0xD800 && c <= 0xDFFF) || (c >= 0xE000 && c <= 0xF8FF)) continue;
        doc::appendUtf8(typed, c);
      }
      if (!ro && !typed.empty() && !ctrl) {
        io.InputQueueCharacters.resize(0);
        n.pendingText = typed;
        op.kind = Op::Kind::RangeType;
      } else if (ctrl && !alt && pressed(ImGuiKey_C)) {
        n.clip = n.doc.copyRange(lo, hi);
        ImGui::SetClipboardText(n.clip.plain.c_str());
      } else if (!ro && ctrl && !alt && pressed(ImGuiKey_X)) {
        n.clip = n.doc.copyRange(lo, hi);
        ImGui::SetClipboardText(n.clip.plain.c_str());
        op.kind = Op::Kind::RangeDelete;
      } else if (!ro && ctrl && !alt && pressed(ImGuiKey_V)) {
        op.kind = Op::Kind::RangePaste;
      } else if (ctrl && !alt && pressed(ImGuiKey_A)) {
        op.kind = Op::Kind::SelectAll;
      } else if (!ro && ctrl && !shift && !alt && pressed(ImGuiKey_B)) {
        op = {Op::Kind::RangeToggle, -1, -1, 0, BlockType::Paragraph, 1, false, "**", false};
      } else if (!ro && ctrl && !shift && !alt && pressed(ImGuiKey_I)) {
        op = {Op::Kind::RangeToggle, -1, -1, 0, BlockType::Paragraph, 1, false, "*", false};
      } else if (!ro && (pressed(ImGuiKey_Backspace, true) || pressed(ImGuiKey_Delete, true))) {
        op.kind = Op::Kind::RangeDelete;
      } else if (!ro && !ctrl && (pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter))) {
        op.kind = Op::Kind::RangeEnter;
      } else if (!ro && pressed(ImGuiKey_Tab)) {
        op = {Op::Kind::RangeIndent, -1, -1, 0, BlockType::Paragraph, shift ? -1 : 1, false, "", false};
      } else if (pressed(ImGuiKey_Escape)) {
        collapse(n.rng.focus);
      } else if (pressed(ImGuiKey_LeftArrow, true)) {
        if (shift) extend(-1, ctrl ? 3 : 0);
        else collapse(lo);
      } else if (pressed(ImGuiKey_RightArrow, true)) {
        if (shift) extend(1, ctrl ? 3 : 0);
        else collapse(hi);
      } else if (pressed(ImGuiKey_UpArrow, true)) {
        if (shift) extend(-1, 1);
        else collapse(lo);
      } else if (pressed(ImGuiKey_DownArrow, true)) {
        if (shift) extend(1, 1);
        else collapse(hi);
      } else if (pressed(ImGuiKey_Home, true)) {
        if (shift) extend(-1, 2);
        else collapse(lo);
      } else if (pressed(ImGuiKey_End, true)) {
        if (shift) extend(1, 2);
        else collapse(hi);
      } else if (!ro && chordPressed("undo")) {
        wantUndo = true;
      } else if (!ro && (chordPressed("redo") || (ctrl && shift && pressed(ImGuiKey_Z)))) {
        wantRedo = true;
      }
    }
    // Lectura: Ctrl+A selecciona todo el documento aunque aún no haya selección
    if (ro && !n.rng.on && blockCount > 0 && op.kind == Op::Kind::None && io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_A, false) &&
        ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
      op.kind = Op::Kind::SelectAll;
  }
  ImGui::EndChild();

  // ---- aplicar la acción pedida
  bool structural = false;
  auto activate = [&](int idx, std::size_t pos, bool keyNav) {
    if (idx < 0 || idx >= static_cast<int>(n.doc.blocks.size())) return;
    n.active = idx;
    n.rng.on = false;
    n.focus = true;
    n.activeSeen = false;
    ++n.version;
    // bloques de texto: `pos` es un índice de carácter del modelo WYSIWYG · el resto (código, imagen): desplazamiento en bytes
    n.ed = ui::RichEditState{};
    n.ed.wantCaret = pos;
    n.pendingCursor = pos == kEnd ? static_cast<int>(n.doc.blocks[static_cast<std::size_t>(idx)].raw.size()) : static_cast<int>(pos);
    n.pendingSelA = n.pendingSelB = -1;
    n.acActive = false;
    n.scrollToActive = keyNav;
    project_->sealMerge();
  };
  auto finalizeKeeping = [&](std::initializer_list<int*> keeps, bool allowRemove) {
    if (n.active < 0 || n.active >= static_cast<int>(n.doc.blocks.size())) {
      n.active = -1;
      return;
    }
    const int idx = n.active;
    const Block& cur = n.doc.blocks[static_cast<std::size_t>(idx)];
    if (allowRemove && cur.raw.empty() && n.doc.blocks.size() > 1 && cur.type == BlockType::Paragraph) {
      n.doc.remove(idx);
      for (int* keep : keeps)
        if (keep && *keep >= idx) --*keep;  // si el bloque quitado era el objetivo, se opera sobre el anterior
    } else {
      const int extra = n.doc.reclassify(idx);
      for (int* keep : keeps)
        if (keep && *keep > idx) *keep += extra;
    }
    n.active = -1;
    n.acActive = false;
    structural = true;
    project_->sealMerge();
  };
  auto finalizeActive = [&](int* keep) { finalizeKeeping({keep}, true); };

  // Texto en línea de un bloque (el activo usa el modelo del editor)
  auto inlineOfBlock = [&](int bi) -> doc::Inline {
    if (bi == n.active && n.ed.valid) return n.ed.inl;
    if (bi < 0 || bi >= static_cast<int>(n.doc.blocks.size())) return {};
    const Block& bb = n.doc.blocks[static_cast<std::size_t>(bi)];
    return Document::isTextBlock(bb) ? doc::Inline::parse(Document::splitPrefix(bb).content) : doc::Inline{};
  };
  const auto clampPos = [&](DocPos pos) {
    const int last = static_cast<int>(n.doc.blocks.size()) - 1;
    pos.block = std::clamp(pos.block, 0, std::max(0, last));
    pos.idx = Document::isTextBlock(n.doc.blocks[static_cast<std::size_t>(pos.block)]) ? std::min(pos.idx, n.doc.textLength(pos.block)) : 0;
    return pos;
  };
  // Aplica una selección (extremo fijo A, extremo móvil F): en un solo bloque es el editor normal; entre bloques, el modo rango
  auto applySelect = [&](DocPos A, DocPos F) {
    if (n.doc.blocks.empty()) return;
    A = clampPos(A);
    F = clampPos(F);
    if (ro) {  // Lectura: la selección siempre es un rango (nunca se activa un editor); sin extensión = sin selección
      n.rng.on = !(A == F);
      n.rng.anchor = A;
      n.rng.focus = F;
      n.rng.prefX = -1.0f;
      return;
    }
    if (A.block == F.block && Document::isTextBlock(n.doc.blocks[static_cast<std::size_t>(A.block)])) {
      if (n.active == A.block && n.ed.valid && !n.rng.on) {
        n.ed.anchor = std::min(A.idx, n.ed.inl.size());
        n.ed.caret = std::min(F.idx, n.ed.inl.size());
        n.ed.prefX = -1.0f;
        n.ed.pendingActive = false;
        n.ed.blinkStart = ImGui::GetTime();
      } else {
        int ta = A.block, tf = F.block;
        finalizeKeeping({&ta, &tf}, false);
        activate(tf, F.idx, false);
        n.ed.wantAnchor = A.idx;
      }
    } else {
      int ta = A.block, tf = F.block;
      finalizeKeeping({&ta, &tf}, false);
      n.active = -1;
      n.ed.valid = false;
      n.focus = false;
      n.rng.on = true;
      n.rng.anchor = {ta, A.idx};
      n.rng.focus = {tf, F.idx};
      n.rng.prefX = -1.0f;
    }
  };
  // Mueve un extremo de la selección: un carácter, una línea (↑/↓) o al borde de la línea, cruzando bloques
  auto moveFocus = [&](DocPos f, int dir, int kind, float x) -> DocPos {
    const int N = static_cast<int>(n.doc.blocks.size());
    f = clampPos(f);
    const std::size_t len = n.doc.textLength(f.block);
    const ui::RichGeom* g = static_cast<std::size_t>(f.block) < n.geoms.size() ? &n.geoms[static_cast<std::size_t>(f.block)] : nullptr;
    const doc::Inline inl = inlineOfBlock(f.block);
    if (kind == 3) {  // por palabra (Ctrl+Mayús+←/→): dentro del bloque salta de palabra; en el borde pasa al bloque vecino
      if (dir < 0) {
        if (f.idx > 0) return {f.block, ui::richWordLeft(inl, f.idx)};
        if (f.block > 0) return {f.block - 1, n.doc.textLength(f.block - 1)};
      } else {
        if (f.idx < len) return {f.block, ui::richWordRight(inl, f.idx)};
        if (f.block + 1 < N) return {f.block + 1, 0};
      }
      return f;
    }
    if (kind == 0 || !g || !g->valid) {
      if (dir < 0) {
        if (f.idx > 0) return {f.block, f.idx - 1};
        if (f.block > 0) return {f.block - 1, n.doc.textLength(f.block - 1)};
      } else {
        if (f.idx < len) return {f.block, f.idx + 1};
        if (f.block + 1 < N) return {f.block + 1, 0};
      }
      return f;
    }
    const ui::RichLayout& L = g->L();
    const int line = ui::richLineOf(L, f.idx, inl.size());
    if (kind == 2) {  // inicio / fin de la línea
      if (dir < 0) return {f.block, static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(line)])};
      std::size_t e = static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(line) + 1]);
      if (line < L.lines - 1 && e > 0 && inl.chars[e - 1].cp == U' ') --e;
      return {f.block, e};
    }
    if (x < 0) x = g->origin.x + L.pos[std::min(f.idx, inl.size())].x;
    const int target = line + dir;
    if (target >= 0 && target < L.lines) return {f.block, ui::richHitOnLine(L, inl, x - g->origin.x, target)};
    const int nb = f.block + dir;
    if (nb < 0) return {f.block, 0};
    if (nb >= N) return {f.block, len};
    const ui::RichGeom& g2 = n.geoms[static_cast<std::size_t>(nb)];
    const doc::Inline inl2 = inlineOfBlock(nb);
    if (!g2.valid || !Document::isTextBlock(n.doc.blocks[static_cast<std::size_t>(nb)])) return {nb, 0};
    return {nb, ui::richHitOnLine(g2.L(), inl2, x - g2.origin.x, dir < 0 ? g2.L().lines - 1 : 0)};
  };
  // Extremos de lo seleccionado ahora (en un bloque o entre bloques); false si no hay nada activo
  auto currentSelection = [&](DocPos& A, DocPos& F) {
    if (n.rng.on) {
      A = n.rng.anchor;
      F = n.rng.focus;
      return true;
    }
    if (n.active >= 0 && n.active < static_cast<int>(n.doc.blocks.size()) && n.ed.valid) {
      A = {n.active, n.ed.anchor};
      F = {n.active, n.ed.caret};
      return true;
    }
    return false;
  };
  // Partir un bloque de texto en `caret` (Enter): ítem vacío sale de la lista, cita vacía sale de la cita
  auto splitText = [&](int bi, const doc::Inline& inl, std::size_t caret) {
    Block& b = n.doc.blocks[static_cast<std::size_t>(bi)];
    const Document::SplitBlock sp = Document::splitPrefix(b);
    if (b.type == BlockType::ListItem && inl.empty()) {  // Enter en un ítem vacío: sale de la lista
      b.raw = sp.prefix;
      const Caret c = n.doc.splitAt(bi, b.raw.size());
      activate(c.block, 0, true);
    } else if (b.type == BlockType::Quote && inl.empty()) {  // ... y de la cita
      b.raw.clear();
      n.doc.retype(bi);
      activate(bi, 0, true);
    } else {
      const doc::Inline left = inl.slice(0, caret), right = inl.slice(caret, inl.size());
      const bool para = b.type == BlockType::Paragraph;
      const std::string leftRaw = sp.prefix + left.serialize(para);
      const std::string rightRaw = b.type == BlockType::ListItem ? Document::nextListPrefix(b) + right.serialize(false) : right.serialize(true);
      const Caret c = n.doc.splitWith(bi, leftRaw, rightRaw);
      activate(c.block, 0, true);
    }
  };

  switch (op.kind) {
    case Op::Kind::None: break;
    case Op::Kind::Activate: {
      int target = op.a;
      finalizeActive(&target);
      activate(target, op.pos, op.keyNav);
      break;
    }
    case Op::Kind::Finalize: finalizeActive(nullptr); break;
    case Op::Kind::Split: {
      Block& b = n.doc.blocks[static_cast<std::size_t>(op.a)];
      if (Document::isTextBlock(b) && n.ed.valid) {
        doc::Inline& inl = n.ed.inl;
        if (n.ed.hasSelection()) {
          const std::size_t a0 = n.ed.selA();
          inl.erase(a0, n.ed.selB());
          n.ed.setCaret(a0);
        }
        splitText(op.a, inl, n.ed.caret);
      } else {
        n.doc.retype(op.a);
        const Caret c = n.doc.splitAt(op.a, static_cast<std::size_t>(std::max(0, n.lastCursor)));
        activate(c.block, c.pos, true);
      }
      structural = true;
      break;
    }
    case Op::Kind::Merge: {
      std::size_t prevLen = 0;
      bool prevText = false;
      if (op.a > 0 && Document::isTextBlock(n.doc.blocks[static_cast<std::size_t>(op.a - 1)])) {
        prevLen = doc::Inline::parse(Document::splitPrefix(n.doc.blocks[static_cast<std::size_t>(op.a - 1)]).content).size();
        prevText = true;
      }
      n.doc.retype(op.a);
      const Caret c = n.doc.mergeWithPrevious(op.a);
      const bool merged = c.block != op.a;
      activate(c.block, merged ? (prevText ? prevLen : c.pos) : 0, true);
      structural = true;
      break;
    }
    case Op::Kind::MergeNext: {  // Supr al final del bloque: trae el texto del siguiente
      const int nextIdx = op.a + 1;
      if (nextIdx >= static_cast<int>(n.doc.blocks.size())) break;
      Block& nb = n.doc.blocks[static_cast<std::size_t>(nextIdx)];
      if (!Document::isTextBlock(nb)) break;
      const std::size_t curLen = n.ed.valid ? n.ed.inl.size() : kEnd;
      if (nb.type != BlockType::Paragraph) n.doc.convert(nextIdx, BlockType::Paragraph);
      n.doc.mergeWithPrevious(nextIdx);
      activate(op.a, curLen, true);
      structural = true;
      break;
    }
    case Op::Kind::Paste: {  // pegado multilínea: el texto se reparte en bloques
      Block& b = n.doc.blocks[static_cast<std::size_t>(op.a)];
      if (!Document::isTextBlock(b) || !n.ed.valid || n.pasteLines.size() < 2) break;
      const Document::SplitBlock sp = Document::splitPrefix(b);
      doc::Inline& inl = n.ed.inl;
      if (n.ed.hasSelection()) {
        const std::size_t a0 = n.ed.selA();
        inl.erase(a0, n.ed.selB());
        n.ed.setCaret(a0);
      }
      const std::vector<std::string> lines = n.pasteLines;
      n.pasteLines.clear();
      doc::Inline leftInl = inl.slice(0, n.ed.caret);
      leftInl.insertText(leftInl.size(), lines.front(), leftInl.flagsFor(leftInl.size()));
      doc::Inline lastInl;
      lastInl.insertText(0, lines.back(), 0);
      const std::size_t lastLen = lastInl.size();
      lastInl.append(inl.slice(n.ed.caret, inl.size()));
      const Caret c = n.doc.splitWith(op.a, sp.prefix + leftInl.serialize(b.type == BlockType::Paragraph), lastInl.serialize(true));
      int at = op.a;
      for (std::size_t k = 1; k + 1 < lines.size(); ++k) {
        doc::Inline mid;
        mid.insertText(0, lines[k], 0);
        const Caret m = n.doc.insertAfter(at, BlockType::Paragraph);
        n.doc.blocks[static_cast<std::size_t>(m.block)].raw = mid.serialize(true);
        n.doc.retype(m.block);
        at = m.block;
      }
      (void)c;
      activate(at + 1, lastLen, true);
      structural = true;
      break;
    }
    case Op::Kind::Convert: {
      n.doc.retype(op.a);
      n.doc.convert(op.a, op.type, op.level, op.ordered);
      activate(op.a, op.type == BlockType::Code ? std::size_t{4} : kEnd, false);  // en un bloque de código: dentro de las comillas
      structural = true;
      break;
    }
    case Op::Kind::Indent: {
      const std::size_t keep = n.ed.valid ? n.ed.caret : kEnd;  // la sangría solo toca el prefijo: el cursor no se mueve
      n.doc.indent(op.a, op.level);
      activate(op.a, keep, false);
      structural = true;
      break;
    }
    case Op::Kind::Insert: {
      int target = op.a;
      finalizeActive(&target);
      const Caret c = n.doc.insertAfter(target, op.type);
      if (op.type == BlockType::Rule) n.active = -1;
      else activate(c.block, c.pos, true);
      structural = true;
      break;
    }
    case Op::Kind::Duplicate: {
      const Caret c = n.doc.duplicate(op.a);
      activate(c.block, c.pos, true);
      structural = true;
      break;
    }
    case Op::Kind::Remove: {
      n.doc.remove(op.a);
      if (n.active == op.a) n.active = -1;
      else if (n.active > op.a) --n.active;
      structural = true;
      break;
    }
    case Op::Kind::Move: {
      n.doc.move(op.a, op.b);
      if (n.active == op.a) n.active = op.b;
      else if (op.a < n.active && n.active <= op.b) --n.active;
      else if (op.b <= n.active && n.active < op.a) ++n.active;
      ++n.version;
      structural = true;
      break;
    }
    case Op::Kind::Inline:
    case Op::Kind::WikiLink: {
      if (n.rng.on && op.kind == Op::Kind::Inline) {
        const std::string m = op.marker;
        if (n.doc.toggleRange(rngLo, rngHi, m == "**" ? doc::kBold : m == "*" ? doc::kItalic : doc::kCode)) structural = true;
        break;
      }
      if (n.active < 0 || n.active >= static_cast<int>(n.doc.blocks.size())) break;
      Block& b = n.doc.blocks[static_cast<std::size_t>(n.active)];
      if (!Document::isTextBlock(b) || !n.ed.valid) break;  // código/imagen: sin formato en línea
      bool changedText;
      if (op.kind == Op::Kind::WikiLink) {
        changedText = ui::richWrapLink(n.ed);
      } else {
        const std::string m = op.marker;
        changedText = ui::richToggle(n.ed, m == "**" ? doc::kBold : m == "*" ? doc::kItalic : doc::kCode);
      }
      if (changedText) {
        const Document::SplitBlock sp = Document::splitPrefix(b);
        b.raw = sp.prefix + n.ed.inl.serialize(b.type == BlockType::Paragraph);
        n.ed.raw = b.raw;
        structural = true;  // cada formato es un paso de deshacer
      }
      n.focus = true;  // devuelve el foco al editor (el botón lo había tomado)
      break;
    }
    case Op::Kind::Select: applySelect(op.pa, op.pf); break;
    case Op::Kind::ExtendSel: {
      DocPos A, F;
      if (!currentSelection(A, F)) break;
      const bool vertical = op.b == 1;
      float x = op.x;
      if (vertical && n.rng.on && n.rng.prefX >= 0) x = n.rng.prefX;
      const DocPos nf = moveFocus(F, op.a, op.b, vertical ? x : -1.0f);
      const float keepX = vertical ? (x >= 0 ? x : op.x) : -1.0f;
      applySelect(A, nf);
      if (n.rng.on) n.rng.prefX = keepX;
      break;
    }
    case Op::Kind::SelectAll: applySelect({0, 0}, n.doc.endOfDocument()); break;
    case Op::Kind::RangeDelete:
    case Op::Kind::RangeType:
    case Op::Kind::RangeEnter:
    case Op::Kind::RangePaste: {
      DocPos A, F;
      if (!currentSelection(A, F)) break;
      DocPos lo = clampPos(std::min(A, F)), hi = clampPos(std::max(A, F));
      project_->sealMerge();
      DocPos at = n.doc.deleteRange(lo, hi);
      n.rng.on = false;
      n.active = -1;
      if (op.kind == Op::Kind::RangeType) {
        at = clampPos(at);
        Block& tb = n.doc.blocks[static_cast<std::size_t>(at.block)];
        if (Document::isTextBlock(tb)) {
          const Document::SplitBlock sp = Document::splitPrefix(tb);
          doc::Inline inl = doc::Inline::parse(sp.content);
          inl.insertText(at.idx, n.pendingText, inl.flagsFor(at.idx));
          tb.raw = sp.prefix + inl.serialize(tb.type == BlockType::Paragraph);
          at.idx += doc::decodeUtf8(n.pendingText).size();
        }
        n.pendingText.clear();
      } else if (op.kind == Op::Kind::RangeEnter) {
        at = clampPos(at);
        if (Document::isTextBlock(n.doc.blocks[static_cast<std::size_t>(at.block)])) {
          const doc::Inline inl = doc::Inline::parse(Document::splitPrefix(n.doc.blocks[static_cast<std::size_t>(at.block)]).content);
          splitText(at.block, inl, at.idx);
          structural = true;
          project_->sealMerge();
          break;
        }
      } else if (op.kind == Op::Kind::RangePaste) {
        const std::string text = ui::richNormalizeNewlines(ImGui::GetClipboardText());
        doc::Clip clip;
        if (!n.clip.empty() && text == n.clip.plain) {
          clip = n.clip;
        } else if (!text.empty()) {
          clip.plain = text;
          std::size_t from = 0;
          std::string norm;
          for (std::size_t k = 0; k < text.size(); ++k) {
            if (text[k] == '\r') {
              if (k + 1 < text.size() && text[k + 1] == '\n') continue;
              norm += '\n';
            } else {
              norm += text[k];
            }
          }
          while (!norm.empty() && norm.back() == '\n') norm.pop_back();
          while (true) {
            const std::size_t e2 = norm.find('\n', from);
            const std::string line = norm.substr(from, e2 == std::string::npos ? std::string::npos : e2 - from);
            doc::Inline li;
            li.insertText(0, line, 0);
            doc::Block pb;
            pb.raw = li.serialize(true);
            clip.blocks.push_back(pb);
            if (e2 == std::string::npos) break;
            from = e2 + 1;
          }
        }
        if (!clip.empty()) at = n.doc.pasteClip(at, clip);
      }
      at = clampPos(at);
      activate(at.block, at.idx, true);
      structural = true;
      project_->sealMerge();
      break;
    }
    case Op::Kind::RangeToggle: {
      const std::string m = op.marker;
      if (n.rng.on && n.doc.toggleRange(rngLo, rngHi, m == "**" ? doc::kBold : m == "*" ? doc::kItalic : doc::kCode)) structural = true;
      break;
    }
    case Op::Kind::RangeConvert:
      n.doc.convertRange(op.a, op.b, op.type, op.level, op.ordered);
      structural = true;
      break;
    case Op::Kind::RangeIndent: {  // solo toca el prefijo de los ítems de lista: la selección sigue igual
      if (!n.rng.on) break;
      project_->sealMerge();
      for (int bi = rngLo.block; bi <= rngHi.block && bi < static_cast<int>(n.doc.blocks.size()); ++bi) n.doc.indent(bi, op.level);
      structural = true;
      break;
    }
    case Op::Kind::DragMove: {  // soltar la selección en otra posición (un único paso de deshacer)
      DocPos A, F;
      if (!currentSelection(A, F)) break;
      const DocPos lo = clampPos(std::min(A, F)), hi = clampPos(std::max(A, F));
      DocPos drop = clampPos(op.pa);
      if (!Document::isTextBlock(n.doc.blocks[static_cast<std::size_t>(drop.block)])) break;
      if (!(drop < lo) && !(hi < drop)) break;  // soltar dentro de lo mismo seleccionado: nada
      const doc::Clip clip = n.doc.copyRange(lo, hi);
      if (clip.empty()) break;
      project_->sealMerge();
      if (!op.ordered) {  // mover: primero se borra el origen y la posición de destino se corre en consecuencia
        n.doc.deleteRange(lo, hi);
        if (hi < drop) {
          if (drop.block == hi.block) drop = {lo.block, lo.idx + (drop.idx - hi.idx)};
          else drop.block -= hi.block - lo.block;
        }
      }
      const DocPos end = n.doc.pasteClip(drop, clip);
      n.rng.on = false;
      n.active = -1;
      n.ed.valid = false;
      applySelect(drop, clampPos(end));  // lo soltado queda seleccionado, como en Google Docs
      structural = true;
      project_->sealMerge();
      break;
    }
  }

  // ---- confirmar cambios en la entidad (undo/redo, guardado)
  if (textChanged || structural) {
    const std::string body = n.doc.serialize();
    if (body != n.docSource) {
      if (!structural) {
        const double now = ImGui::GetTime();
        if (now - n.lastTypeTime > 0.9) project_->sealMerge();  // una pausa al escribir = un paso de deshacer
        n.lastTypeTime = now;
      }
      d.body = body;
      project_->editEntity(d, structural ? std::string{} : id + ":body");
      if (structural) project_->sealMerge();
      n.docSource = body;
    }
  }
  if (wantUndo) {
    project_->sealMerge();
    project_->undo();
  } else if (wantRedo) {
    project_->sealMerge();
    project_->redo();
  }
}

}  // namespace dw
