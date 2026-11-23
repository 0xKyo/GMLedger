#include "ui/RichEdit.h"

#include <cmath>
#include <unordered_map>

#include "imgui_internal.h"
#include "ui/Fonts.h"
#include "ui/Theme.h"

namespace dw::ui {

using doc::Ch;
using doc::Inline;
using doc::kBold;
using doc::kCode;
using doc::kItalic;
using doc::LinkInfo;

namespace {

constexpr float kLineGap = kRichLineGap;

bool isSpace(char32_t c) { return c == U' '; }

int faceKey(std::uint8_t flags, bool forceBold) {
  if (flags & kCode) return 4;
  return ((flags & kBold) || forceBold ? 1 : 0) | ((flags & kItalic) ? 2 : 0);
}

ImFont* faceFor(int key) {
  switch (key) {
    case 1: return fonts::bold;
    case 2: return fonts::italic;
    case 3: return fonts::boldItalic;
    case 4: return fonts::mono;
    default: return nullptr;
  }
}

struct FontScope {
  bool pushed = false;
  explicit FontScope(int key) {
    if (ImFont* f = faceFor(key)) {
      ImGui::PushFont(f, ImGui::GetStyle().FontSizeBase * (key == 4 ? 0.95f : fonts::faceScale()));
      pushed = true;
    }
  }
  ~FontScope() {
    if (pushed) ImGui::PopFont();
  }
};

using Layout = RichLayout;

Layout makeLayout(const Inline& inl, float wrapW, bool forceBold) {
  Layout L;
  const std::size_t n = inl.chars.size();
  L.pos.resize(n + 1);
  L.w.resize(n);
  L.line.resize(n);
  L.lineH = ImGui::GetTextLineHeight();
  std::unordered_map<std::uint64_t, float> cache;
  auto widthOf = [&](const Ch& c) {
    const int key = faceKey(c.flags, forceBold);
    const std::uint64_t k = (static_cast<std::uint64_t>(key) << 32) | static_cast<std::uint64_t>(c.atom >= 0 ? 0xFFFFFFu : c.cp);
    if (const auto it = cache.find(k); it != cache.end()) return it->second;
    float w;
    if (c.atom >= 0) {
      w = ImGui::CalcTextSize("[img]").x;
    } else {
      std::string s;
      doc::appendUtf8(s, c.cp);
      FontScope fs(key);
      w = ImGui::CalcTextSize(s.c_str()).x;
    }
    cache[k] = w;
    return w;
  };

  float x = 0;
  int line = 0;
  L.lineFirst.push_back(0);
  std::size_t i = 0;
  while (i < n) {
    if (isSpace(inl.chars[i].cp)) {
      L.pos[i] = ImVec2(x, L.lineTop(line));
      L.w[i] = widthOf(inl.chars[i]);
      L.line[i] = line;
      x += L.w[i];
      ++i;
      continue;
    }
    std::size_t j = i;
    float ww = 0;
    while (j < n && !isSpace(inl.chars[j].cp)) ww += widthOf(inl.chars[j++]);
    if (x > 0 && x + ww > wrapW) {  // la palabra no cabe: salta de línea (el espacio previo queda al final de la anterior)
      ++line;
      x = 0;
      L.lineFirst.push_back(static_cast<int>(i));
    }
    for (std::size_t k = i; k < j; ++k) {
      L.pos[k] = ImVec2(x, L.lineTop(line));
      L.w[k] = widthOf(inl.chars[k]);
      L.line[k] = line;
      x += L.w[k];
    }
    i = j;
  }
  L.pos[n] = ImVec2(x, L.lineTop(line));
  L.lines = line + 1;
  L.lineFirst.push_back(static_cast<int>(n));
  L.height = L.lineTop(line) + L.lineH;
  return L;
}

int lineOf(const Layout& L, std::size_t c, std::size_t n) {
  return c < n ? L.line[c] : L.lines - 1;
}

// Índice de carácter más cercano a un punto (relativo al origen del editor)
std::size_t hitTest(const Layout& L, const Inline& inl, ImVec2 p) {
  const std::size_t n = inl.chars.size();
  int l = static_cast<int>(std::floor(p.y / (L.lineH + kLineGap)));
  l = std::clamp(l, 0, L.lines - 1);
  const std::size_t a = static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(l)]);
  const std::size_t b = static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(l) + 1]);
  for (std::size_t i = a; i < b; ++i)
    if (p.x < L.pos[i].x + L.w[i] * 0.5f) return i;
  std::size_t idx = b;
  if (l < L.lines - 1 && idx > 0 && idx <= n && inl.chars[idx - 1].cp == U' ') --idx;  // antes del espacio de fin de línea
  return std::min(idx, n);
}

