#include "tools/Exporter.h"
#include "i18n/I18n.h"

#include "core/Project.h"
#include "util/Text.h"

namespace dw {

namespace {

std::string flattenWikiLinks(const std::string& s) {
  std::string out;
  std::size_t i = 0;
  while (i < s.size()) {
    if (s[i] == '!' && s.compare(i + 1, 2, "[[") == 0) {  // ![[ficha]]: en el libro cada ficha ya tiene su sección; queda el nombre
      ++i;
      continue;
    }
    if (s.compare(i, 2, "[[") == 0) {
      const std::size_t close = s.find("]]", i + 2);
      if (close != std::string::npos && close - i < 220 && s.find('\n', i) > close) {
        std::string inner = s.substr(i + 2, close - i - 2);
        if (const auto bar = inner.find('|'); bar != std::string::npos) inner = inner.substr(bar + 1);
        else if (const auto hash = inner.find('#'); hash != std::string::npos) inner = inner.substr(0, hash);
        out += inner;
        i = close + 2;
        continue;
      }
    }
    out += s[i++];
  }
  return out;
}

// Baja los encabezados `levels` niveles (máx. 6) y reescribe rutas de imágenes locales.
std::string adaptBody(const Project& p, const Entity& e, int levels, const std::string& imagePrefix) {
  std::string out;
  std::size_t pos = 0;
  bool inFence = false;
  bool first = true;
  const std::string& body = e.body;
  while (pos <= body.size()) {
    std::size_t end = body.find('\n', pos);
    if (end == std::string::npos) end = body.size();
    std::string line = body.substr(pos, end - pos);
    pos = end + 1;
    const std::string_view t = text::trim(line);
    if (text::startsWith(t, "```") || text::startsWith(t, "~~~")) inFence = !inFence;
    if (!inFence && !line.empty() && line[0] == '#') {
      std::size_t n = 0;
      while (n < line.size() && line[n] == '#') ++n;
      // el título repetido al comienzo (# Nombre) se descarta: la ficha ya lo tiene
      if (first && n == 1 && text::foldAscii(text::trim(std::string_view(line).substr(1))) == text::foldAscii(e.name)) {
        first = false;
        continue;
      }
      line = std::string(static_cast<std::size_t>(std::min<int>(6, static_cast<int>(n) + levels)), '#') + line.substr(n);
    }
    if (!text::trim(line).empty()) first = false;
    if (!inFence && !imagePrefix.empty()) {
      std::size_t at = 0;
      while ((at = line.find("](assets/", at)) != std::string::npos) {
        line.insert(at + 2, imagePrefix);
        at += 2 + imagePrefix.size();
      }
    }
    out += flattenWikiLinks(line) + "\n";
  }
  (void)p;
  return out;
}

}  // namespace

std::string buildBookMarkdown(const Project& project, const BookOptions& opt) {
  const Index& idx = project.index();
  std::string out;
  const std::string title = opt.title.empty() ? project.name() : opt.title;
  out += "# " + title + "\n\n";
  if (!opt.subtitle.empty()) out += "*" + opt.subtitle + "*\n\n";

  for (const auto& type : entityTypes()) {
    if (!opt.types.empty() && !opt.types.contains(type.id)) continue;
    const auto& ids = idx.idsByType(type.id);
    if (ids.empty()) continue;
    out += std::string("## ") + type.label + "\n\n";
    const auto defs = project.fieldDefs(type.id);
    for (const auto& id : ids) {
      const Entity* e = idx.find(id);
      if (!e) continue;
      out += "### " + e->name + "\n\n";
      if (!e->summary.empty()) out += "*" + e->summary + "*\n\n";
      if (opt.includePortraits && !e->portrait.empty() && e->type != "map")
        out += "![" + e->name + "](" + opt.imagePrefix + e->portrait + ")\n\n";
      if (!e->aliases.empty()) {
        out += std::string("**") + i18n::tr("También conocido como:") + "** ";
        for (std::size_t i = 0; i < e->aliases.size(); ++i) out += (i ? ", " : "") + e->aliases[i];
        out += "\n\n";
      }
      if (!e->tags.empty()) {
        out += std::string("**") + i18n::tr("Etiquetas:") + "** ";
        for (std::size_t i = 0; i < e->tags.size(); ++i) out += (i ? ", " : "") + e->tags[i];
        out += "\n\n";
      }
      if (opt.includeFields) {
        bool any = false;
        for (const auto& d : defs) {
          if (!e->fields.is_object() || !e->fields.contains(d.key)) continue;
          const Json& v = e->fields[d.key];
          std::string s = v.is_string() ? v.get<std::string>() : v.is_boolean() ? (v.get<bool>() ? i18n::tr("Sí") : i18n::tr("No")) : v.dump();
          if (s.empty() || s == "null") continue;
          out += "- **" + d.label + ":** " + s + "\n";
          any = true;
        }
        if (any) out += "\n";
      }
      out += adaptBody(project, *e, 2, opt.imagePrefix);
      out += "\n";
    }
  }
  return out;
}

}  // namespace dw
