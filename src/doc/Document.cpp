#include "doc/Document.h"

#include <algorithm>
#include <cctype>

namespace dw::doc {

namespace {

std::vector<std::string> splitLines(std::string_view text) {
  std::vector<std::string> out;
  std::size_t pos = 0;
  while (true) {
    const std::size_t nl = text.find('\n', pos);
    if (nl == std::string_view::npos) {
      out.emplace_back(text.substr(pos));
      break;
    }
    out.emplace_back(text.substr(pos, nl - pos));
    pos = nl + 1;
  }
  return out;
}

bool isBlankLine(const std::string& s) {
  for (const char c : s)
    if (c != ' ' && c != '\t' && c != '\r') return false;
  return true;
}

std::string_view trimView(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}

bool startsWith(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr(0, p.size()) == p; }

bool isFenceLine(const std::string& l) {
  const auto t = trimView(l);
  return startsWith(t, "```") || startsWith(t, "~~~");
}

int headingLevel(const std::string& l) {
  std::size_t n = 0;
  while (n < l.size() && l[n] == '#') ++n;
  if (n >= 1 && n <= 6 && n < l.size() && l[n] == ' ') return static_cast<int>(n);
  return 0;
}

bool isRule(const std::string& l) {
  const auto t = trimView(l);
  if (t.size() < 3) return false;
  const char c = t[0];
  if (c != '-' && c != '*' && c != '_') return false;
  for (const char x : t)
    if (x != c && x != ' ') return false;
  return true;
}

bool isTableLine(const std::string& l) {
  const auto t = trimView(l);
  return t.size() >= 2 && t.front() == '|' && t.back() == '|';
}

bool isQuoteLine(const std::string& l) {
  const auto t = trimView(l);
  return !t.empty() && t[0] == '>';
}

bool isImageLine(const std::string& l) {
  const auto t = trimView(l);
  if (t.size() < 5 || t[0] != '!' || t[1] != '[' || t.back() != ')') return false;
  return t.find("](") != std::string_view::npos;
}

struct ListInfo {
  bool ok = false;
  int indentSpaces = 0;
  bool ordered = false;
  std::size_t markerEnd = 0;  // índice del primer carácter del contenido
};

ListInfo parseList(const std::string& line) {
  ListInfo li;
  std::size_t i = 0;
  int spaces = 0;
  while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) {
    spaces += line[i] == '\t' ? 4 : 1;
    ++i;
  }
  if (i + 1 < line.size() && (line[i] == '-' || line[i] == '*' || line[i] == '+') && line[i + 1] == ' ') {
    if (isRule(line)) return li;
    li.ok = true;
    li.markerEnd = i + 2;
  } else {
    std::size_t j = i;
    while (j < line.size() && std::isdigit(static_cast<unsigned char>(line[j]))) ++j;
    if (j > i && j + 1 < line.size() && (line[j] == '.' || line[j] == ')') && line[j + 1] == ' ') {
      li.ok = true;
      li.ordered = true;
      li.markerEnd = j + 2;
    }
  }
  li.indentSpaces = spaces;
  return li;
}

bool startsSpecial(const std::string& l) {
  if (isBlankLine(l)) return true;
  if (headingLevel(l) > 0 || isRule(l) || isQuoteLine(l) || isTableLine(l) || isFenceLine(l) || isImageLine(l)) return true;
  return parseList(l).ok;
}

void classify(Block& b) {
  const auto lines = splitLines(b.raw);
  const std::string& first = lines.empty() ? b.raw : lines.front();
  b.level = 0;
  b.ordered = false;
  if (b.raw.empty()) {
    b.type = BlockType::Paragraph;
  } else if (isFenceLine(first)) {
    b.type = BlockType::Code;
  } else if (const int h = headingLevel(first); h > 0 && lines.size() == 1) {
    b.type = BlockType::Heading;
    b.level = h;
  } else if (isRule(first) && lines.size() == 1) {
    b.type = BlockType::Rule;
  } else if (isTableLine(first) && lines.size() >= 2) {
    b.type = BlockType::Table;
  } else if (isQuoteLine(first)) {
    b.type = BlockType::Quote;
  } else if (const ListInfo li = parseList(first); li.ok) {
    b.type = BlockType::ListItem;
    b.ordered = li.ordered;
    b.level = li.indentSpaces / 2;
  } else if (isImageLine(first) && lines.size() == 1) {
    b.type = BlockType::Image;
  } else {
    b.type = BlockType::Paragraph;
  }
}

std::string join(const std::vector<std::string>& lines, std::size_t a, std::size_t b) {
  std::string out;
  for (std::size_t i = a; i < b; ++i) {
    if (i > a) out += '\n';
    out += lines[i];
  }
  return out;
}

}  // namespace