std::size_t wordLeft(const Inline& inl, std::size_t c) {
  while (c > 0 && isSpace(inl.chars[c - 1].cp)) --c;
  while (c > 0 && !isSpace(inl.chars[c - 1].cp)) --c;
  return c;
}

std::size_t wordRight(const Inline& inl, std::size_t c) {
  const std::size_t n = inl.chars.size();
  while (c < n && !isSpace(inl.chars[c].cp)) ++c;
  while (c < n && isSpace(inl.chars[c].cp)) ++c;
  return c;
}

std::string textOf(const Inline& inl, std::size_t a, std::size_t b) {
  std::string out;
  for (std::size_t i = a; i < b && i < inl.chars.size(); ++i)
    if (inl.chars[i].atom < 0) doc::appendUtf8(out, inl.chars[i].cp);
  return out;
}

ImU32 col(const ImVec4& v) { return ImGui::ColorConvertFloat4ToU32(v); }

}  // namespace

// ------------------------------------------------------------------------------------------ geometría pública

RichLayout richMakeLayout(const Inline& inl, float wrapW, bool forceBold) { return makeLayout(inl, wrapW, forceBold); }
std::size_t richHit(const RichLayout& L, const Inline& inl, ImVec2 rel) { return hitTest(L, inl, rel); }
int richLineOf(const RichLayout& L, std::size_t caret, std::size_t n) { return lineOf(L, caret, n); }

int richCharAt(const RichLayout& L, const Inline& inl, ImVec2 rel) {
  const std::size_t n = inl.chars.size();
  if (n == 0 || rel.y < 0 || rel.y >= L.height) return -1;
  const int l = std::clamp(static_cast<int>(std::floor(rel.y / (L.lineH + kLineGap))), 0, L.lines - 1);
  const std::size_t a = static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(l)]);
  const std::size_t b = static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(l) + 1]);
  for (std::size_t i = a; i < b; ++i)
    if (rel.x >= L.pos[i].x && rel.x < L.pos[i].x + L.w[i]) return static_cast<int>(i);
  return -1;
}

std::size_t richHitOnLine(const RichLayout& L, const Inline& inl, float x, int line) {
  line = std::clamp(line, 0, L.lines - 1);
  return hitTest(L, inl, ImVec2(x, L.lineTop(line) + L.lineH * 0.5f));
}

void richWordAt(const Inline& inl, std::size_t idx, std::size_t& a, std::size_t& b) {
  const std::size_t n = inl.chars.size();
  a = b = std::min(idx, n);
  while (a > 0 && !isSpace(inl.chars[a - 1].cp)) --a;
  while (b < n && !isSpace(inl.chars[b].cp)) ++b;
}

std::size_t richWordLeft(const Inline& inl, std::size_t idx) { return wordLeft(inl, std::min(idx, inl.chars.size())); }
std::size_t richWordRight(const Inline& inl, std::size_t idx) { return wordRight(inl, std::min(idx, inl.chars.size())); }

static std::string g_preedit;  // texto en composición del IME (aún sin confirmar)
void richSetPreedit(const char* utf8) { g_preedit = utf8 ? utf8 : ""; }
const std::string& richPreedit() { return g_preedit; }

// ------------------------------------------------------------------------------------------ acciones externas

bool richToggle(RichEditState& st, std::uint8_t flag) {
  if (st.hasSelection()) {
    st.inl.toggle(st.selA(), st.selB(), flag);
    return true;
  }
  std::uint8_t base = st.pendingActive ? st.pending : st.inl.flagsFor(st.caret);
  if (flag == kCode) base = (base & kCode) ? 0 : kCode;
  else base = static_cast<std::uint8_t>((base ^ flag) & ~kCode);
  st.pending = base;
  st.pendingActive = true;
  return false;
}

