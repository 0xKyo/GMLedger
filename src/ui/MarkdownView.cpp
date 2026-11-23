#include "ui/MarkdownView.h"
#include "util/Log.h"

#include <algorithm>
#include <cctype>

#include "imgui.h"
#include "tools/Markdown.h"
#include "ui/Fonts.h"
#include "ui/Theme.h"
#include "util/Text.h"
#include "i18n/I18n.h"

namespace dw::ui {

namespace {

struct Span {
  std::string text;
  bool bold = false, italic = false, code = false;
  enum class Link { None, Wiki, Url } link = Link::None;
  std::string target;
  Resolution res;
};

ImU32 col(const ImVec4& v) { return ImGui::ColorConvertFloat4ToU32(v); }

std::vector<Span> parseInline(std::string_view s, const MarkdownCtx& ctx) {
  std::vector<Span> out;
  Span cur;
  bool bold = false, italic = false;
  auto flush = [&] {
    if (!cur.text.empty()) out.push_back(cur);
    cur = Span{};
    cur.bold = bold;
    cur.italic = italic;
  };
  cur.bold = bold;
  for (std::size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (c == '\\' && i + 1 < s.size()) {
      cur.text += s[++i];
    } else if (c == '[' && i + 1 < s.size() && s[i + 1] == '[') {
      const std::size_t close = s.find("]]", i + 2);
      if (close == std::string_view::npos) {
        cur.text += c;
        continue;
      }
      flush();
      std::string inner(s.substr(i + 2, close - i - 2));
      std::string target = inner, label = inner;
      if (const auto bar = inner.find('|'); bar != std::string::npos) {
        target = inner.substr(0, bar);
        label = inner.substr(bar + 1);
      }
      if (const auto hash = target.find('#'); hash != std::string::npos) target = target.substr(0, hash);
      if (inner.find('|') == std::string::npos) label = target;
      Span sp;
      sp.text = label;
      sp.bold = bold;
      sp.italic = italic;
      sp.link = Span::Link::Wiki;
      sp.target = std::string(text::trim(target));
      if (ctx.index) sp.res = ctx.index->resolve(sp.target);
      out.push_back(std::move(sp));
      i = close + 1;
    } else if (c == '!' && i + 1 < s.size() && s[i + 1] == '[') {
      const std::size_t close = s.find("](", i + 2);
      const std::size_t end = close == std::string_view::npos ? close : s.find(')', close + 2);
      if (end != std::string_view::npos) {
        cur.text += "[imagen: " + std::string(s.substr(i + 2, close - i - 2)) + "]";
        i = end;
      } else {
        cur.text += c;
      }
    } else if (c == '[') {
      const std::size_t close = s.find("](", i + 1);
      const std::size_t end = close == std::string_view::npos ? close : s.find(')', close + 2);
      if (end != std::string_view::npos) {
        flush();
        Span sp;
        sp.text = std::string(s.substr(i + 1, close - i - 1));
        sp.bold = bold;
        sp.italic = italic;
        sp.link = Span::Link::Url;
        sp.target = std::string(s.substr(close + 2, end - close - 2));
        out.push_back(std::move(sp));
        i = end;
      } else {
        cur.text += c;
      }
    } else if (c == '*' && i + 1 < s.size() && s[i + 1] == '*') {
      flush();
      bold = !bold;
      cur.bold = bold;
      ++i;
    } else if (c == '*' || (c == '_' && (i == 0 || !std::isalnum(static_cast<unsigned char>(s[i - 1]))) &&
                           i + 1 < s.size() && !std::isspace(static_cast<unsigned char>(s[i + 1])))) {
      flush();
      italic = !italic;
      cur.italic = italic;
    } else if (c == '`') {
      const std::size_t close = s.find('`', i + 1);
      if (close == std::string_view::npos) {
        cur.text += c;
        continue;
      }
      flush();
      Span sp;
      sp.text = std::string(s.substr(i + 1, close - i - 1));
      sp.code = true;
      out.push_back(std::move(sp));
      i = close;
    } else {
      cur.text += c;
    }
  }
  flush();
  return out;
}

void showWikiTooltip(const Span& sp, const MarkdownCtx& ctx) {
  ImGui::BeginTooltip();
  if (sp.res.kind == Resolution::Kind::Unique && ctx.index) {
    if (const Entity* e = ctx.index->find(sp.res.id)) {
      ImGui::TextUnformatted(e->name.c_str());
      ImGui::TextDisabled("%s", typeLabel(e->type).c_str());
      if (!e->summary.empty()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
        ImGui::TextWrapped("%s", e->summary.c_str());
        ImGui::PopTextWrapPos();
      }
    }
  } else if (sp.res.kind == Resolution::Kind::Ambiguous) {
    ImGui::TextColored(theme::palette().linkAmbiguous, TR("Ambiguo: %s"), sp.target.c_str());
    for (const auto& c : sp.res.candidates)
      if (const Entity* e = ctx.index->find(c)) ImGui::BulletText("%s (%s)", e->name.c_str(), typeLabel(e->type).c_str());
    ImGui::TextDisabled(TR("Usá el id: [[%s]]"), sp.res.candidates.front().c_str());
  } else {
    ImGui::TextColored(theme::palette().linkBroken, TR("No existe: %s"), sp.target.c_str());
    ImGui::TextDisabled(TR("Clic para crear la entidad"));
  }
  ImGui::EndTooltip();
}

// Dibuja los spans con ajuste de línea. Devuelve la altura usada y avanza el cursor de ImGui.
void drawSpans(const std::vector<Span>& spans, float wrapW, ImU32 baseColor, MarkdownCtx& ctx) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float lineH = ImGui::GetTextLineHeight();
  const float lineGap = 2.0f;
  const float spaceW = ImGui::CalcTextSize(" ").x;
  const auto& pal = theme::palette();
  float x = 0, y = 0;
  const Span* hoveredLink = nullptr;
  bool clicked = false;
  const bool windowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