const char* blockTypeName(BlockType t) {
  switch (t) {
    case BlockType::Paragraph: return "Párrafo";
    case BlockType::Heading: return "Título";
    case BlockType::ListItem: return "Lista";
    case BlockType::Quote: return "Cita";
    case BlockType::Code: return "Código";
    case BlockType::Table: return "Tabla";
    case BlockType::Image: return "Imagen";
    case BlockType::Rule: return "Línea";
  }
  return "";
}

// ------------------------------------------------------------------------------------------ parse / serialize

Document Document::parse(std::string_view markdown) {
  Document d;
  const auto lines = splitLines(markdown);
  std::size_t i = 0;
  while (i < lines.size() && isBlankLine(lines[i])) {
    d.prefix += lines[i] + "\n";
    ++i;
  }
  // Si todo el texto era "blanco", el prefijo lleva los saltos y no hay bloques; el último renglón no lleva "\n"
  if (i >= lines.size()) {
    d.prefix.clear();
    d.prefix = std::string(markdown);
    return d;
  }

  while (i < lines.size()) {
    // empieza un bloque en lines[i] (no blanca)
    std::size_t j = i + 1;
    const std::string& first = lines[i];
    if (isFenceLine(first)) {
      while (j < lines.size() && !isFenceLine(lines[j])) ++j;
      if (j < lines.size()) ++j;  // incluye el cierre
    } else if (headingLevel(first) > 0 || isRule(first) || isImageLine(first)) {
      // una sola línea
    } else if (isTableLine(first) && j < lines.size() && isTableLine(lines[j])) {
      while (j < lines.size() && isTableLine(lines[j])) ++j;
    } else if (isQuoteLine(first)) {
      while (j < lines.size() && isQuoteLine(lines[j])) ++j;
    } else if (parseList(first).ok) {
      // continuaciones sangradas
      while (j < lines.size() && !isBlankLine(lines[j]) && !startsSpecial(lines[j]) && (lines[j][0] == ' ' || lines[j][0] == '\t')) ++j;
    } else {
      while (j < lines.size() && !startsSpecial(lines[j])) ++j;
    }
    Block b;
    b.raw = join(lines, i, j);
    b.uid = d.newUid();
    classify(b);

    // separador hasta el siguiente bloque (o el final)
    std::size_t k = j;
    while (k < lines.size() && isBlankLine(lines[k])) ++k;
    if (k < lines.size()) {
      b.sep = "\n";  // el salto que termina la última línea del bloque + cada línea en blanco con su salto
      for (std::size_t m = j; m < k; ++m) b.sep += lines[m] + "\n";
    } else {
      b.sep.clear();  // final del documento: solo lo que sobra tras el último bloque
      for (std::size_t m = j; m < k; ++m) b.sep += "\n" + lines[m];
    }
    d.blocks.push_back(std::move(b));
    i = k;
  }
  return d;
}

std::string Document::serialize() const {
  std::string out = prefix;
  for (const auto& b : blocks) {
    out += b.raw;
    out += b.sep;
  }
  return out;
}

// ------------------------------------------------------------------------------------------ contenido por tipo

std::string Document::contentOf(const Block& b) {
  const auto lines = splitLines(b.raw);
  switch (b.type) {
    case BlockType::Heading: return b.raw.size() > static_cast<std::size_t>(b.level) + 1 ? b.raw.substr(static_cast<std::size_t>(b.level) + 1) : std::string{};
    case BlockType::ListItem: {
      std::string out;
      for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i == 0) {
          const ListInfo li = parseList(lines[0]);
          out = li.ok ? lines[0].substr(li.markerEnd) : lines[0];
        } else {
          out += "\n" + std::string(trimView(lines[i]));
        }
      }
      return out;
    }
    case BlockType::Quote: {
      std::string out;
      for (std::size_t i = 0; i < lines.size(); ++i) {
        std::string_view t = trimView(lines[i]);
        if (!t.empty() && t[0] == '>') t.remove_prefix(1);
        if (!t.empty() && t[0] == ' ') t.remove_prefix(1);
        if (i) out += '\n';
        out += std::string(t);
      }
      return out;
    }
    case BlockType::Code: {
      if (lines.size() < 2) return {};
      std::size_t end = lines.size();
      if (end > 1 && isFenceLine(lines.back())) --end;
      return join(lines, 1, end);
    }
    default: return b.raw;
  }
}