bool richWrapLink(RichEditState& st) {
  if (st.hasSelection()) {
    const std::string label = textOf(st.inl, st.selA(), st.selB());
    if (label.empty()) return false;
    const std::size_t a = st.selA();
    st.inl.replaceWithLink(a, st.selB(), label, label);
    st.setCaret(a + doc::decodeUtf8(label).size());
    return true;
  }
  st.inl.insertText(st.caret, "[[", st.pendingActive ? st.pending : st.inl.flagsFor(st.caret));
  st.setCaret(st.caret + 2);
  return true;
}

void richInsertLink(RichEditState& st, const std::string& name) {
  if (st.acStart < 2 || st.acStart > st.caret) return;
  const std::size_t a = st.acStart - 2;
  st.inl.replaceWithLink(a, st.caret, name, name);
  st.setCaret(a + doc::decodeUtf8(name).size());
}

std::string richSelectionText(const RichEditState& st) { return textOf(st.inl, st.selA(), st.selB()); }

// ------------------------------------------------------------------------------------------ dibujo de un bloque

namespace {

// Selección (fondo) y texto por tramos del mismo estilo y línea. La selección [selA, selB) puede ser vacía.
void paintBlock(ImDrawList* dl, ImVec2 origin, const Layout& L, const Inline& inl, std::size_t selA, std::size_t selB, bool selNewline, bool forceBold,
                const Index* index) {
  const auto& pal = theme::palette();
  const std::size_t nn = inl.size();
  const ImU32 selCol = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);
  if (selA < selB) {
    for (int l = 0; l < L.lines; ++l) {
      const std::size_t a = std::max(selA, static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(l)]));
      const std::size_t b = std::min(selB, static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(l) + 1]));
      if (a >= b) continue;
      const float x0 = L.pos[a].x, x1 = L.pos[b - 1].x + L.w[b - 1];
      const float y = L.lineTop(l);
      dl->AddRectFilled(ImVec2(origin.x + x0, origin.y + y), ImVec2(origin.x + x1, origin.y + y + L.lineH), selCol);
    }
  }
  if (selNewline) {  // el salto de párrafo también está seleccionado: una marca del ancho de un espacio tras el último carácter
    const ImVec2 end = L.pos[nn];
    const float sp = ImGui::CalcTextSize(" ").x;
    dl->AddRectFilled(ImVec2(origin.x + end.x, origin.y + end.y), ImVec2(origin.x + end.x + sp, origin.y + end.y + L.lineH), selCol);
  }

  const float bodyAscent = ImGui::GetFontBaked()->Ascent;
  const ImU32 baseCol = ImGui::GetColorU32(ImGuiCol_Text);
  for (std::size_t i = 0; i < nn;) {
    const Ch& c0 = inl.chars[i];
    std::size_t j = i + 1;
    if (c0.atom < 0)
      while (j < nn && inl.chars[j].atom < 0 && inl.chars[j].flags == c0.flags && inl.chars[j].link == c0.link && L.line[j] == L.line[i]) ++j;
    const ImVec2 at(origin.x + L.pos[i].x, origin.y + L.pos[i].y);
    const float runW = L.pos[j - 1].x + L.w[j - 1] - L.pos[i].x;
    if (c0.atom >= 0) {
      dl->AddText(at, ImGui::GetColorU32(ImGuiCol_TextDisabled), "[img]");
      i = j;
      continue;
    }
    const int key = faceKey(c0.flags, forceBold);
    ImU32 color = baseCol;
    bool underline = false;
    if (c0.link >= 0) {
      const LinkInfo& li = inl.links[static_cast<std::size_t>(c0.link)];
      underline = true;
      if (li.kind == LinkInfo::Kind::Wiki && index) {
        const Resolution r = index->resolve(li.target.substr(0, li.target.find('#')));
        color = col(r.kind == Resolution::Kind::Unique ? pal.link : r.kind == Resolution::Kind::Ambiguous ? pal.linkAmbiguous : pal.linkBroken);
      } else {
        color = col(pal.link);
      }
    }
    if (c0.flags & kCode) {
      dl->AddRectFilled(ImVec2(at.x - 2, at.y), ImVec2(at.x + runW + 2, at.y + L.lineH), IM_COL32(128, 128, 128, 50), 3.0f);
      color = col(pal.accent);
    }
    std::string s;
    for (std::size_t k = i; k < j; ++k) doc::appendUtf8(s, inl.chars[k].cp);
    FontScope fs(key);
    const float shift = key == 0 ? 0.0f : bodyAscent - ImGui::GetFontBaked()->Ascent;
    dl->AddText(ImVec2(at.x, at.y + shift), color, s.c_str());
    if (underline) dl->AddLine(ImVec2(at.x, at.y + L.lineH - 1), ImVec2(at.x + runW, at.y + L.lineH - 1), (color & 0x00FFFFFF) | 0x99000000u, 1.0f);
    i = j;
  }
}

}  // namespace

