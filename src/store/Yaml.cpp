#include "store/Yaml.h"

#include <charconv>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <stdexcept>

#include "util/Text.h"

namespace dw::yaml {

namespace {

struct ParseError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// ----------------------------------------------------------------------------- escalares

Json plainToJson(std::string_view s) {
  if (s.empty() || s == "~" || s == "null" || s == "Null" || s == "NULL") return nullptr;
  if (s == "true" || s == "True" || s == "TRUE") return true;
  if (s == "false" || s == "False" || s == "FALSE") return false;

  std::size_t i = 0;
  if (s[i] == '-') ++i;
  const std::size_t digitsStart = i;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
  if (i > digitsStart) {
    if (i == s.size() && s.size() <= 18) {
      std::int64_t v = 0;
      if (std::from_chars(s.data(), s.data() + s.size(), v).ec == std::errc()) return v;
    } else if (i < s.size() && s[i] == '.') {
      std::size_t j = i + 1;
      const std::size_t fracStart = j;
      while (j < s.size() && s[j] >= '0' && s[j] <= '9') ++j;
      if (j > fracStart) {
        if (j < s.size() && (s[j] == 'e' || s[j] == 'E')) {
          ++j;
          if (j < s.size() && (s[j] == '+' || s[j] == '-')) ++j;
          const std::size_t expStart = j;
          while (j < s.size() && s[j] >= '0' && s[j] <= '9') ++j;
          if (j == expStart) return std::string(s);
        }
        if (j == s.size()) {
          double v = 0;
          if (std::from_chars(s.data(), s.data() + s.size(), v).ec == std::errc()) return v;
        }
      }
    }
  }
  return std::string(s);
}

// Lee un escalar entre comillas que empieza en s[i]. Deja i justo después de la comilla de cierre.
std::string parseQuoted(std::string_view s, std::size_t& i) {
  const char quote = s[i++];
  std::string out;
  while (i < s.size()) {
    const char c = s[i];
    if (quote == '"' && c == '\\') {
      if (i + 1 >= s.size()) throw ParseError("escape incompleto");
      const char e = s[i + 1];
      i += 2;
      switch (e) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case '0': out += '\0'; break;
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'u': {
          if (i + 4 > s.size()) throw ParseError("escape \\u incompleto");
          unsigned cp = 0;
          if (std::from_chars(s.data() + i, s.data() + i + 4, cp, 16).ec != std::errc())
            throw ParseError("escape \\u inválido");
          i += 4;
          if (cp < 0x80) {
            out += static_cast<char>(cp);
          } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
          } else {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
          }
          break;
        }
        default: throw ParseError(std::string("escape desconocido: \\") + e);
      }
    } else if (quote == '\'' && c == '\'') {
      if (i + 1 < s.size() && s[i + 1] == '\'') {
        out += '\'';
        i += 2;
      } else {
        ++i;
        return out;
      }
    } else if (quote == '"' && c == '"') {
      ++i;
      return out;
    } else {
      out += c;
      ++i;
    }
  }
  throw ParseError("comilla sin cerrar");
}

// ----------------------------------------------------------------------------- flujo ([..] y {..})

class FlowParser {
 public:
  explicit FlowParser(std::string_view s) : s_(s) {}

  Json parseAll() {
    Json v = parseValue();
    skipWs();
    if (i_ != s_.size()) throw ParseError("texto sobrante tras el valor en línea");
    return v;
  }

 private:
  void skipWs() {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t')) ++i_;
  }

  Json parseValue() {
    skipWs();
    if (i_ >= s_.size()) throw ParseError("valor en línea incompleto");
    const char c = s_[i_];
    if (c == '[') return parseSeq();
    if (c == '{') return parseMap();
    if (c == '"' || c == '\'') return parseQuoted(s_, i_);
    const std::size_t start = i_;
    while (i_ < s_.size() && s_[i_] != ',' && s_[i_] != ']' && s_[i_] != '}') ++i_;
    return plainToJson(text::trim(s_.substr(start, i_ - start)));
  }