std::size_t Document::prefixLength(const Block& b) {
  const auto nl = b.raw.find('\n');
  const std::string first = nl == std::string::npos ? b.raw : b.raw.substr(0, nl);
  switch (b.type) {
    case BlockType::Heading: return std::min(first.size(), static_cast<std::size_t>(b.level) + 1);
    case BlockType::ListItem: {
      const ListInfo li = parseList(first);
      return li.ok ? li.markerEnd : 0;
    }
    case BlockType::Quote: {
      std::size_t i = 0;
      while (i < first.size() && (first[i] == ' ' || first[i] == '\t')) ++i;
      if (i < first.size() && first[i] == '>') ++i;
      if (i < first.size() && first[i] == ' ') ++i;
      return i;
    }
    default: return 0;
  }
}

namespace {

std::size_t cpLen(unsigned char c) { return c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1; }

struct SrcChar {
  char c;
  std::size_t off;
};

}  // namespace

std::vector<std::size_t> Document::visibleMap(const Block& b) {
  std::vector<std::size_t> out;
  if (b.type == BlockType::Code || b.type == BlockType::Table || b.type == BlockType::Image || b.type == BlockType::Rule) return out;

  // texto contenido, sin prefijos de bloque, con las líneas unidas por un espacio (igual que el renderizador)
  std::vector<SrcChar> s;
  const auto lines = splitLines(b.raw);
  std::size_t lineOff = 0;
  for (std::size_t li = 0; li < lines.size(); ++li) {
    const std::string& line = lines[li];
    std::size_t start = 0;
    if (li == 0) {
      start = std::min(prefixLength(b), line.size());
    } else if (b.type == BlockType::Quote) {
      while (start < line.size() && (line[start] == ' ' || line[start] == '\t')) ++start;
      if (start < line.size() && line[start] == '>') ++start;
      if (start < line.size() && line[start] == ' ') ++start;
    }
    for (std::size_t k = start; k < line.size(); ++k) s.push_back({line[k], lineOff + k});
    if (li + 1 < lines.size()) s.push_back({' ', static_cast<std::size_t>(-1)});
    lineOff += line.size() + 1;
  }

  const std::size_t n = s.size();
  auto emitCp = [&](std::size_t i) {
    if (s[i].c != ' ') out.push_back(s[i].off);
  };
  auto emitRange = [&](std::size_t a, std::size_t z) {
    for (std::size_t i = a; i < z && i < n;) {
      emitCp(i);
      i += cpLen(static_cast<unsigned char>(s[i].c));
    }
  };
  auto findSeq = [&](std::size_t from, char a, char b2) -> std::size_t {
    for (std::size_t i = from; i + 1 < n; ++i)
      if (s[i].c == a && s[i + 1].c == b2) return i;
    return n;
  };
  auto findChar = [&](std::size_t from, char ch) -> std::size_t {
    for (std::size_t i = from; i < n; ++i)
      if (s[i].c == ch) return i;
    return n;
  };

  for (std::size_t i = 0; i < n;) {
    const char c = s[i].c;
    const char next = i + 1 < n ? s[i + 1].c : '\0';
    if (c == '\\' && i + 1 < n) {  // escape: el siguiente carácter es literal
      ++i;
      emitCp(i);
      i += cpLen(static_cast<unsigned char>(s[i].c));
    } else if (c == '[' && next == '[') {
      const std::size_t close = findSeq(i + 2, ']', ']');
      if (close >= n) {
        emitCp(i);
        ++i;
        continue;
      }
      std::size_t bar = n;
      for (std::size_t k = i + 2; k < close; ++k)
        if (s[k].c == '|') {
          bar = k;
          break;
        }
      if (bar < n) {
        emitRange(bar + 1, close);
      } else {
        std::size_t end = close;
        for (std::size_t k = i + 2; k < close; ++k)
          if (s[k].c == '#') {
            end = k;
            break;
          }
        emitRange(i + 2, end);
      }
      i = close + 2;
    } else if (c == '!' && next == '[') {
      const std::size_t mid = findSeq(i + 2, ']', '(');
      const std::size_t end = mid < n ? findChar(mid + 2, ')') : n;
      if (end < n) {  // el renderizador lo reemplaza por "[imagen: alt]"
        std::size_t count = 0;
        for (std::size_t k = i + 2; k < mid; ++k)
          if (s[k].c != ' ') ++count;
        count += 8 + 1;  // "[imagen:" y "]" (sin el espacio)
        for (std::size_t k = 0; k < count; ++k) out.push_back(s[i].off);
        i = end + 1;
      } else {
        emitCp(i);
        ++i;
      }
    } else if (c == '[') {
      const std::size_t mid = findSeq(i + 1, ']', '(');
      const std::size_t end = mid < n ? findChar(mid + 2, ')') : n;
      if (end < n) {
        emitRange(i + 1, mid);
        i = end + 1;
      } else {
        emitCp(i);
        ++i;
      }
    } else if (c == '*' && next == '*') {
      i += 2;
    } else if (c == '*' || (c == '_' && (i == 0 || !std::isalnum(static_cast<unsigned char>(s[i - 1].c))) && i + 1 < n &&
                           !std::isspace(static_cast<unsigned char>(next)))) {
      ++i;
    } else if (c == '`') {
      const std::size_t close = findChar(i + 1, '`');
      if (close >= n) {
        emitCp(i);
        ++i;
      } else {
        emitRange(i + 1, close);
        i = close + 1;
      }
    } else {
      emitCp(i);
      i += cpLen(static_cast<unsigned char>(c));
    }
  }
  return out;
}