  for (const auto& sp : spans) {
    std::size_t pos = 0;
    const std::string& t = sp.text;
    bool first = true;
    while (pos < t.size()) {
      const bool leadingSpace = t[pos] == ' ';
      while (pos < t.size() && t[pos] == ' ') ++pos;
      if (pos >= t.size()) {
        if (leadingSpace) x += spaceW;
        break;
      }
      std::size_t end = t.find(' ', pos);
      if (end == std::string::npos) end = t.size();
      const char* wb = t.c_str() + pos;
      const char* we = t.c_str() + end;
      // familia real según el estilo; si faltara, se cae a la imitación (doble trazo / inclinación)
      ImFont* face = sp.code ? fonts::mono : sp.bold && sp.italic ? fonts::boldItalic : sp.bold ? fonts::bold : sp.italic ? fonts::italic : nullptr;
      const bool pushed = face != nullptr;
      const float bodyAscent = ImGui::GetFontBaked()->Ascent;
      if (pushed) ImGui::PushFont(face, ImGui::GetStyle().FontSizeBase * (sp.code ? 0.95f : fonts::faceScale()));
      const float baselineShift = pushed ? bodyAscent - ImGui::GetFontBaked()->Ascent : 0.0f;  // alinea las líneas base
      const bool fakeBold = sp.bold && !sp.code && !(sp.italic ? fonts::boldItalic : fonts::bold);
      const bool fakeItalic = sp.italic && !sp.code && !(sp.bold ? fonts::boldItalic : fonts::italic);
      const float w = ImGui::CalcTextSize(wb, we).x;
      const bool needSpace = (leadingSpace || !first) && x > 0;
      first = false;
      float add = needSpace ? spaceW : 0.0f;
      if (x > 0 && x + add + w > wrapW) {
        x = 0;
        y += lineH + lineGap;
        add = 0;
      }
      x += add;
      const ImVec2 p(origin.x + x, origin.y + y);
      ImU32 c = baseColor;
      if (sp.link == Span::Link::Wiki)
        c = col(sp.res.kind == Resolution::Kind::Unique ? pal.link
                : sp.res.kind == Resolution::Kind::Ambiguous ? pal.linkAmbiguous
                                                             : pal.linkBroken);
      else if (sp.link == Span::Link::Url) c = col(pal.link);
      if (sp.code) {
        dl->AddRectFilled(ImVec2(p.x - 2, p.y), ImVec2(p.x + w + 2, p.y + lineH), IM_COL32(128, 128, 128, 50), 3.0f);
        c = col(pal.accent);
      }
      bool hovered = false;
      if (sp.link != Span::Link::None) {
        const ImVec2 mn = p, mx(p.x + w, p.y + lineH);
        hovered = windowHovered && ImGui::IsMouseHoveringRect(mn, mx);
        const float thick = hovered ? 2.0f : 1.0f;
        dl->AddLine(ImVec2(p.x, p.y + lineH - 1), ImVec2(p.x + w, p.y + lineH - 1), (c & 0x00FFFFFF) | (hovered ? 0xFF000000u : 0x80000000u),
                    thick);
        if (hovered) {
          hoveredLink = &sp;
          if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked = true;
        }
      }
      {
        const int v0 = dl->VtxBuffer.Size;
        dl->AddText(ImVec2(p.x, p.y + baselineShift), c, wb, we);
        if (fakeBold) dl->AddText(ImVec2(p.x + std::max(0.7f, ImGui::GetFontSize() * 0.045f), p.y), c, wb, we);
        if (fakeItalic) {
          const float pivot = p.y + lineH * 0.62f;
          for (int v = v0; v < dl->VtxBuffer.Size; ++v) dl->VtxBuffer[v].pos.x += (pivot - dl->VtxBuffer[v].pos.y) * 0.21f;
        }
      }

      // ---- clic -> cursor: cuántos caracteres visibles (sin espacios) hay antes del punto del clic
      {
        std::size_t chars = 0;
        for (const char* q = wb; q < we; ++q)
          if ((static_cast<unsigned char>(*q) & 0xC0) != 0x80) ++chars;
        if (ctx.clickWanted) {
          const float dx = ctx.clickPos.x < p.x ? p.x - ctx.clickPos.x : ctx.clickPos.x > p.x + w ? ctx.clickPos.x - (p.x + w) : 0.0f;
          const float dy = ctx.clickPos.y < p.y ? p.y - ctx.clickPos.y : ctx.clickPos.y > p.y + lineH ? ctx.clickPos.y - (p.y + lineH) : 0.0f;
          const float dist = dx + dy * 4.0f;  // la fila pesa más que la columna
          if (dist < ctx.clickBest) {
            ctx.clickBest = dist;
            std::size_t idx = static_cast<std::size_t>(ctx.visCounter);
            if (ctx.clickPos.x >= p.x + w) {
              idx += chars;
            } else if (ctx.clickPos.x > p.x) {
              const char* q = wb;
              std::size_t k = 0;
              while (q < we) {  // avanza carácter a carácter hasta pasar la mitad del carácter bajo el clic
                const char* nq = q + 1;
                while (nq < we && (static_cast<unsigned char>(*nq) & 0xC0) == 0x80) ++nq;
                const float left = ImGui::CalcTextSize(wb, q).x;
                const float right = ImGui::CalcTextSize(wb, nq).x;
                if (ctx.clickPos.x - p.x < (left + right) * 0.5f) break;
                q = nq;
                ++k;
              }
              idx += k;
            }
            ctx.clickIndex = static_cast<int>(idx);
          }
        }
        ctx.visCounter += static_cast<int>(chars);
      }
      if (pushed) ImGui::PopFont();
      x += w;
      pos = end;
    }
  }
  ImGui::Dummy(ImVec2(wrapW, y + lineH));

