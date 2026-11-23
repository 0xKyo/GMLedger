#include "tools/Markdown.h"

#include "util/Text.h"

namespace dw::md {

namespace {

bool isFence(std::string_view t) { return text::startsWith(t, "```") || text::startsWith(t, "~~~"); }

std::vector<std::string> splitLines(std::string_view text) {
  std::vector<std::string> out;
  std::size_t pos = 0;
  while (pos <= text.size()) {
    std::size_t end = text.find('\n', pos);
    if (end == std::string_view::npos) end = text.size();
    std::string line(text.substr(pos, end - pos));
    if (!line.empty() && line.back() == '\r') line.pop_back();
    out.push_back(std::move(line));
    pos = end + 1;
  }
  return out;
}

bool isTableRow(std::string_view t) { return t.size() >= 2 && t.front() == '|' && t.back() == '|'; }

bool isSeparatorRow(std::string_view t) {
  if (!isTableRow(t)) return false;
  for (const char c : t)
    if (c != '|' && c != '-' && c != ':' && c != ' ') return false;
  return t.find('-') != std::string_view::npos;
}

std::vector<std::string> splitCells(std::string_view row) {
  std::vector<std::string> cells;
  row.remove_prefix(1);
  row.remove_suffix(1);
  std::size_t start = 0;
  while (true) {
    const std::size_t bar = row.find('|', start);
    const std::string_view cell = bar == std::string_view::npos ? row.substr(start) : row.substr(start, bar - start);
    cells.emplace_back(text::trim(cell));
    if (bar == std::string_view::npos) break;
    start = bar + 1;
  }
  return cells;
}

}  // namespace

std::vector<Section> splitSections(std::string_view textIn) {
  std::vector<Section> out;
  out.push_back({0, {}, {}});
  bool inFence = false;
  for (auto& line : splitLines(textIn)) {
    const std::string_view t = text::trim(line);
    if (isFence(t)) inFence = !inFence;
    if (!inFence && !line.empty() && line[0] == '#') {
      std::size_t n = 0;
      while (n < line.size() && line[n] == '#') ++n;
      if (n <= 6 && n < line.size() && line[n] == ' ') {
        out.push_back({static_cast<int>(n), std::string(text::trim(std::string_view(line).substr(n + 1))), {}});
        continue;
      }
    }
    out.back().lines.push_back(std::move(line));
  }
  return out;
}

std::vector<Table> extractTables(const std::vector<std::string>& lines, std::vector<std::string>* rest) {
  std::vector<Table> tables;
  std::size_t i = 0;
  while (i < lines.size()) {
    const std::string_view t = text::trim(lines[i]);
    if (isTableRow(t) && i + 1 < lines.size() && isSeparatorRow(text::trim(lines[i + 1]))) {
      Table tb;
      tb.header = splitCells(t);
      i += 2;
      while (i < lines.size() && isTableRow(text::trim(lines[i]))) {
        auto cells = splitCells(text::trim(lines[i]));
        cells.resize(tb.header.size());
        tb.rows.push_back(std::move(cells));
        ++i;
      }
      tables.push_back(std::move(tb));
    } else {
      if (rest) rest->push_back(lines[i]);
      ++i;
    }
  }
  return tables;
}

std::string stripInline(std::string_view s) {
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '*' || s[i] == '`') continue;
    out += s[i];
  }
  return std::string(text::trim(out));
}

std::string joinLines(const std::vector<std::string>& lines) {
  std::size_t a = 0, b = lines.size();
  while (a < b && text::trim(lines[a]).empty()) ++a;
  while (b > a && text::trim(lines[b - 1]).empty()) --b;
  std::string out;
  for (std::size_t i = a; i < b; ++i) {
    out += lines[i];
    out += '\n';
  }
  return out;
}

std::string flattenFileLinks(std::string_view s) {
  std::string out;
  std::size_t i = 0;
  while (i < s.size()) {
    if (s[i] == '[' && !(i + 1 < s.size() && s[i + 1] == '[')) {
      const std::size_t close = s.find("](", i + 1);
      const std::size_t end = close == std::string_view::npos ? std::string_view::npos : s.find(')', close + 2);
      if (close != std::string_view::npos && end != std::string_view::npos) {
        const std::string_view label = s.substr(i + 1, close - i - 1);
        const std::string_view target = s.substr(close + 2, end - close - 2);
        if (target.size() > 3 && target.substr(target.size() - 3) == ".md") {
          std::string l(label);
          if (l.size() > 3 && l.substr(l.size() - 3) == ".md") l.resize(l.size() - 3);
          out += l;
          i = end + 1;
          continue;
        }
      }
    }
    out += s[i++];
  }
  return out;
}

}  // namespace dw::md