RichGeom drawRichStatic(const Inline& inl, const RichStaticParams& p) {
  RichGeom g;
  g.origin = ImGui::GetCursorScreenPos();
  g.wrapW = p.wrapW;
  g.forceBold = p.forceBold;
  g.fontSize = ImGui::GetFontSize();
  const RichGeom* c = p.cache;
  if (c && c->valid && c->lay && c->wrapW == g.wrapW && c->fontSize == g.fontSize && c->forceBold == g.forceBold && c->lay->lineH == ImGui::GetTextLineHeight())
    g.lay = c->lay;
  else
    g.lay = std::make_shared<const RichLayout>(makeLayout(inl, p.wrapW, p.forceBold));
  g.valid = true;
  if (p.cache) *p.cache = g;
  const RichLayout& L = *g.lay;
  const ImRect bb(g.origin, ImVec2(g.origin.x + p.wrapW, g.origin.y + L.height));
  ImGui::ItemSize(bb);
  if (!ImGui::IsRectVisible(bb.Min, bb.Max)) return g;  // fuera de pantalla: solo la geometría
  ImDrawList* dl = ImGui::GetWindowDrawList();
  if (inl.empty() && p.placeholder) dl->AddText(g.origin, ImGui::GetColorU32(ImGuiCol_TextDisabled), p.placeholder);
  paintBlock(dl, g.origin, L, inl, p.selA, p.selB, p.selNewline, p.forceBold, p.index);
  return g;
}

// ------------------------------------------------------------------------------------------ widget