  if (hoveredLink) {
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (clicked && ctx.linkClicked) *ctx.linkClicked = true;
    if (clicked) {
      logger::info("Clic en enlace {} '{}' (resolución {})", hoveredLink->link == Span::Link::Wiki ? "wiki" : "url", hoveredLink->target,
                   static_cast<int>(hoveredLink->res.kind));
      logger::trace("MarkdownView: clic en enlace");
      logger::traceDetail(hoveredLink->target);
    }
    if (hoveredLink->link == Span::Link::Wiki) {
      showWikiTooltip(*hoveredLink, ctx);
      if (clicked) {
        if (hoveredLink->res.kind == Resolution::Kind::Unique && ctx.openEntity) ctx.openEntity(hoveredLink->res.id);
        else if (hoveredLink->res.kind == Resolution::Kind::Ambiguous && ctx.openEntity && !hoveredLink->res.candidates.empty())
          ctx.openEntity(hoveredLink->res.candidates.front());
        else if (hoveredLink->res.kind == Resolution::Kind::None && ctx.createEntity) ctx.createEntity(hoveredLink->target);
      }
    } else if (clicked && ctx.openUrl) {
      ctx.openUrl(hoveredLink->target);
    }
  }
}

void inlineBlock(std::string_view text, MarkdownCtx& ctx, bool bold = false) {
  if (ctx.inlineOverride) {  // el editor WYSIWYG dibuja aquí el texto del bloque activo
    ctx.inlineOverride(std::max(40.0f, ImGui::GetContentRegionAvail().x), bold);
    return;
  }
  auto spans = parseInline(text, ctx);
  if (bold)
    for (auto& s : spans) s.bold = true;
  drawSpans(spans, std::max(40.0f, ImGui::GetContentRegionAvail().x), ImGui::GetColorU32(ImGuiCol_Text), ctx);
}

bool isHr(std::string_view t) {
  if (t.size() < 3) return false;
  const char c = t[0];
  if (c != '-' && c != '*' && c != '_') return false;
  for (const char x : t)
    if (x != c && x != ' ') return false;
  return true;
}

bool isTableLine(std::string_view t) { return t.size() >= 2 && t.front() == '|' && t.back() == '|'; }

struct ListItem {
  bool ok = false;
  int level = 0;
  bool ordered = false;
  std::string number;
  std::string content;
};

ListItem parseListItem(const std::string& line) {
  ListItem li;
  std::size_t i = 0;
  int spaces = 0;
  while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) {
    spaces += line[i] == '\t' ? 4 : 1;
    ++i;
  }
  if (i + 1 < line.size() && (line[i] == '-' || line[i] == '*' || line[i] == '+') && line[i + 1] == ' ') {
    if (line[i] == '*' && i + 2 < line.size() && line[i + 2] == '*') return li;  // **negrita** al inicio
    li.ok = true;
    li.content = line.substr(i + 2);
  } else {
    std::size_t j = i;
    while (j < line.size() && std::isdigit(static_cast<unsigned char>(line[j]))) ++j;
    if (j > i && j + 1 < line.size() && (line[j] == '.' || line[j] == ')') && line[j + 1] == ' ') {
      li.ok = true;
      li.ordered = true;
      li.number = line.substr(i, j - i + 1);
      li.content = line.substr(j + 2);
    }
  }
  li.level = spaces / 2;
  return li;
}