  Json parseSeq() {
    ++i_;  // [
    Json arr = Json::array();
    skipWs();
    if (i_ < s_.size() && s_[i_] == ']') {
      ++i_;
      return arr;
    }
    while (true) {
      arr.push_back(parseValue());
      skipWs();
      if (i_ >= s_.size()) throw ParseError("falta ']'");
      if (s_[i_] == ',') {
        ++i_;
        skipWs();
        if (i_ < s_.size() && s_[i_] == ']') {  // coma final permitida
          ++i_;
          return arr;
        }
        continue;
      }
      if (s_[i_] == ']') {
        ++i_;
        return arr;
      }
      throw ParseError("se esperaba ',' o ']'");
    }
  }

  Json parseMap() {
    ++i_;  // {
    Json obj = Json::object();
    skipWs();
    if (i_ < s_.size() && s_[i_] == '}') {
      ++i_;
      return obj;
    }
    while (true) {
      skipWs();
      std::string key;
      if (i_ < s_.size() && (s_[i_] == '"' || s_[i_] == '\'')) {
        key = parseQuoted(s_, i_);
      } else {
        const std::size_t start = i_;
        while (i_ < s_.size() && s_[i_] != ':' && s_[i_] != ',' && s_[i_] != '}') ++i_;
        key = std::string(text::trim(s_.substr(start, i_ - start)));
      }
      skipWs();
      if (i_ >= s_.size() || s_[i_] != ':') throw ParseError("se esperaba ':' en el mapa en línea");
      ++i_;
      if (obj.contains(key)) throw ParseError("clave duplicada: " + key);
      obj[key] = parseValue();
      skipWs();
      if (i_ >= s_.size()) throw ParseError("falta '}'");
      if (s_[i_] == ',') {
        ++i_;
        skipWs();
        if (i_ < s_.size() && s_[i_] == '}') {
          ++i_;
          return obj;
        }
        continue;
      }
      if (s_[i_] == '}') {
        ++i_;
        return obj;
      }
      throw ParseError("se esperaba ',' o '}'");
    }
  }

  std::string_view s_;
  std::size_t i_ = 0;
};

// ----------------------------------------------------------------------------- bloque

struct Line {
  int indent = 0;
  std::string text;
  int no = 0;
};

bool isSeqItem(std::string_view t) { return t == "-" || text::startsWith(t, "- "); }

// Parte "clave: resto". Devuelve false si el texto no tiene forma de entrada de mapa.
bool splitKey(std::string_view t, std::string& key, std::string& rest) {
  if (t.empty()) return false;
  if (t[0] == '"' || t[0] == '\'') {
    std::size_t i = 0;
    try {
      key = parseQuoted(t, i);
    } catch (const ParseError&) {
      return false;
    }
    while (i < t.size() && t[i] == ' ') ++i;
    if (i < t.size() && t[i] == ':' && (i + 1 == t.size() || t[i + 1] == ' ')) {
      rest = std::string(text::trim(t.substr(i + 1)));
      return true;
    }
    return false;
  }
  if (t[0] == '[' || t[0] == '{') return false;
  for (std::size_t i = 0; i < t.size(); ++i) {
    if (t[i] == ':' && (i + 1 == t.size() || t[i + 1] == ' ')) {
      key = std::string(text::trim(t.substr(0, i)));
      if (key.empty()) return false;
      rest = std::string(text::trim(t.substr(i + 1)));
      return true;
    }
  }
  return false;
}

// Quita un comentario " # ..." al final de la línea (respetando comillas).
std::string stripComment(std::string_view s) {
  char quote = 0;
  for (std::size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (quote) {
      if (c == '\\' && quote == '"') ++i;
      else if (c == quote) quote = 0;
    } else if (c == '"' || c == '\'') {
      // una comilla solo abre un escalar si está al inicio de un valor
      const std::string_view before = text::trim(s.substr(0, i));
      if (before.empty() || before.back() == ':' || before.back() == '-' || before.back() == '[' ||
          before.back() == ',' || before.back() == '{')
        quote = c;
    } else if (c == '#' && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t')) {
      return std::string(s.substr(0, i));
    }
  }
  return std::string(s);
}