std::size_t Document::caretForVisible(const Block& b, std::size_t k) {
  if (b.type == BlockType::Code || b.type == BlockType::Table || b.type == BlockType::Image || b.type == BlockType::Rule) return b.raw.size();
  const auto m = visibleMap(b);
  if (m.empty() || k == 0) return std::min(prefixLength(b), b.raw.size());
  if (k >= m.size()) {
    const std::size_t last = m.back();
    return std::min(b.raw.size(), last + (last < b.raw.size() ? cpLen(static_cast<unsigned char>(b.raw[last])) : 0));
  }
  return m[k];
}

// ------------------------------------------------------------------------------------------ prefijo + contenido

Document::SplitBlock Document::splitPrefix(const Block& b) {
  SplitBlock out;
  const auto lines = splitLines(b.raw);
  auto trimLeft = [](std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    return std::string(s);
  };
  auto trimBoth = [](std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return std::string(s);
  };
  if (lines.empty()) return out;
  const std::size_t pre = std::min(prefixLength(b), lines[0].size());
  switch (b.type) {
    case BlockType::Heading:
      out.prefix = lines[0].substr(0, pre);
      out.content = trimBoth(lines[0].substr(pre));
      return out;
    case BlockType::Quote: out.prefix = "> "; break;
    case BlockType::ListItem: out.prefix = lines[0].substr(0, pre); break;
    default: break;
  }
  for (std::size_t i = 0; i < lines.size(); ++i) {
    std::string part;
    if (i == 0) {
      part = b.type == BlockType::Paragraph ? trimBoth(lines[0]) : trimBoth(lines[0].substr(pre));
    } else if (b.type == BlockType::Quote) {
      std::string_view t = lines[i];
      while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.remove_prefix(1);
      if (!t.empty() && t.front() == '>') t.remove_prefix(1);
      part = trimBoth(t);
    } else {
      part = trimBoth(lines[i]);
    }
    if (part.empty()) continue;
    if (!out.content.empty()) out.content += ' ';
    out.content += part;
  }
  (void)trimLeft;
  return out;
}

std::string Document::nextListPrefix(const Block& b) {
  const auto lines = splitLines(b.raw);
  if (lines.empty()) return "- ";
  const ListInfo li = parseList(lines[0]);
  if (!li.ok) return "- ";
  std::string marker = lines[0].substr(0, li.markerEnd);
  if (li.ordered) {
    std::size_t d = 0;
    while (d < marker.size() && !std::isdigit(static_cast<unsigned char>(marker[d]))) ++d;
    std::size_t e = d;
    while (e < marker.size() && std::isdigit(static_cast<unsigned char>(marker[e]))) ++e;
    const long n = std::atol(marker.substr(d, e - d).c_str());
    marker = marker.substr(0, d) + std::to_string(n + 1) + marker.substr(e);
  }
  return marker;
}

Caret Document::splitWith(int index, std::string leftRaw, std::string rightRaw) {
  if (index < 0 || index >= static_cast<int>(blocks.size())) return {};
  Block next;
  next.uid = newUid();
  Block& at = blocks[static_cast<std::size_t>(index)];
  next.sep = at.sep;
  at.raw = std::move(leftRaw);
  next.raw = std::move(rightRaw);
  classify(at);
  classify(next);
  at.sep = at.type == BlockType::ListItem && next.type == BlockType::ListItem ? "\n" : "\n\n";
  blocks.insert(blocks.begin() + index + 1, std::move(next));
  fixListSeparators(index);
  fixListSeparators(index + 1);
  return {index + 1, 0};
}