bool isImageLine(const std::string& t, std::string& alt, std::string& path) {
  if (t.size() < 5 || t[0] != '!' || t[1] != '[') return false;
  const auto close = t.find("](");
  if (close == std::string::npos || t.back() != ')') return false;
  alt = t.substr(2, close - 2);
  path = t.substr(close + 2, t.size() - close - 3);
  return true;
}

// Línea que es solo una ficha incrustada: «![[Nombre]]» (también «![[Nombre|texto]]»). Devuelve el destino.
bool isEmbedLine(const std::string_view t, std::string& target) {
  if (t.size() < 6 || t.substr(0, 3) != "![[" || t.substr(t.size() - 2) != "]]") return false;
  std::string inner(t.substr(3, t.size() - 5));
  if (inner.find("[[") != std::string::npos || inner.find("]]") != std::string::npos) return false;
  if (const auto bar = inner.find('|'); bar != std::string::npos) inner = inner.substr(0, bar);
  if (const auto hash = inner.find('#'); hash != std::string::npos) inner = inner.substr(0, hash);
  target = std::string(text::trim(inner));
  return !target.empty();
}

bool startsSpecial(const std::string& line) {
  const std::string_view t = text::trim(line);
  if (t.empty()) return true;
  if (t[0] == '#' || t[0] == '>' || isHr(t) || isTableLine(t)) return true;
  if (text::startsWith(t, "```") || text::startsWith(t, "~~~")) return true;
  if (parseListItem(line).ok) return true;
  std::string a, p;
  std::string target;
  return isImageLine(std::string(t), a, p) || isEmbedLine(t, target);
}

}  // namespace