class BlockParser {
 public:
  explicit BlockParser(std::string_view src) {
    int no = 0;
    std::size_t start = 0;
    while (start <= src.size()) {
      std::size_t end = src.find('\n', start);
      if (end == std::string_view::npos) end = src.size();
      std::string_view raw = src.substr(start, end - start);
      ++no;
      if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);

      std::size_t ind = 0;
      while (ind < raw.size() && raw[ind] == ' ') ++ind;
      if (ind < raw.size() && raw[ind] == '\t') throw ParseError("línea " + std::to_string(no) + ": tabulación en la indentación");
      const std::string content = stripComment(raw.substr(ind));
      const std::string_view trimmed = text::trim(content);
      if (!trimmed.empty() && trimmed != "---" && trimmed != "...")
        lines_.push_back({static_cast<int>(ind), std::string(trimmed), no});
      start = end + 1;
    }
  }

  Json parseDocument() {
    if (lines_.empty()) return Json::object();
    Json v = parseBlock(lines_[0].indent);
    if (pos_ < lines_.size()) fail(lines_[pos_], "indentación inesperada");
    return v;
  }

 private:
  [[noreturn]] void fail(const Line& ln, const std::string& msg) const {
    throw ParseError("línea " + std::to_string(ln.no) + ": " + msg);
  }

  Json parseBlock(int indent) {
    const Line& ln = lines_[pos_];
    if (ln.indent != indent) fail(ln, "indentación inesperada");
    return isSeqItem(ln.text) ? parseSeq(indent) : parseMap(indent);
  }

  Json parseInline(const std::string& v, const Line& ln) {
    if (v == "|" || v == ">" || text::startsWith(v, "|-") || text::startsWith(v, ">-") ||
        text::startsWith(v, "|+") || text::startsWith(v, ">+"))
      fail(ln, "los escalares de bloque (| y >) no están soportados; usá comillas con \\n");
    try {
      if (v[0] == '[' || v[0] == '{') return FlowParser(v).parseAll();
      if (v[0] == '"' || v[0] == '\'') {
        std::size_t i = 0;
        std::string s = parseQuoted(v, i);
        if (i != v.size()) throw ParseError("texto sobrante tras el escalar entre comillas");
        return s;
      }
      if (v[0] == '&' || v[0] == '*' || v[0] == '!') throw ParseError("anclas, alias y etiquetas no están soportados");
      return plainToJson(v);
    } catch (const ParseError& e) {
      fail(ln, e.what());
    }
  }

  Json parseMap(int indent) {
    Json obj = Json::object();
    while (pos_ < lines_.size() && lines_[pos_].indent == indent && !isSeqItem(lines_[pos_].text)) {
      const Line ln = lines_[pos_];
      std::string key, rest;
      if (!splitKey(ln.text, key, rest)) fail(ln, "se esperaba 'clave: valor'");
      if (obj.contains(key)) fail(ln, "clave duplicada: " + key);
      ++pos_;
      if (rest.empty()) {
        if (pos_ < lines_.size() && lines_[pos_].indent > indent) {
          obj[key] = parseBlock(lines_[pos_].indent);
        } else if (pos_ < lines_.size() && lines_[pos_].indent == indent && isSeqItem(lines_[pos_].text)) {
          obj[key] = parseSeq(indent);
        } else {
          obj[key] = nullptr;
        }
      } else {
        obj[key] = parseInline(rest, ln);
      }
    }
    if (pos_ < lines_.size() && lines_[pos_].indent > indent) fail(lines_[pos_], "indentación inesperada");
    return obj;
  }

  Json parseSeq(int indent) {
    Json arr = Json::array();
    while (pos_ < lines_.size() && lines_[pos_].indent == indent && isSeqItem(lines_[pos_].text)) {
      Line& ln = lines_[pos_];
      std::size_t off = 1;
      while (off < ln.text.size() && ln.text[off] == ' ') ++off;
      const std::string content = ln.text.substr(off);
      if (content.empty()) {
        ++pos_;
        if (pos_ < lines_.size() && lines_[pos_].indent > indent) arr.push_back(parseBlock(lines_[pos_].indent));
        else arr.push_back(nullptr);
      } else if (isSeqItem(content)) {
        ln.indent = indent + static_cast<int>(off);
        ln.text = content;
        arr.push_back(parseSeq(ln.indent));
      } else {
        std::string k, r;
        if (splitKey(content, k, r)) {
          ln.indent = indent + static_cast<int>(off);
          ln.text = content;
          arr.push_back(parseMap(ln.indent));
        } else {
          const Line copy = ln;
          ++pos_;
          arr.push_back(parseInline(content, copy));
        }
      }
    }
    if (pos_ < lines_.size() && lines_[pos_].indent > indent) fail(lines_[pos_], "indentación inesperada");
    return arr;
  }

  std::vector<Line> lines_;
  std::size_t pos_ = 0;
};