RichEditResult drawRichEdit(RichEditState& st, const RichEditParams& p) {
  RichEditResult res;
  ImGuiIO& io = ImGui::GetIO();
  ImGuiContext& g = *ImGui::GetCurrentContext();
  ImGuiWindow* window = ImGui::GetCurrentWindow();
  const ImGuiID id = window->GetID("##richedit");
  const auto& pal = theme::palette();
  ImDrawList* dl = ImGui::GetWindowDrawList();

  st.caret = std::min(st.caret, st.inl.size());
  st.anchor = std::min(st.anchor, st.inl.size());

  // ---- foco de teclado: el editor es el "elemento activo" de ImGui (así la navegación y los atajos no lo pisan)
  if (p.takeFocus && g.ActiveId != id) {
    ImGui::FocusWindow(window->RootWindow);
    ImGui::SetActiveID(id, window);
    ImGui::SetFocusID(id, window);
    st.blinkStart = ImGui::GetTime();
  }
  bool focused = g.ActiveId == id;

  Layout L = makeLayout(st.inl, p.wrapW, p.forceBold);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const std::size_t n = st.inl.size();
  bool changed = false;

  const auto touch = [&] { st.blinkStart = ImGui::GetTime(); };
  const auto deleteSelection = [&] {
    if (!st.hasSelection()) return;
    const std::size_t a = st.selA();
    st.inl.erase(a, st.selB());
    st.setCaret(a);
    changed = true;
  };
  const auto move = [&](std::size_t to, bool extend) {
    st.caret = std::min(to, st.inl.size());
    if (!extend) st.anchor = st.caret;
    st.prefX = -1.0f;
    st.pendingActive = false;
    touch();
  };

  // ---- ratón
  const ImRect bb(origin, ImVec2(origin.x + p.wrapW, origin.y + L.height));
  const bool hover = p.mouse && ImGui::IsMouseHoveringRect(bb.Min, bb.Max) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
  if (hover) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
  if (hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    if (g.ActiveId != id) {
      ImGui::FocusWindow(window->RootWindow);
      ImGui::SetActiveID(id, window);
      ImGui::SetFocusID(id, window);
      focused = true;
    }
    const std::size_t idx = hitTest(L, st.inl, ImVec2(io.MousePos.x - origin.x, io.MousePos.y - origin.y));
    if (io.KeyShift) {
      st.caret = idx;
    } else if (io.MouseClickedCount[0] >= 3) {
      st.anchor = 0;
      st.caret = n;
    } else if (io.MouseClickedCount[0] == 2) {  // palabra
      std::size_t a = idx, b = idx;
      while (a > 0 && !isSpace(st.inl.chars[a - 1].cp)) --a;
      while (b < n && !isSpace(st.inl.chars[b].cp)) ++b;
      st.anchor = a;
      st.caret = b;
    } else {
      st.caret = st.anchor = idx;
    }
    st.dragging = io.MouseClickedCount[0] == 1;
    st.prefX = -1.0f;
    st.pendingActive = false;
    touch();
  }
  if (st.dragging && p.mouse) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      st.caret = hitTest(L, st.inl, ImVec2(io.MousePos.x - origin.x, io.MousePos.y - origin.y));
      touch();
    } else {
      st.dragging = false;
    }
  }

  // ---- teclado
  if (focused) {
    ImGui::SetActiveIdUsingAllKeyboardKeys();
    g.WantTextInputNextFrame = 1;
    g.PlatformImeData.WantVisible = true;
    g.PlatformImeData.WantTextInput = true;
    g.PlatformImeData.InputLineHeight = L.lineH;
    g.PlatformImeData.ViewportId = window->Viewport->ID;
    const ImVec2 cpos = L.pos[std::min(st.caret, n)];
    g.PlatformImeData.InputPos = ImVec2(origin.x + cpos.x, origin.y + cpos.y);

    // texto escrito
    std::string typed;
    for (int k = 0; k < io.InputQueueCharacters.Size; ++k) {
      const char32_t c = static_cast<char32_t>(io.InputQueueCharacters[k]);
      if (c < 32 || c == 127 || (c >= 0xD800 && c <= 0xDFFF) || (c >= 0xE000 && c <= 0xF8FF)) continue;
      doc::appendUtf8(typed, c);
    }
    io.InputQueueCharacters.resize(0);
    if (!typed.empty() && !io.KeyCtrl) {
      deleteSelection();
      const std::uint8_t flags = st.pendingActive ? st.pending : st.inl.flagsFor(st.caret);
      const int link = st.pendingActive ? -1 : st.inl.linkFor(st.caret);
      st.inl.insertText(st.caret, typed, flags, link);
      st.setCaret(st.caret + doc::decodeUtf8(typed).size());
      st.pendingActive = false;
      changed = true;
      res.typedSpace = typed.back() == ' ';
      if (typed.back() == ']') {
        std::size_t c = st.caret;
        if (st.inl.completeWiki(c)) st.setCaret(c);
      }
      touch();
    }

    const bool ctrl = io.KeyCtrl, shift = io.KeyShift, alt = io.KeyAlt;
    const std::size_t caret = st.caret;
    const int curLine = lineOf(L, caret, n);

    if (ctrl && !alt && ImGui::IsKeyPressed(ImGuiKey_A, false)) res.action = RichAction::SelectAll;
    if (ctrl && !alt && ImGui::IsKeyPressed(ImGuiKey_C, false) && st.hasSelection()) {
      ImGui::SetClipboardText(richSelectionText(st).c_str());
      res.copied = true;
      res.copyInl = st.inl.slice(st.selA(), st.selB());
    }
    if (ctrl && !alt && ImGui::IsKeyPressed(ImGuiKey_X, false) && st.hasSelection()) {
      ImGui::SetClipboardText(richSelectionText(st).c_str());
      res.copied = true;
      res.copyInl = st.inl.slice(st.selA(), st.selB());
      deleteSelection();
    }
    if (ctrl && !alt && ImGui::IsKeyPressed(ImGuiKey_V, false)) {
      if (const char* clip = ImGui::GetClipboardText(); clip && *clip) {
        std::string text = richNormalizeNewlines(clip);
        if (p.clip && !p.clip->empty() && text == p.clip->plain) {
          // portapapeles interno: se pega con su formato
          if (p.clip->blocks.size() == 1 && doc::Document::isTextBlock(p.clip->blocks.front())) {
            const Inline ins = Inline::parse(doc::Document::splitPrefix(p.clip->blocks.front()).content);
            deleteSelection();
            Inline left = st.inl.slice(0, st.caret);
            const Inline right = st.inl.slice(st.caret, st.inl.size());
            left.append(ins);
            const std::size_t caretAt = left.size();
            left.append(right);
            st.inl = std::move(left);
            st.setCaret(caretAt);
            st.pendingActive = false;
            changed = true;
          } else {
            res.richPaste = true;
          }
          text.clear();
        }
        std::string norm;
        for (std::size_t i = 0; i < text.size(); ++i) {
          if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') continue;
            norm += '\n';
          } else {
            norm += text[i];
          }
        }
        while (!norm.empty() && norm.back() == '\n') norm.pop_back();
        if (norm.find('\n') != std::string::npos) {
          std::size_t s0 = 0;
          while (true) {
            const std::size_t e = norm.find('\n', s0);
            res.paste.push_back(norm.substr(s0, e == std::string::npos ? std::string::npos : e - s0));
            if (e == std::string::npos) break;
            s0 = e + 1;
          }
        } else if (!norm.empty()) {
          deleteSelection();
          st.inl.insertText(st.caret, norm, st.pendingActive ? st.pending : st.inl.flagsFor(st.caret));
          st.setCaret(st.caret + doc::decodeUtf8(norm).size());
          st.pendingActive = false;
          changed = true;
        }
      }
    }
    if (ctrl && !shift && !alt && ImGui::IsKeyPressed(ImGuiKey_B, false)) changed |= richToggle(st, kBold);
    if (ctrl && !shift && !alt && ImGui::IsKeyPressed(ImGuiKey_I, false)) changed |= richToggle(st, kItalic);

    res.extendX = origin.x + L.pos[std::min(caret, n)].x;
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
      if (st.hasSelection() && !shift) move(st.selA(), false);
      else if (shift && caret == 0) {
        res.action = RichAction::ExtendPrev;
        res.extendVertical = false;
      }
      else move(ctrl ? wordLeft(st.inl, caret) : (caret > 0 ? caret - 1 : 0), shift);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
      if (st.hasSelection() && !shift) move(st.selB(), false);
      else if (shift && caret >= n) {
        res.action = RichAction::ExtendNext;
        res.extendVertical = false;
      }
      else move(ctrl ? wordRight(st.inl, caret) : std::min(caret + 1, n), shift);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Home)) move(ctrl ? 0 : static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(curLine)]), shift);
    if (ImGui::IsKeyPressed(ImGuiKey_End)) {
      std::size_t e = ctrl ? n : static_cast<std::size_t>(L.lineFirst[static_cast<std::size_t>(curLine) + 1]);
      if (!ctrl && curLine < L.lines - 1 && e > 0 && st.inl.chars[e - 1].cp == U' ') --e;
      move(e, shift);
    }
    const bool up = ImGui::IsKeyPressed(ImGuiKey_UpArrow), down = ImGui::IsKeyPressed(ImGuiKey_DownArrow);
    if (up || down) {
      if (st.prefX < 0) st.prefX = L.pos[std::min(caret, n)].x;
      const int target = curLine + (up ? -1 : 1);
      if (target < 0 || target >= L.lines) {
        if (shift) {
          if ((up && caret == 0) || (!up && caret >= n)) {
            res.action = up ? RichAction::ExtendPrev : RichAction::ExtendNext;
            res.extendVertical = true;
          }
          else move(up ? 0 : n, true);
        } else {
          res.action = up ? RichAction::UpFromFirst : RichAction::DownFromLast;
        }
      } else {
        const float keep = st.prefX;
        const std::size_t idx = hitTest(L, st.inl, ImVec2(keep, L.lineTop(target) + L.lineH * 0.5f));
        move(idx, shift);
        st.prefX = keep;
      }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) {
      if (st.hasSelection()) {
        deleteSelection();
      } else if (caret == 0) {
        res.action = RichAction::BackspaceAtStart;
      } else {
        const std::size_t from = ctrl ? wordLeft(st.inl, caret) : caret - 1;
        st.inl.erase(from, caret);
        st.setCaret(from);
        st.pendingActive = false;
        changed = true;
      }
      touch();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete)) {
      if (st.hasSelection()) {
        deleteSelection();
      } else if (caret >= n) {
        res.action = RichAction::DeleteAtEnd;
      } else {
        st.inl.erase(caret, ctrl ? wordRight(st.inl, caret) : caret + 1);
        st.setCaret(caret);
        changed = true;
      }
      touch();
    }
    if (!ctrl && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) res.action = RichAction::Enter;
    if (ImGui::IsKeyPressed(ImGuiKey_Tab, false)) res.action = shift ? RichAction::Outdent : RichAction::Indent;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) res.action = RichAction::Escape;
  }

  // ---- autocompletado de [[
  st.acActive = false;
  if (focused && !st.hasSelection()) {
    std::size_t start = 0;
    std::string q;
    if (st.inl.wikiQuery(st.caret, start, q)) {
      st.acActive = true;
      st.acStart = start;
      st.acQuery = q;
    }
  }

  // ---- dibujo (con el layout ya al día si el texto cambió en este frame)
  if (changed) L = makeLayout(st.inl, p.wrapW, p.forceBold);
  const std::size_t nn = st.inl.size();
  const ImRect bb2(origin, ImVec2(origin.x + p.wrapW, origin.y + L.height));
  ImGui::ItemSize(bb2);
  ImGui::ItemAdd(bb2, id, nullptr, ImGuiItemFlags_NoNav | ImGuiItemFlags_NoNavDefaultFocus);

  paintBlock(dl, origin, L, st.inl, st.hasSelection() ? st.selA() : 0, st.hasSelection() ? st.selB() : 0, false, p.forceBold, p.index);
  const ImU32 baseCol = ImGui::GetColorU32(ImGuiCol_Text);

  // cursor
  if (focused && !st.hasSelection()) {
    const double t = ImGui::GetTime() - st.blinkStart;
    if (std::fmod(t, 1.1) < 0.65) {
      const ImVec2 cp = L.pos[std::min(st.caret, nn)];
      const float x = std::round(origin.x + cp.x);
      dl->AddLine(ImVec2(x, origin.y + cp.y), ImVec2(x, origin.y + cp.y + L.lineH), baseCol, 1.5f);
    }
    // composición del IME: se dibuja subrayada sobre el texto, en el cursor (el IME aún no la confirmó)
    if (!g_preedit.empty()) {
      const ImVec2 cp = L.pos[std::min(st.caret, nn)];
      const ImVec2 at(std::round(origin.x + cp.x), origin.y + cp.y);
      const ImVec2 sz = ImGui::CalcTextSize(g_preedit.c_str());
      dl->AddRectFilled(at, ImVec2(at.x + sz.x + 2, at.y + L.lineH), ImGui::GetColorU32(ImGuiCol_FrameBg));
      dl->AddText(at, baseCol, g_preedit.c_str());
      dl->AddLine(ImVec2(at.x, at.y + L.lineH - 1), ImVec2(at.x + sz.x, at.y + L.lineH - 1), baseCol, 1.0f);
    }
    // estilo pendiente (Ctrl+B sin selección): marca pequeña bajo el cursor
    if (st.pendingActive) {
      const ImVec2 cp = L.pos[std::min(st.caret, nn)];
      dl->AddText(ImVec2(origin.x + cp.x + 3, origin.y + cp.y + L.lineH), col(pal.muted),
                  ((st.pending & kBold) ? "B" : (st.pending & kItalic) ? "I" : (st.pending & kCode) ? "<>" : "·"));
    }
  }

  st.geom.valid = true;
  st.geom.origin = origin;
  st.geom.wrapW = p.wrapW;
  st.geom.forceBold = p.forceBold;
  st.geom.fontSize = ImGui::GetFontSize();
  st.geom.lay = std::make_shared<const RichLayout>(L);
  if (focused) st.activeSeen = true;
  res.changed = changed;
  res.focused = focused;
  res.lostFocus = st.activeSeen && !focused;
  return res;
}

}  // namespace dw::ui