void renderMarkdown(const std::string& markdown, MarkdownCtx& ctx, const char* idScope) {
  ctx.visCounter = 0;
  ctx.clickBest = 1e9f;
  ctx.clickIndex = -1;
  std::vector<std::string> lines;
  {
    std::size_t pos = 0;
    while (pos <= markdown.size()) {
      std::size_t end = markdown.find('\n', pos);
      if (end == std::string::npos) end = markdown.size();
      lines.push_back(markdown.substr(pos, end - pos));
      pos = end + 1;
    }
  }
  const ImGuiStyle& style = ImGui::GetStyle();
  ImGui::PushID(idScope);
  int tableCounter = 0;

  for (std::size_t i = 0; i < lines.size();) {
    const std::string& line = lines[i];
    const std::string_view t = text::trim(line);

    if (t.empty()) {
      ++i;
      continue;
    }

    // bloque de código
    if (text::startsWith(t, "```") || text::startsWith(t, "~~~")) {
      std::vector<std::string> code;
      ++i;
      while (i < lines.size() && !(text::startsWith(text::trim(lines[i]), "```") || text::startsWith(text::trim(lines[i]), "~~~"))) code.push_back(lines[i++]);
      ++i;
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const bool useMono = fonts::mono != nullptr;
      if (useMono) ImGui::PushFont(fonts::mono, style.FontSizeBase * 0.95f);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float w = ImGui::GetContentRegionAvail().x;
      const float lh = ImGui::GetTextLineHeight();
      const float h = static_cast<float>(code.size()) * lh + 8.0f;
      dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(128, 128, 128, 40), 4.0f);
      float y = p.y + 4.0f;
      for (const auto& l : code) {
        dl->AddText(ImVec2(p.x + 8.0f, y), col(theme::palette().accent), l.c_str());
        y += lh;
      }
      ImGui::Dummy(ImVec2(w, h));
      if (useMono) ImGui::PopFont();
      ImGui::Dummy(ImVec2(0, 2));
      continue;
    }

    // encabezados
    if (t[0] == '#') {
      std::size_t n = 0;
      while (n < t.size() && t[n] == '#') ++n;
      if (n <= 6 && n < t.size() && t[n] == ' ') {
        static const float scale[] = {1.0f, 1.6f, 1.35f, 1.18f, 1.05f, 1.0f, 1.0f};
        ImGui::Dummy(ImVec2(0, n <= 2 ? 6.0f : 3.0f));
        ImGui::PushFont(nullptr, style.FontSizeBase * scale[n]);
        inlineBlock(text::trim(t.substr(n + 1)), ctx, true);
        ImGui::PopFont();
        if (n <= 2) ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 2));
        ++i;
        continue;
      }
    }

    if (isHr(t)) {
      ImGui::Separator();
      ++i;
      continue;
    }

    // tabla
    if (isTableLine(t) && i + 1 < lines.size() && isTableLine(text::trim(lines[i + 1]))) {
      std::size_t j = i;
      std::vector<std::string> block;
      while (j < lines.size() && isTableLine(text::trim(lines[j]))) block.push_back(lines[j++]);
      const auto tables = md::extractTables(block);
      i = j;
      if (!tables.empty()) {
        const auto& tb = tables[0];
        const int cols = static_cast<int>(tb.header.size());
        const std::string id = "##tbl" + std::to_string(tableCounter++);
        if (cols > 0 && ImGui::BeginTable(id.c_str(), cols,
                                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                                              ImGuiTableFlags_SizingStretchProp)) {
          for (const auto& h : tb.header) ImGui::TableSetupColumn(md::stripInline(h).c_str());
          ImGui::TableHeadersRow();
          for (const auto& row : tb.rows) {
            ImGui::TableNextRow();
            for (int c = 0; c < cols; ++c) {
              ImGui::TableSetColumnIndex(c);
              inlineBlock(row[static_cast<std::size_t>(c)], ctx);
            }
          }
          ImGui::EndTable();
        }
        ImGui::Dummy(ImVec2(0, 3));
      }
      continue;
    }

    // cita
    if (t[0] == '>') {
      std::string joined;
      while (i < lines.size() && text::startsWith(text::trim(lines[i]), ">")) {
        std::string_view q = text::trim(lines[i]).substr(1);
        joined += std::string(text::trim(q)) + " ";
        ++i;
      }
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ImGui::Indent(12.0f);
      const ImVec2 before = ImGui::GetCursorScreenPos();
      inlineBlock(joined, ctx);
      const ImVec2 after = ImGui::GetCursorScreenPos();
      ImGui::Unindent(12.0f);
      ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x + 2, before.y), ImVec2(p.x + 5, after.y), col(theme::palette().muted));
      continue;
    }

    // ficha incrustada: «![[Nombre]]» muestra la ficha enlazada en esta misma página (plegable; «Abrir» va a ella)
    {
      std::string target;
      if (isEmbedLine(t, target) && ctx.index) {
        ++i;
        const Resolution res = ctx.index->resolve(target);
        const Entity* e = res.kind == Resolution::Kind::Unique ? ctx.index->find(res.id) : nullptr;
        if (!e) {
          ImGui::TextColored(theme::palette().linkBroken, TR("No existe: %s"), target.c_str());
          continue;
        }
        // el cuerpo sin su título repetido «# Nombre»
        std::string body = e->body;
        {
          const std::size_t nl = body.find('\n');
          const std::string first(text::trim(body.substr(0, nl)));
          const std::size_t hashes = first.find_first_not_of('#');
          if (!first.empty() && first[0] == '#' && hashes != std::string::npos &&
              text::foldAscii(text::trim(std::string_view(first).substr(hashes))) == text::foldAscii(e->name))
            body = nl == std::string::npos ? std::string() : body.substr(nl + 1);
        }
        int bodyLines = 0;
        for (const char ch : body) bodyLines += ch == '\n';
        ImGui::PushID(e->id.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, theme::typeColor(e->type));
        std::string head = e->name;
        if (!e->summary.empty()) head += "  —  " + e->summary;
        const bool open = ImGui::CollapsingHeader((head + "###emb").c_str(), bodyLines <= 14 ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None);
        ImGui::PopStyleColor();
        if (ctx.openEntity) {
          const float bw = ImGui::CalcTextSize(TR("Abrir")).x + style.FramePadding.x * 2;
          ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionMax().x - bw));
          if (ImGui::SmallButton(TR("Abrir"))) ctx.openEntity(e->id);
        }
        if (open) {
          if (!text::trim(body).empty() && ctx.embedDepth < 2) {
            ImGui::Indent(10.0f);
            const int vc = ctx.visCounter;
            const float cb = ctx.clickBest;
            const int ci = ctx.clickIndex;
            const bool cw = ctx.clickWanted;
            const auto ov = ctx.inlineOverride;
            ctx.clickWanted = false;
            ctx.inlineOverride = nullptr;
            ++ctx.embedDepth;
            renderMarkdown(body, ctx, "##embedbody");
            --ctx.embedDepth;
            ctx.visCounter = vc;
            ctx.clickBest = cb;
            ctx.clickIndex = ci;
            ctx.clickWanted = cw;
            ctx.inlineOverride = ov;
            ImGui::Unindent(10.0f);
          } else if (text::trim(body).empty()) {
            ImGui::Indent(10.0f);
            ImGui::TextDisabled("%s", TR("(sin notas todavía)"));
            ImGui::Unindent(10.0f);
          }
        }
        ImGui::PopID();
        ImGui::Dummy(ImVec2(0, 3));
        continue;
      }
    }

    // imagen
    {
      std::string alt, path;
      if (isImageLine(std::string(t), alt, path) && ctx.images) {
        while (text::startsWith(path, "../")) path = path.substr(3);
        const Texture& tex = ctx.images->get(path, 1024);
        if (tex.ready()) {
          const float maxW = std::min(ImGui::GetContentRegionAvail().x, 560.0f);
          float w = static_cast<float>(tex.w), h = static_cast<float>(tex.h);
          const float s = std::min(1.0f, maxW / w);
          w *= s;
          h *= s;
          ImGui::Image(static_cast<ImTextureID>(tex.id), ImVec2(w, h));
          if (!alt.empty()) ImGui::TextDisabled("%s", alt.c_str());
        } else if (tex.failed) {
          ImGui::TextColored(theme::palette().linkBroken, TR("[imagen no encontrada: %s]"), path.c_str());
        } else {
          ImGui::TextDisabled(TR("[cargando %s…]"), path.c_str());
        }
        ++i;
        continue;
      }
    }

    // lista
    if (const ListItem li = parseListItem(line); li.ok) {
      const float indent = 8.0f + static_cast<float>(li.level) * 18.0f;
      ImGui::Indent(indent);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float lh = ImGui::GetTextLineHeight();
      if (li.ordered) {
        ImGui::GetWindowDrawList()->AddText(ImVec2(p.x, p.y), ImGui::GetColorU32(ImGuiCol_TextDisabled), li.number.c_str());
      } else {
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + 4.0f, p.y + lh * 0.5f), 2.3f, ImGui::GetColorU32(ImGuiCol_TextDisabled));
      }
      const float numW = li.ordered ? ImGui::CalcTextSize(li.number.c_str()).x + 6.0f : 14.0f;
      ImGui::Indent(numW);
      // las líneas de continuación (sangradas, sin viñeta) se unen al ítem
      std::string content = li.content;
      ++i;
      while (i < lines.size() && !lines[i].empty() && !startsSpecial(lines[i]) && lines[i][0] == ' ') {
        content += " " + std::string(text::trim(lines[i]));
        ++i;
      }
      inlineBlock(content, ctx);
      ImGui::Unindent(numW);
      ImGui::Unindent(indent);
      continue;
    }

    // párrafo
    std::string para;
    while (i < lines.size() && !startsSpecial(lines[i])) {
      std::string l(text::trim(lines[i]));
      const bool hardBreak = lines[i].size() >= 2 && lines[i].substr(lines[i].size() - 2) == "  ";
      para += l + " ";
      ++i;
      if (hardBreak) break;
    }
    if (para.empty()) {  // línea que startsSpecial() no consumió (p. ej. '#' sin espacio)
      para = std::string(t);
      ++i;
    }
    inlineBlock(para, ctx);
    ImGui::Dummy(ImVec2(0, 3));
  }
  ImGui::PopID();
}

void showLinkTooltip(const std::string& wikiTarget, const MarkdownCtx& ctx) {
  Span sp;
  sp.link = Span::Link::Wiki;
  sp.target = wikiTarget;
  if (ctx.index) sp.res = ctx.index->resolve(wikiTarget.substr(0, wikiTarget.find('#')));
  showWikiTooltip(sp, ctx);
}

void followLink(bool wiki, const std::string& target, const MarkdownCtx& ctx) {
  if (!wiki) {
    if (ctx.openUrl) ctx.openUrl(target);
    return;
  }
  if (!ctx.index) return;
  const Resolution res = ctx.index->resolve(target.substr(0, target.find('#')));
  if (res.kind == Resolution::Kind::Unique && ctx.openEntity) ctx.openEntity(res.id);
  else if (res.kind == Resolution::Kind::Ambiguous && ctx.openEntity && !res.candidates.empty()) ctx.openEntity(res.candidates.front());
  else if (res.kind == Resolution::Kind::None && ctx.createEntity) ctx.createEntity(target);
}

}  // namespace dw::ui
