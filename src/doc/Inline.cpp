#include "doc/Inline.h"

#include <algorithm>
#include <cctype>

namespace dw::doc {

// ------------------------------------------------------------------------------------------ UTF-8

void appendUtf8(std::string& out, char32_t cp) {
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

namespace {

// Decodifica un punto de código en s[i]; avanza i. Los bytes inválidos se conservan como U+FFFD.
char32_t nextCp(std::string_view s, std::size_t& i) {
  const auto c = static_cast<unsigned char>(s[i]);
  auto cont = [&](std::size_t k) -> int {
    if (i + k >= s.size()) return -1;
    const auto b = static_cast<unsigned char>(s[i + k]);
    return (b & 0xC0) == 0x80 ? (b & 0x3F) : -1;
  };
  if (c < 0x80) {
    ++i;
    return c;
  }
  if ((c & 0xE0) == 0xC0) {
    const int a = cont(1);
    if (a >= 0) {
      i += 2;
      return ((c & 0x1Fu) << 6) | static_cast<char32_t>(a);
    }
  } else if ((c & 0xF0) == 0xE0) {
    const int a = cont(1), b = cont(2);
    if (a >= 0 && b >= 0) {
      i += 3;
      return ((c & 0x0Fu) << 12) | (static_cast<char32_t>(a) << 6) | static_cast<char32_t>(b);
    }
  } else if ((c & 0xF8) == 0xF0) {
    const int a = cont(1), b = cont(2), d = cont(3);
    if (a >= 0 && b >= 0 && d >= 0) {
      i += 4;
      return ((c & 0x07u) << 18) | (static_cast<char32_t>(a) << 12) | (static_cast<char32_t>(b) << 6) | static_cast<char32_t>(d);
    }
  }
  ++i;
  return 0xFFFD;
}

bool isAlnumAscii(char32_t c) { return c < 128 && std::isalnum(static_cast<int>(c)); }
bool isSpaceAscii(char32_t c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

}  // namespace

std::u32string decodeUtf8(std::string_view s) {
  std::u32string out;
  for (std::size_t i = 0; i < s.size();) out += nextCp(s, i);
  return out;
}

std::string encodeUtf8(std::u32string_view s) {
  std::string out;
  for (const char32_t c : s) appendUtf8(out, c);
  return out;
}

// ------------------------------------------------------------------------------------------ parse

int Inline::addLink(LinkInfo::Kind kind, std::string target) {
  links.push_back({kind, std::move(target)});
  return static_cast<int>(links.size()) - 1;
}

Inline Inline::parse(std::string_view s) {
  Inline out;
  std::uint8_t cur = 0;  // negrita/cursiva activas
  auto push = [&](char32_t cp, std::uint8_t flags, int link = -1, int atom = -1) { out.chars.push_back({cp, flags, link, atom}); };
  auto pushText = [&](std::string_view t, std::uint8_t flags, int link) {
    for (std::size_t k = 0; k < t.size();) push(nextCp(t, k), flags, link);
  };
  auto trim = [](std::string_view t) {
    while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.remove_prefix(1);
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.remove_suffix(1);
    return t;
  };

  for (std::size_t i = 0; i < s.size();) {
    const char c = s[i];
    const char next = i + 1 < s.size() ? s[i + 1] : '\0';
    if (c == '\\' && i + 1 < s.size()) {  // escape: el siguiente carácter es literal
      ++i;
      push(nextCp(s, i), cur);
    } else if (c == '[' && next == '[') {
      const std::size_t close = s.find("]]", i + 2);
      const std::string_view inner = close == std::string_view::npos ? std::string_view{} : s.substr(i + 2, close - i - 2);
      if (close == std::string_view::npos || inner.empty() || inner.size() > 200) {
        push('[', cur);
        ++i;
        continue;
      }
      const std::size_t bar = inner.find('|');
      const std::string_view target = trim(bar == std::string_view::npos ? inner : inner.substr(0, bar));
      std::string_view label;
      if (bar != std::string_view::npos) {
        label = trim(inner.substr(bar + 1));
      } else {
        const std::size_t hash = target.find('#');
        label = hash == std::string_view::npos ? target : target.substr(0, hash);
      }
      if (target.empty()) {
        push('[', cur);
        ++i;
        continue;
      }
      const int li = out.addLink(LinkInfo::Kind::Wiki, std::string(target));
      pushText(label.empty() ? target : label, cur, li);
      i = close + 2;
    } else if (c == '!' && next == '[') {
      const std::size_t mid = s.find("](", i + 2);
      const std::size_t end = mid == std::string_view::npos ? mid : s.find(')', mid + 2);
      if (end != std::string_view::npos) {
        out.atoms.emplace_back(s.substr(i, end + 1 - i));
        push(kAtomCp, cur, -1, static_cast<int>(out.atoms.size()) - 1);
        i = end + 1;
      } else {
        push('!', cur);
        ++i;
      }
    } else if (c == '[') {
      const std::size_t mid = s.find("](", i + 1);
      const std::size_t end = mid == std::string_view::npos ? mid : s.find(')', mid + 2);
      if (end != std::string_view::npos) {
        const int li = out.addLink(LinkInfo::Kind::Url, std::string(s.substr(mid + 2, end - mid - 2)));
        pushText(s.substr(i + 1, mid - i - 1), cur, li);
        i = end + 1;
      } else {
        push('[', cur);
        ++i;
      }
    } else if (c == '*' && next == '*') {
      cur ^= kBold;
      i += 2;
    } else if (c == '*' || (c == '_' && (i == 0 || !isAlnumAscii(static_cast<unsigned char>(s[i - 1]))) && i + 1 < s.size() &&
                           !isSpaceAscii(static_cast<unsigned char>(next)))) {
      cur ^= kItalic;
      ++i;
    } else if (c == '`') {
      const std::size_t close = s.find('`', i + 1);
      if (close == std::string_view::npos) {
        push('`', cur);
        ++i;
      } else {
        pushText(s.substr(i + 1, close - i - 1), kCode, -1);
        i = close + 1;
      }
    } else {
      push(nextCp(s, i), cur);
    }
  }
  return out;
}

// ------------------------------------------------------------------------------------------ serialize

namespace {

// ¿Este texto, al principio de un bloque, se leería como estructura (título, lista, cita, tabla, código)?
bool looksLikeBlockStart(std::string_view t) {
  if (t.empty()) return false;
  const char c = t[0];
  if (c == '#') {
    std::size_t n = 0;
    while (n < t.size() && t[n] == '#') ++n;
    return n <= 6 && n < t.size() && t[n] == ' ';
  }
  if (c == '>' || c == '|') return true;
  if (c == '-' || c == '+' || c == '=') return t.size() >= 2 && (t[1] == ' ' || t.substr(0, 3) == "---" || t.substr(0, 3) == "===");
  if (t.substr(0, 3) == "```" || t.substr(0, 3) == "~~~") return true;
  if (std::isdigit(static_cast<unsigned char>(c))) {
    std::size_t n = 0;
    while (n < t.size() && std::isdigit(static_cast<unsigned char>(t[n]))) ++n;
    return n + 1 < t.size() && (t[n] == '.' || t[n] == ')') && t[n + 1] == ' ';
  }
  return false;
}

}  // namespace

std::string Inline::serialize(bool escapeBlockStart) const {
  const std::size_t n = chars.size();
  std::string out;
  bool bold = false, italic = false;  // marcadores abiertos

  // Negrita y cursiva son interruptores independientes: en cada cambio se emite solo la diferencia, siempre en el orden
  // "**" y luego "*" (así "***" se lee siempre como negrita + cursiva y nunca hay marcadores ambiguos).
  auto closeEmphasis = [&]() {
    if (!bold && !italic) return;
    std::size_t k = out.size();
    while (k > 0 && out[k - 1] == ' ') --k;  // los espacios finales quedan fuera de los marcadores
    const std::string trailing = out.substr(k);
    out.resize(k);
    if (bold) out += "**";
    if (italic) out += '*';
    out += trailing;
    bold = italic = false;
  };

  std::size_t i = 0;
  while (i < n) {
    const Ch& first = chars[i];
    std::size_t j = i + 1;
    if (first.atom < 0)
      while (j < n && chars[j].atom < 0 && chars[j].flags == first.flags && chars[j].link == first.link) ++j;

    const bool isCode = (first.flags & kCode) != 0 && first.atom < 0 && first.link < 0;
    const bool wantBold = !isCode && (first.flags & kBold) != 0;
    const bool wantItalic = !isCode && (first.flags & kItalic) != 0;
    if (wantBold != bold || wantItalic != italic) {
      const bool closeB = bold && !wantBold, closeI = italic && !wantItalic;
      const bool openB = !bold && wantBold, openI = !italic && wantItalic;
      if (closeB || closeI) {
        std::size_t k = out.size();
        while (k > 0 && out[k - 1] == ' ') --k;  // los espacios finales quedan fuera de los marcadores
        const std::string trailing = out.substr(k);
        out.resize(k);
        if (closeB) out += "**";
        if (closeI) out += '*';
        out += trailing;
        if (closeB) bold = false;
        if (closeI) italic = false;
      }
      if (openB || openI) {
        // los espacios iniciales del tramo quedan fuera de los marcadores
        if (first.atom < 0 && first.link < 0 && !isCode) {
          while (i < j && chars[i].cp == ' ') {
            out += ' ';
            ++i;
          }
          if (i == j) continue;  // todo espacios: no se abre nada
        }
        if (openB) out += "**";
        if (openI) out += '*';
        if (openB) bold = true;
        if (openI) italic = true;
      }
    }

    if (first.atom >= 0) {
      out += atoms[static_cast<std::size_t>(first.atom)];
    } else if (isCode) {
      out += '`';  // el contenido de un tramo de código va entre acentos graves (no admite acentos graves dentro)
      for (std::size_t k = i; k < j; ++k) appendUtf8(out, chars[k].cp == '`' ? U'\'' : chars[k].cp);
      out += '`';
    } else if (first.link >= 0) {
      std::string label;
      for (std::size_t k = i; k < j; ++k) appendUtf8(label, chars[k].cp);
      const LinkInfo& li = links[static_cast<std::size_t>(first.link)];
      if (li.kind == LinkInfo::Kind::Wiki) {
        const std::size_t hash = li.target.find('#');
        const std::string base = hash == std::string::npos ? li.target : li.target.substr(0, hash);
        out += "[[" + li.target;
        if (label != base) out += "|" + label;
        out += "]]";
      } else {
        out += "[" + label + "](" + li.target + ")";
      }
    } else {
      for (std::size_t k = i; k < j; ++k) {
        const char32_t cp = chars[k].cp;
        const char32_t prev = k > 0 ? chars[k - 1].cp : 0;
        const char32_t nxt = k + 1 < n ? chars[k + 1].cp : 0;
        if (cp == '\\' || cp == '*' || cp == '`') {
          out += '\\';
          appendUtf8(out, cp);
        } else if (cp == '[') {
          // solo hace falta escapar si formaría un enlace: "[[" o "[texto](…)"
          bool formsLink = nxt == '[';
          for (std::size_t m = k + 1; !formsLink && m + 1 < n && m < k + 220; ++m)
            if (chars[m].cp == ']' && chars[m + 1].cp == '(') formsLink = true;
          if (formsLink) out += '\\';
          out += '[';
        } else if (cp == '_' && (k == 0 || !isAlnumAscii(prev)) && nxt != 0 && !isSpaceAscii(nxt)) {
          out += "\\_";
        } else if (cp == '\n') {
          out += ' ';
        } else {
          appendUtf8(out, cp);
        }
      }
    }
    i = j;
  }
  closeEmphasis();

  if (escapeBlockStart && looksLikeBlockStart(out)) out.insert(out.begin(), '\\');
  return out;
}

std::string Inline::plain() const {
  std::string out;
  for (const auto& c : chars) appendUtf8(out, c.cp);
  return out;
}

// ------------------------------------------------------------------------------------------ edición

void Inline::insertText(std::size_t pos, std::string_view utf8, std::uint8_t flags, int link) {
  pos = std::min(pos, chars.size());
  std::vector<Ch> add;
  for (std::size_t i = 0; i < utf8.size();) {
    const char32_t cp = nextCp(utf8, i);
    add.push_back({cp == '\n' || cp == '\r' ? U' ' : cp, flags, link, -1});
  }
  chars.insert(chars.begin() + static_cast<std::ptrdiff_t>(pos), add.begin(), add.end());
}

void Inline::erase(std::size_t a, std::size_t b) {
  if (a > b) std::swap(a, b);
  a = std::min(a, chars.size());
  b = std::min(b, chars.size());
  chars.erase(chars.begin() + static_cast<std::ptrdiff_t>(a), chars.begin() + static_cast<std::ptrdiff_t>(b));
}

bool Inline::allHave(std::size_t a, std::size_t b, std::uint8_t flag) const {
  if (a > b) std::swap(a, b);
  b = std::min(b, chars.size());
  if (a >= b) return false;
  for (std::size_t i = a; i < b; ++i)
    if (!(chars[i].flags & flag) && chars[i].cp != ' ') return false;  // los espacios no cuentan
  return true;
}

void Inline::toggle(std::size_t a, std::size_t b, std::uint8_t flag) {
  if (a > b) std::swap(a, b);
  b = std::min(b, chars.size());
  if (a >= b) return;
  const bool remove = allHave(a, b, flag);
  for (std::size_t i = a; i < b; ++i) {
    if (flag == kCode) {  // el código no se mezcla con negrita/cursiva
      chars[i].flags = remove ? 0 : kCode;
    } else if (remove) {
      chars[i].flags &= static_cast<std::uint8_t>(~flag);
    } else if (!(chars[i].flags & kCode)) {
      chars[i].flags |= flag;
    }
  }
}

void Inline::applyFlag(std::size_t a, std::size_t b, std::uint8_t flag, bool on) {
  if (a > b) std::swap(a, b);
  b = std::min(b, chars.size());
  for (std::size_t i = a; i < b; ++i) {
    if (flag == kCode) {
      chars[i].flags = on ? kCode : 0;
    } else if (!on) {
      chars[i].flags &= static_cast<std::uint8_t>(~flag);
    } else if (!(chars[i].flags & kCode)) {
      chars[i].flags |= flag;
    }
  }
}

Inline Inline::slice(std::size_t a, std::size_t b) const {
  if (a > b) std::swap(a, b);
  b = std::min(b, chars.size());
  a = std::min(a, b);
  Inline out;
  out.links = links;
  out.atoms = atoms;
  out.chars.assign(chars.begin() + static_cast<std::ptrdiff_t>(a), chars.begin() + static_cast<std::ptrdiff_t>(b));
  return out;
}

void Inline::append(const Inline& other) {
  const int linkBase = static_cast<int>(links.size());
  const int atomBase = static_cast<int>(atoms.size());
  links.insert(links.end(), other.links.begin(), other.links.end());
  atoms.insert(atoms.end(), other.atoms.begin(), other.atoms.end());
  for (Ch c : other.chars) {
    if (c.link >= 0) c.link += linkBase;
    if (c.atom >= 0) c.atom += atomBase;
    chars.push_back(c);
  }
}

std::uint8_t Inline::flagsFor(std::size_t pos) const {
  if (chars.empty()) return 0;
  pos = std::min(pos, chars.size());
  const Ch* before = pos > 0 ? &chars[pos - 1] : nullptr;
  const Ch* after = pos < chars.size() ? &chars[pos] : nullptr;
  std::uint8_t f = before ? before->flags : after->flags;
  if (f & kCode) {  // el código solo continúa si el carácter siguiente también es código ("dentro" del tramo)
    if (!(before && after && (after->flags & kCode))) f &= static_cast<std::uint8_t>(~kCode);
  }
  return f;
}

int Inline::linkFor(std::size_t pos) const {
  if (pos == 0 || pos >= chars.size()) return -1;
  return chars[pos - 1].link >= 0 && chars[pos - 1].link == chars[pos].link ? chars[pos].link : -1;
}

std::size_t Inline::indexForNonSpace(std::size_t k) const {
  std::size_t count = 0;
  for (std::size_t i = 0; i < chars.size(); ++i) {
    if (chars[i].cp == ' ') continue;
    if (count == k) return i;
    ++count;
  }
  return chars.size();
}

void Inline::replaceWithLink(std::size_t a, std::size_t b, std::string_view label, std::string target, LinkInfo::Kind kind) {
  if (a > b) std::swap(a, b);
  a = std::min(a, chars.size());
  b = std::min(b, chars.size());
  const std::uint8_t flags = a < b ? static_cast<std::uint8_t>(chars[a].flags & ~kCode) : flagsFor(a);
  const int li = addLink(kind, std::move(target));
  erase(a, b);
  insertText(a, label, flags & static_cast<std::uint8_t>(~kCode), li);
}

bool Inline::completeWiki(std::size_t& caret) {
  if (caret < 5 || caret > chars.size()) return false;
  if (chars[caret - 1].cp != ']' || chars[caret - 2].cp != ']') return false;
  // busca el "[[" anterior en la misma "línea"
  for (std::size_t i = caret - 2; i-- > 0;) {
    if (chars[i].cp == '[' && i + 1 < caret && chars[i + 1].cp == '[') {
      if (caret - 2 <= i + 2) return false;  // "[[]]" vacío
      std::string label;
      for (std::size_t k = i + 2; k < caret - 2; ++k) {
        if (chars[k].link >= 0 || chars[k].atom >= 0) return false;
        appendUtf8(label, chars[k].cp);
      }
      const std::size_t hash = label.find('#');
      const std::string name = hash == std::string::npos ? label : label.substr(0, hash);
      const std::size_t bar = name.find('|');
      std::string target = bar == std::string::npos ? label : label.substr(0, bar);
      std::string shown = bar == std::string::npos ? name : label.substr(bar + 1);
      replaceWithLink(i, caret, shown, target);
      caret = i + decodeUtf8(shown).size();
      return true;
    }
    if (chars[i].cp == ']') return false;
  }
  return false;
}

bool Inline::wikiQuery(std::size_t caret, std::size_t& start, std::string& query) const {
  caret = std::min(caret, chars.size());
  for (std::size_t i = caret; i-- > 1;) {
    const char32_t c = chars[i].cp;
    if (c == ']' || c == '|') return false;
    if (c == '[' && chars[i - 1].cp == '[' && chars[i].link < 0 && chars[i - 1].link < 0) {
      start = i + 1;
      query.clear();
      for (std::size_t k = start; k < caret; ++k) appendUtf8(query, chars[k].cp);
      return true;
    }
  }
  return false;
}

bool Inline::operator==(const Inline& o) const {
  if (chars.size() != o.chars.size()) return false;
  for (std::size_t i = 0; i < chars.size(); ++i) {
    const Ch& a = chars[i];
    const Ch& b = o.chars[i];
    if (a.cp != b.cp || a.flags != b.flags) return false;
    if ((a.link < 0) != (b.link < 0) || (a.atom < 0) != (b.atom < 0)) return false;
    if (a.link >= 0 && !(links[static_cast<std::size_t>(a.link)] == o.links[static_cast<std::size_t>(b.link)])) return false;
    if (a.atom >= 0 && atoms[static_cast<std::size_t>(a.atom)] != o.atoms[static_cast<std::size_t>(b.atom)]) return false;
  }
  return true;
}

}  // namespace dw::doc