// ------------------------------------------------------------------------------------------ tablas

namespace {

std::vector<std::string> splitCells(const std::string& line) {
  std::string t(trimView(line));
  if (!t.empty() && t.front() == '|') t.erase(0, 1);
  if (!t.empty() && t.back() == '|' && !(t.size() >= 2 && t[t.size() - 2] == '\\')) t.pop_back();
  std::vector<std::string> cells;
  std::string cur;
  for (std::size_t i = 0; i < t.size(); ++i) {
    if (t[i] == '\\' && i + 1 < t.size() && t[i + 1] == '|') {
      cur += '|';
      ++i;
    } else if (t[i] == '|') {
      cells.emplace_back(trimView(cur));
      cur.clear();
    } else {
      cur += t[i];
    }
  }
  cells.emplace_back(trimView(cur));
  return cells;
}

bool isSeparatorCells(const std::vector<std::string>& cells) {
  if (cells.empty()) return false;
  for (const auto& c : cells) {
    if (c.empty()) return false;
    for (const char ch : c)
      if (ch != '-' && ch != ':') return false;
  }
  return true;
}

}  // namespace

Document::TableData Document::parseTable(const std::string& raw) {
  TableData t;
  const auto lines = splitLines(raw);
  std::size_t cols = 0;
  std::vector<std::string> seps;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (isBlankLine(lines[i])) continue;
    auto cells = splitCells(lines[i]);
    if (i == 1 && isSeparatorCells(cells)) {
      seps = cells;
      continue;
    }
    cols = std::max(cols, cells.size());
    t.rows.push_back(std::move(cells));
  }
  cols = std::max<std::size_t>({cols, seps.size(), 1});
  for (auto& r : t.rows) r.resize(cols);
  if (t.rows.empty()) t.rows.push_back(std::vector<std::string>(cols));
  seps.resize(cols, "---");
  for (auto& sp : seps)
    if (sp.empty()) sp = "---";
  t.seps = std::move(seps);
  return t;
}

std::string Document::buildTable(const TableData& t) {
  auto esc = [](const std::string& c) {
    std::string o;
    for (const char ch : c) {
      if (ch == '|') o += "\\|";
      else if (ch == '\n') o += ' ';
      else o += ch;
    }
    return o;
  };
  auto line = [&](const std::vector<std::string>& cells) {
    std::string l = "|";
    for (int c = 0; c < t.cols(); ++c)
      l += " " + (static_cast<std::size_t>(c) < cells.size() ? esc(cells[static_cast<std::size_t>(c)]) : std::string{}) + " |";
    return l;
  };
  std::string out = line(t.rows.empty() ? std::vector<std::string>{} : t.rows[0]) + "\n|";
  for (const auto& sp : t.seps) out += sp + "|";
  for (std::size_t r = 1; r < t.rows.size(); ++r) out += "\n" + line(t.rows[r]);
  return out;
}

// ------------------------------------------------------------------------------------------ operaciones