// ----------------------------------------------------------------------------- dump

std::string quote(std::string_view s) {
  std::string out = "\"";
  for (const char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\t': out += "\\t"; break;
      case '\r': out += "\\r"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
          out += buf;
        } else {
          out += c;
        }
    }
  }
  out += '"';
  return out;
}

bool plainSafe(const std::string& s, bool flow) {
  if (s.empty() || s.front() == ' ' || s.back() == ' ' || s.back() == ':') return false;
  if (std::strchr("-?:,[]{}#&*!|>'\"%@`", s.front()) != nullptr) return false;
  for (const char c : s) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 0x20 || u == 0x7F) return false;
    if (flow && std::strchr(",[]{}", c) != nullptr) return false;
  }
  if (s.find(": ") != std::string::npos || s.find(" #") != std::string::npos) return false;
  return plainToJson(s).is_string();  // que no se reinterprete como número/bool/null
}

std::string scalar(const Json& v, bool flow) {
  if (v.is_string()) {
    const std::string& s = v.get_ref<const std::string&>();
    return plainSafe(s, flow) ? s : quote(s);
  }
  if (v.is_null()) return "null";
  return v.dump();
}

std::string key(const std::string& k) { return plainSafe(k, false) ? k : quote(k); }

std::string pad(int n) { return std::string(static_cast<std::size_t>(n), ' '); }

bool isContainer(const Json& v) { return v.is_object() || v.is_array(); }

// ¿La lista se puede escribir en una línea?
bool flowFits(const Json& arr, std::string& line) {
  line = "[";
  bool first = true;
  for (const auto& item : arr) {
    if (isContainer(item)) return false;
    if (!first) line += ", ";
    line += scalar(item, true);
    first = false;
  }
  line += "]";
  return line.size() <= 100;
}

void dumpValue(std::string& out, const Json& v, int indent);

void dumpMap(std::string& out, const Json& obj, int indent) {
  for (const auto& [k, v] : obj.items()) {
    out += pad(indent) + key(k) + ":";
    if (!isContainer(v)) {
      out += " " + scalar(v, false) + "\n";
    } else if (v.empty()) {
      out += v.is_array() ? " []\n" : " {}\n";
    } else {
      std::string line;
      if (v.is_array() && flowFits(v, line)) {
        out += " " + line + "\n";
      } else {
        out += "\n";
        dumpValue(out, v, indent + 2);
      }
    }
  }
}

void dumpSeq(std::string& out, const Json& arr, int indent) {
  for (const auto& item : arr) {
    if (!isContainer(item)) {
      out += pad(indent) + "- " + scalar(item, false) + "\n";
    } else if (item.empty()) {
      out += pad(indent) + (item.is_array() ? "- []\n" : "- {}\n");
    } else if (item.is_object()) {
      std::string tmp;
      dumpMap(tmp, item, indent + 2);
      out += pad(indent) + "- " + tmp.substr(static_cast<std::size_t>(indent) + 2);
    } else {
      std::string line;
      if (flowFits(item, line)) {
        out += pad(indent) + "- " + line + "\n";
      } else {
        out += pad(indent) + "-\n";
        dumpSeq(out, item, indent + 2);
      }
    }
  }
}

void dumpValue(std::string& out, const Json& v, int indent) {
  if (v.is_object()) dumpMap(out, v, indent);
  else if (v.is_array()) dumpSeq(out, v, indent);
  else out += pad(indent) + scalar(v, false) + "\n";
}

}  // namespace

Result parse(std::string_view textIn) {
  Result r;
  try {
    // BOM
    if (textIn.size() >= 3 && static_cast<unsigned char>(textIn[0]) == 0xEF &&
        static_cast<unsigned char>(textIn[1]) == 0xBB && static_cast<unsigned char>(textIn[2]) == 0xBF)
      textIn.remove_prefix(3);
    BlockParser p(textIn);
    r.value = p.parseDocument();
  } catch (const ParseError& e) {
    r.error = e.what();
    r.value = Json::object();
  }
  return r;
}

std::string dump(const Json& value) {
  std::string out;
  if (value.is_object() && value.empty()) return out;
  dumpValue(out, value, 0);
  return out;
}

}  // namespace dw::yaml
