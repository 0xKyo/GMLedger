#include "store/EntityFile.h"

#include <filesystem>
#include <set>

#include "store/Yaml.h"
#include "util/Paths.h"
#include "util/Text.h"

namespace dw {

namespace {

const std::set<std::string, std::less<>> kKnownKeys = {"id",   "type",     "name",  "aliases", "summary",
                                                       "tags", "portrait", "links", "fields"};

std::string asString(const Json& v) {
  if (v.is_string()) return v.get<std::string>();
  if (v.is_null()) return {};
  return v.dump();
}

std::vector<std::string> asStringList(const Json& v) {
  std::vector<std::string> out;
  if (v.is_array()) {
    for (const auto& item : v) {
      const std::string s = asString(item);
      if (!s.empty()) out.push_back(s);
    }
  } else if (!v.is_null()) {
    const std::string s = asString(v);
    if (!s.empty()) out.push_back(s);
  }
  return out;
}

std::string stem(const std::string& relPath) {
  return paths::toUtf8(paths::fromUtf8(relPath).stem());
}

}  // namespace

std::string normalizeNewlines(std::string_view text) {
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
      static_cast<unsigned char>(text[2]) == 0xBF)
    text.remove_prefix(3);
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\r') {
      if (i + 1 < text.size() && text[i + 1] == '\n') continue;  // CRLF -> LF
      out += '\n';                                                // CR suelto -> LF
    } else {
      out += text[i];
    }
  }
  return out;
}

ParseOutcome parseEntityFile(std::string_view text, const std::string& relPath) {
  ParseOutcome out;
  if (!text::startsWith(text, "---\n") && text != "---") return out;  // no es una entidad
  out.hasFrontmatter = true;

  // Buscar el cierre: una línea que sea exactamente '---'
  std::size_t fmEnd = std::string_view::npos;  // índice del '\n' previo al cierre
  std::size_t after = 0;                       // índice justo después de la línea de cierre
  std::size_t from = 3;
  while (true) {
    const std::size_t nl = text.find("\n---", from);
    if (nl == std::string_view::npos) break;
    const std::size_t end = nl + 4;
    if (end == text.size() || text[end] == '\n') {
      fmEnd = nl;
      after = end;
      break;
    }
    from = nl + 1;
  }
  if (fmEnd == std::string_view::npos) {
    out.error = "frontmatter sin cierre ('---')";
    return out;
  }

  const std::string_view fm = fmEnd + 1 > 4 ? text.substr(4, fmEnd + 1 - 4) : std::string_view{};
  std::string_view body = after < text.size() ? text.substr(after + 1) : std::string_view{};
  if (!body.empty() && body.front() == '\n') body.remove_prefix(1);  // línea en blanco separadora

  yaml::Result parsed = yaml::parse(fm);
  if (!parsed.ok()) {
    out.error = "frontmatter inválido: " + parsed.error;
    return out;
  }
  if (!parsed.value.is_object()) {
    out.error = "el frontmatter debe ser un mapa de claves";
    return out;
  }
  const Json& root = parsed.value;

  Entity e;
  e.path = relPath;
  e.body = std::string(body);
  if (root.contains("name")) e.name = asString(root["name"]);
  if (e.name.empty()) e.name = stem(relPath);
  if (root.contains("type")) e.type = asString(root["type"]);
  if (e.type.empty()) e.type = "note";
  if (root.contains("id")) e.id = asString(root["id"]);
  if (e.id.empty()) {
    e.id = text::slugify(e.name) + "-" + text::randomHex(4);
    out.assignedId = true;
  }
  if (root.contains("summary")) e.summary = asString(root["summary"]);
  if (root.contains("portrait")) e.portrait = asString(root["portrait"]);
  if (root.contains("aliases")) e.aliases = asStringList(root["aliases"]);
  if (root.contains("tags")) e.tags = asStringList(root["tags"]);

  if (root.contains("links")) {
    const Json& links = root["links"];
    if (links.is_object()) {
      for (const auto& [kind, targets] : links.items())
        for (const std::string& t : asStringList(targets)) e.links.push_back({kind, t});
    } else if (!links.is_null()) {
      out.error = "'links' debe ser un mapa tipo -> lista de entidades";
      return out;
    }
  }
  if (root.contains("fields")) {
    if (root["fields"].is_object()) e.fields = root["fields"];
    else if (!root["fields"].is_null()) {
      out.error = "'fields' debe ser un mapa";
      return out;
    }
  }
  for (const auto& [k, v] : root.items())
    if (!kKnownKeys.contains(k)) e.extra[k] = v;

  out.entity = std::move(e);
  return out;
}

std::string serializeEntity(const Entity& e) {
  Json root = Json::object();
  root["id"] = e.id;
  root["type"] = e.type;
  root["name"] = e.name;
  if (!e.aliases.empty()) root["aliases"] = e.aliases;
  if (!e.summary.empty()) root["summary"] = e.summary;
  if (!e.tags.empty()) root["tags"] = e.tags;
  if (!e.portrait.empty()) root["portrait"] = e.portrait;
  if (!e.links.empty()) {
    Json links = Json::object();
    for (const auto& l : e.links) {
      if (!links.contains(l.kind)) links[l.kind] = Json::array();
      links[l.kind].push_back(l.target);
    }
    root["links"] = std::move(links);
  }
  if (e.fields.is_object() && !e.fields.empty()) root["fields"] = e.fields;
  for (const auto& [k, v] : e.extra.items()) root[k] = v;

  std::string out = "---\n";
  out += yaml::dump(root);
  out += "---\n";
  if (!e.body.empty()) {
    out += "\n";
    out += e.body;
    if (e.body.back() != '\n') out += '\n';
  }
  return out;
}

}  // namespace dw