Caret Document::splitAt(int index, std::size_t pos) {
  if (index < 0 || index >= static_cast<int>(blocks.size())) return {};
  Block cur = blocks[static_cast<std::size_t>(index)];
  pos = std::min(pos, cur.raw.size());

  // En código y tablas Enter inserta un salto de línea (lo resuelve el editor): no se divide.
  if (cur.type == BlockType::Code || cur.type == BlockType::Table) return {index, pos};

  Block next;
  next.uid = newUid();
  next.sep = cur.sep;
  Block& at = blocks[static_cast<std::size_t>(index)];

  if (cur.type == BlockType::ListItem) {
    const auto lines = splitLines(cur.raw);
    const ListInfo li = parseList(lines[0]);
    const std::size_t markerEnd = li.ok ? li.markerEnd : 0;
    const std::string content = contentOf(cur);
    const bool emptyItem = std::all_of(content.begin(), content.end(), [](char c) { return c == ' ' || c == '\t'; });
    if (emptyItem) {  // Enter en un ítem vacío: sale de la lista
      at.raw.clear();
      at.type = BlockType::Paragraph;
      at.level = 0;
      at.ordered = false;
      fixListSeparators(index);
      return {index, 0};
    }
    const std::size_t cut = std::max(pos, markerEnd);
    const std::string left = cur.raw.substr(0, cut);
    const std::string right = cur.raw.substr(cut);
    std::string marker = cur.raw.substr(0, markerEnd);
    if (li.ordered) {
      std::size_t d = 0;
      while (d < marker.size() && !std::isdigit(static_cast<unsigned char>(marker[d]))) ++d;
      std::size_t e = d;
      while (e < marker.size() && std::isdigit(static_cast<unsigned char>(marker[e]))) ++e;
      const long n = std::atol(marker.substr(d, e - d).c_str());
      marker = marker.substr(0, d) + std::to_string(n + 1) + marker.substr(e);
    }
    at.raw = left;
    at.sep = "\n";
    next.raw = marker + right;
    classify(next);
    blocks.insert(blocks.begin() + index + 1, next);
    return {index + 1, marker.size()};
  }

  if (cur.type == BlockType::Quote) {
    const auto lines = splitLines(cur.raw);
    const std::string lastLine(trimView(lines.back()));
    if (lastLine == ">" && lines.size() >= 1 && pos >= cur.raw.size()) {  // Enter en cita vacía: sale
      at.raw = join(lines, 0, lines.size() - 1);
      if (at.raw.empty()) {
        at.type = BlockType::Paragraph;
        return {index, 0};
      }
      at.sep = "\n\n";
      next.raw.clear();
      blocks.insert(blocks.begin() + index + 1, next);
      return {index + 1, 0};
    }
    // continúa la cita
    at.raw = cur.raw.substr(0, pos) + "\n> " + cur.raw.substr(pos);
    return {index, pos + 3};
  }

  if (cur.type == BlockType::Heading) {
    const std::size_t prefixLen = static_cast<std::size_t>(cur.level) + 1;
    const std::size_t cut = std::max(pos, prefixLen);
    at.raw = cur.raw.substr(0, cut);
    next.raw = cur.raw.substr(cut);
    at.sep = "\n\n";
    classify(next);
    blocks.insert(blocks.begin() + index + 1, next);
    return {index + 1, 0};
  }

  // párrafo, imagen, línea…
  at.raw = cur.raw.substr(0, pos);
  at.sep = "\n\n";
  next.raw = cur.raw.substr(pos);
  classify(at);
  classify(next);
  blocks.insert(blocks.begin() + index + 1, next);
  return {index + 1, 0};
}

Caret Document::mergeWithPrevious(int index) {
  if (index < 0 || index >= static_cast<int>(blocks.size())) return {};
  Block& cur = blocks[static_cast<std::size_t>(index)];
  if (cur.type != BlockType::Paragraph && cur.type != BlockType::Rule) {
    if (cur.type == BlockType::Code || cur.type == BlockType::Table) return {index, 0};
    convert(index, BlockType::Paragraph);  // primero se quita el formato de bloque
    return {index, 0};
  }
  if (index == 0) return {0, 0};
  Block& prev = blocks[static_cast<std::size_t>(index - 1)];
  switch (prev.type) {
    case BlockType::Paragraph:
    case BlockType::Heading:
    case BlockType::ListItem:
    case BlockType::Quote: {
      const std::size_t caret = prev.raw.size();
      prev.raw += cur.raw;
      prev.sep = cur.sep;
      blocks.erase(blocks.begin() + index);
      return {index - 1, caret};
    }
    case BlockType::Rule:
    case BlockType::Image: {  // Retroceso sobre una línea/imagen la elimina
      blocks.erase(blocks.begin() + index - 1);
      return {index - 1, 0};
    }
    default: return {index, 0};  // tablas y código: no se fusionan
  }
}

Caret Document::insertAfter(int index, BlockType type) {
  Block b;
  b.uid = newUid();
  switch (type) {
    case BlockType::Heading: b.raw = "## "; break;
    case BlockType::ListItem: b.raw = "- "; break;
    case BlockType::Quote: b.raw = "> "; break;
    case BlockType::Code: b.raw = "```\n\n```"; break;
    case BlockType::Table: b.raw = "| Columna 1 | Columna 2 |\n|---|---|\n|  |  |"; break;
    case BlockType::Image: b.raw = "![](assets/)"; break;
    case BlockType::Rule: b.raw = "---"; break;
    default: break;
  }
  classify(b);
  const int at = std::clamp(index + 1, 0, static_cast<int>(blocks.size()));
  if (at > 0) {
    // el bloque anterior pasa a tener separador normal; el nuevo hereda el que tenía el anterior si era el último
    Block& prev = blocks[static_cast<std::size_t>(at - 1)];
    const bool wasLast = at == static_cast<int>(blocks.size());
    b.sep = wasLast ? prev.sep : "\n\n";
    if (wasLast) prev.sep = "\n\n";
    if (prev.type == BlockType::ListItem && type == BlockType::ListItem) prev.sep = "\n";
  }
  blocks.insert(blocks.begin() + at, b);
  fixListSeparators(at);  // una tabla/párrafo pegado a una lista se leería como parte de ella
  std::size_t caret = b.raw.size();
  if (type == BlockType::Code) caret = 4;
  if (type == BlockType::Table || type == BlockType::Rule) caret = 0;
  return {at, caret};
}

Caret Document::duplicate(int index) {
  if (index < 0 || index >= static_cast<int>(blocks.size())) return {};
  Block copy = blocks[static_cast<std::size_t>(index)];
  copy.uid = newUid();
  Block& orig = blocks[static_cast<std::size_t>(index)];
  const bool wasLast = index == static_cast<int>(blocks.size()) - 1;
  if (wasLast) {
    copy.sep = orig.sep;
    orig.sep = "\n\n";
  }
  blocks.insert(blocks.begin() + index + 1, copy);
  return {index + 1, copy.raw.size()};
}

void Document::remove(int index) {
  if (index < 0 || index >= static_cast<int>(blocks.size())) return;
  if (blocks.size() == 1) {
    blocks[0].raw.clear();
    blocks[0].type = BlockType::Paragraph;
    return;
  }
  if (index == static_cast<int>(blocks.size()) - 1) blocks[static_cast<std::size_t>(index - 1)].sep = blocks[static_cast<std::size_t>(index)].sep;
  blocks.erase(blocks.begin() + index);
}

void Document::move(int from, int to) {
  const int n = static_cast<int>(blocks.size());
  if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
  std::vector<std::string> seps;
  for (const auto& b : blocks) seps.push_back(b.sep);  // los separadores pertenecen a las posiciones, no a los bloques
  Block moved = std::move(blocks[static_cast<std::size_t>(from)]);
  blocks.erase(blocks.begin() + from);
  blocks.insert(blocks.begin() + to, std::move(moved));
  for (std::size_t i = 0; i < blocks.size(); ++i) blocks[i].sep = seps[i];
}

void Document::convert(int index, BlockType type, int level, bool ordered) {
  if (index < 0 || index >= static_cast<int>(blocks.size())) return;
  Block& b = blocks[static_cast<std::size_t>(index)];
  const std::string content = contentOf(b);
  std::string oneLine = content;
  std::replace(oneLine.begin(), oneLine.end(), '\n', ' ');
  switch (type) {
    case BlockType::Paragraph: b.raw = content; break;
    case BlockType::Heading: b.raw = std::string(static_cast<std::size_t>(std::clamp(level, 1, 6)), '#') + " " + oneLine; break;
    case BlockType::ListItem: {
      const std::string indentStr(static_cast<std::size_t>(std::max(0, b.type == BlockType::ListItem ? b.level : 0)) * 2, ' ');
      b.raw = indentStr + (ordered ? "1. " : "- ") + oneLine;
      break;
    }
    case BlockType::Quote: {
      std::string out;
      std::size_t s = 0;
      while (true) {
        const std::size_t e = content.find('\n', s);
        out += "> " + content.substr(s, e == std::string::npos ? std::string::npos : e - s);
        if (e == std::string::npos) break;
        out += '\n';
        s = e + 1;
      }
      b.raw = out;
      break;
    }
    case BlockType::Code: b.raw = "```\n" + content + "\n```"; break;
    case BlockType::Rule: b.raw = "---"; break;
    default: return;
  }
  classify(b);
  fixListSeparators(index);
}

// Un ítem de lista pegado a un párrafo se leería como continuación perezosa de la lista en otros lectores de Markdown:
// al sacar un bloque de la lista (o meterlo en ella) se ajustan los separadores con sus vecinos.
void Document::fixListSeparators(int index) {
  const int n = static_cast<int>(blocks.size());
  if (index < 0 || index >= n) return;
  Block& b = blocks[static_cast<std::size_t>(index)];
  const bool isList = b.type == BlockType::ListItem;
  if (index > 0) {
    Block& prev = blocks[static_cast<std::size_t>(index - 1)];
    if (prev.type == BlockType::ListItem) prev.sep = isList ? "\n" : "\n\n";
  }
  if (index + 1 < n) {
    const bool nextList = blocks[static_cast<std::size_t>(index + 1)].type == BlockType::ListItem;
    if (isList && nextList) b.sep = "\n";
    else if (isList != nextList) b.sep = "\n\n";
  }
}

void Document::indent(int index, int delta) {
  if (index < 0 || index >= static_cast<int>(blocks.size())) return;
  Block& b = blocks[static_cast<std::size_t>(index)];
  if (b.type != BlockType::ListItem) return;
  if (delta > 0) b.raw = "  " + b.raw;
  else {
    std::size_t n = 0;
    while (n < 2 && n < b.raw.size() && b.raw[n] == ' ') ++n;
    b.raw.erase(0, n);
  }
  classify(b);
}

void Document::retype(int index) {
  if (index >= 0 && index < static_cast<int>(blocks.size())) classify(blocks[static_cast<std::size_t>(index)]);
}

int Document::reclassify(int index) {
  if (index < 0 || index >= static_cast<int>(blocks.size())) return 0;
  Block old = blocks[static_cast<std::size_t>(index)];
  Document parsed = Document::parse(old.raw);
  if (parsed.blocks.empty()) {
    blocks[static_cast<std::size_t>(index)].type = BlockType::Paragraph;
    blocks[static_cast<std::size_t>(index)].raw.clear();
    return 0;
  }
  if (parsed.blocks.size() == 1 && parsed.prefix.empty() && parsed.blocks[0].raw == old.raw) {
    Block& b = blocks[static_cast<std::size_t>(index)];
    b.type = parsed.blocks[0].type;
    b.level = parsed.blocks[0].level;
    b.ordered = parsed.blocks[0].ordered;
    return 0;
  }
  // varios bloques: reemplaza el original; el último hereda el separador original
  std::vector<Block> repl;
  for (auto& pb : parsed.blocks) {
    pb.uid = newUid();
    repl.push_back(std::move(pb));
  }
  repl.back().sep = old.sep;
  repl.front().uid = old.uid;
  blocks.erase(blocks.begin() + index);
  blocks.insert(blocks.begin() + index, repl.begin(), repl.end());
  return static_cast<int>(repl.size()) - 1;
}

// ------------------------------------------------------------------------------------------ formato en línea

namespace {

bool isWordByte(unsigned char c) { return std::isalnum(c) || c >= 0x80; }

std::size_t runBefore(const std::string& s, std::size_t pos, char c) {
  std::size_t n = 0;
  while (pos > n && s[pos - n - 1] == c) ++n;
  return n;
}

std::size_t runAfter(const std::string& s, std::size_t pos, char c) {
  std::size_t n = 0;
  while (pos + n < s.size() && s[pos + n] == c) ++n;
  return n;
}

}  // namespace

InlineEdit toggleInline(const std::string& raw, std::size_t a, std::size_t b, const std::string& marker) {
  if (a > b) std::swap(a, b);
  a = std::min(a, raw.size());
  b = std::min(b, raw.size());
  const std::size_t m = marker.size();
  InlineEdit out;

  if (a == b) {  // sin selección: tomar la palabra bajo el cursor
    std::size_t s = a, e = a;
    while (s > 0 && isWordByte(static_cast<unsigned char>(raw[s - 1]))) --s;
    while (e < raw.size() && isWordByte(static_cast<unsigned char>(raw[e]))) ++e;
    if (s == e) {
      out.text = raw.substr(0, a) + marker + marker + raw.substr(a);
      out.selStart = out.selEnd = a + m;
      return out;
    }
    a = s;
    b = e;
  }

  // ¿ya está envuelto? (para '*': 1 o 3 asteriscos = cursiva; 2 o 3 = negrita)
  const char mc = marker[0];
  const std::size_t k = std::min(runBefore(raw, a, mc), runAfter(raw, b, mc));
  bool on = false;
  if (marker == "**") on = k >= 2;
  else if (marker == "*") on = k == 1 || k == 3;
  else on = k >= m;
  if (on) {
    out.text = raw.substr(0, a - m) + raw.substr(a, b - a) + raw.substr(b + m);
    out.selStart = a - m;
    out.selEnd = b - m;
    return out;
  }
  out.text = raw.substr(0, a) + marker + raw.substr(a, b - a) + marker + raw.substr(b);
  out.selStart = a + m;
  out.selEnd = b + m;
  return out;
}

InlineEdit wrapWikiLink(const std::string& raw, std::size_t a, std::size_t b) {
  if (a > b) std::swap(a, b);
  a = std::min(a, raw.size());
  b = std::min(b, raw.size());
  InlineEdit out;
  out.text = raw.substr(0, a) + "[[" + raw.substr(a, b - a) + "]]" + raw.substr(b);
  out.selStart = out.selEnd = (a == b) ? a + 2 : b + 4;
  return out;
}

}  // namespace dw::doc
