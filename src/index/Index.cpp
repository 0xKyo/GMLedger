#include "index/Index.h"

#include <algorithm>
#include <cstdio>
#include <iterator>

#include "util/Text.h"

namespace dw {

const std::vector<BackLink> Index::kNoBacklinks;
const std::vector<std::string> Index::kNoIds;

// ------------------------------------------------------------------------------------------ menciones

namespace {

// Recorre las menciones del cuerpo. `fn(begin, end, inner)`: posiciones absolutas de "[[" y del final tras "]]".
template <class Fn>
void forEachMention(std::string_view body, Fn&& fn) {
  bool inFence = false;
  std::size_t pos = 0;
  while (pos <= body.size()) {
    std::size_t end = body.find('\n', pos);
    if (end == std::string_view::npos) end = body.size();
    const std::size_t lineStart = pos;
    const std::string_view line = body.substr(pos, end - pos);
    pos = end + 1;

    const std::string_view t = text::trim(line);
    if (text::startsWith(t, "```") || text::startsWith(t, "~~~")) {
      inFence = !inFence;
      continue;
    }
    if (inFence) continue;

    bool inCode = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
      if (line[i] == '`') {
        inCode = !inCode;
      } else if (!inCode && line[i] == '[' && i + 1 < line.size() && line[i + 1] == '[') {
        const std::size_t close = line.find("]]", i + 2);
        if (close == std::string_view::npos) break;
        const std::string_view inner = line.substr(i + 2, close - i - 2);
        const std::size_t begin = lineStart + i;
        const std::size_t after = lineStart + close + 2;
        i = close + 1;
        if (inner.empty() || inner.size() > 200) continue;
        fn(begin, after, inner);
      }
    }
  }
}

// Separa "destino#ancla|alias"
struct MentionParts {
  std::string_view target;
  std::string_view anchor;  // incluye '#'
  std::string_view alias;   // incluye '|'
};

MentionParts splitMention(std::string_view inner) {
  MentionParts p;
  const std::size_t bar = inner.find('|');
  std::string_view head = inner;
  if (bar != std::string_view::npos) {
    p.alias = inner.substr(bar);
    head = inner.substr(0, bar);
  }
  const std::size_t hash = head.find('#');
  if (hash != std::string_view::npos) {
    p.anchor = head.substr(hash);
    head = head.substr(0, hash);
  }
  p.target = head;
  return p;
}

}  // namespace

std::vector<Mention> parseMentions(std::string_view body) {
  std::vector<Mention> out;
  forEachMention(body, [&](std::size_t, std::size_t, std::string_view inner) {
    const MentionParts p = splitMention(inner);
    Mention m;
    m.target = std::string(text::trim(p.target));
    if (!p.alias.empty()) m.alias = std::string(text::trim(p.alias.substr(1)));
    if (!m.target.empty()) out.push_back(std::move(m));
  });
  return out;
}

std::string rewriteMentions(std::string_view body,
                            const std::function<std::optional<std::string>(const std::string&)>& fn) {
  std::string out;
  std::size_t last = 0;
  forEachMention(body, [&](std::size_t begin, std::size_t end, std::string_view inner) {
    const MentionParts p = splitMention(inner);
    const std::string target(text::trim(p.target));
    if (target.empty()) return;
    const auto replacement = fn(target);
    if (!replacement) return;
    out.append(body.substr(last, begin - last));
    out += "[[" + *replacement + std::string(p.anchor) + std::string(p.alias) + "]]";
    last = end;
  });
  out.append(body.substr(last));
  return out;
}

// ------------------------------------------------------------------------------------------ alta/baja

void Index::clear() {
  entities_.clear();
  pathToId_.clear();
  names_.clear();
  nameKeysOf_.clear();
  sortKey_.clear();
  tokensOf_.clear();
  postings_.clear();
  linksFull_ = typesDirty_ = true;
  ++revision_;
}

void Index::unindex(const std::string& id) {
  if (auto it = nameKeysOf_.find(id); it != nameKeysOf_.end()) {
    for (const auto& key : it->second) {
      auto& ids = names_[key];
      ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
      if (ids.empty()) names_.erase(key);
    }
    nameKeysOf_.erase(it);
  }
  if (auto it = tokensOf_.find(id); it != tokensOf_.end()) {
    for (const auto& tok : it->second) {
      if (auto p = postings_.find(tok); p != postings_.end()) {
        p->second.erase(id);
        if (p->second.empty()) postings_.erase(p);
      }
    }
    tokensOf_.erase(it);
  }
  sortKey_.erase(id);
}

namespace {
// Clave de orden de las listas: por nombre, salvo las aventuras, que van por su campo «order» (y luego por nombre).
std::string sortKeyOf(const Entity& e) {
  std::string key = text::foldAscii(e.name);
  if (e.type == "adventure" && e.fields.is_object()) {
    const auto it = e.fields.find("order");
    if (it != e.fields.end() && it->is_number()) {
      char buf[24];
      std::snprintf(buf, sizeof buf, "%08d ", static_cast<int>(it->get<double>()));
      key = buf + key;
    } else {
      key = "99999999 " + key;  // sin orden: al final
    }
  }
  return key;
}
}  // namespace

void Index::upsert(Entity entity) {
  const std::string id = entity.id;
  bool namesChanged = true;  // alta nueva, renombre, alias o tipo distintos => hay que recalcular enlaces y listas
  std::vector<std::string> oldKeys;
  if (auto old = entities_.find(id); old != entities_.end()) {
    namesChanged = old->second.name != entity.name || old->second.type != entity.type || old->second.aliases != entity.aliases ||
                   sortKeyOf(old->second) != sortKeyOf(entity);
    pathToId_.erase(old->second.path);
    unindex(id);
  }
  // nombres
  std::vector<std::string> keys;
  keys.push_back(text::foldAscii(entity.name));
  for (const auto& a : entity.aliases) keys.push_back(text::foldAscii(a));
  keys.erase(std::remove(keys.begin(), keys.end(), std::string{}), keys.end());
  std::sort(keys.begin(), keys.end());
  keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
  for (const auto& k : keys) names_[k].push_back(id);
  nameKeysOf_[id] = std::move(keys);
  sortKey_[id] = sortKeyOf(entity);

  // búsqueda
  std::set<std::string> toks;
  auto add = [&](std::string_view s) {
    for (auto& t : text::tokenize(text::foldAscii(s))) toks.insert(std::move(t));
  };
  add(entity.name);
  add(entity.summary);
  add(entity.body);
  for (const auto& a : entity.aliases) add(a);
  for (const auto& t : entity.tags) add(t);
  for (const auto& t : toks) postings_[t].insert(id);
  tokensOf_[id] = std::vector<std::string>(toks.begin(), toks.end());

  pathToId_[entity.path] = id;
  entities_[id] = std::move(entity);
  if (namesChanged) {
    linksFull_ = typesDirty_ = true;
  } else {
    linkDirtySources_.insert(id);  // solo cambió el cuerpo/links: actualización incremental
  }
  ++revision_;
}

bool Index::remove(const std::string& id) {
  auto it = entities_.find(id);
  if (it == entities_.end()) return false;
  pathToId_.erase(it->second.path);
  unindex(id);
  entities_.erase(it);
  linksFull_ = typesDirty_ = true;
  ++revision_;
  return true;
}

// ------------------------------------------------------------------------------------------ consultas

const Entity* Index::find(const std::string& id) const {
  const auto it = entities_.find(id);
  return it == entities_.end() ? nullptr : &it->second;
}

const Entity* Index::findByPath(const std::string& path) const {
  const auto it = pathToId_.find(path);
  return it == pathToId_.end() ? nullptr : find(it->second);
}

std::vector<const Entity*> Index::all() const {
  std::vector<const Entity*> out;
  out.reserve(entities_.size());
  for (const auto& [id, e] : entities_) out.push_back(&e);
  std::sort(out.begin(), out.end(), [&](const Entity* a, const Entity* b) {
    return sortKey_.at(a->id) < sortKey_.at(b->id);
  });
  return out;
}

void Index::rebuildTypeCache() const {
  byType_.clear();
  for (const auto& [id, e] : entities_) byType_[e.type].push_back(id);
  for (auto& [type, ids] : byType_) {
    std::sort(ids.begin(), ids.end(), [&](const std::string& a, const std::string& b) {
      const auto& ka = sortKey_.at(a);
      const auto& kb = sortKey_.at(b);
      return ka != kb ? ka < kb : a < b;
    });
  }
  typesDirty_ = false;
}

const std::vector<std::string>& Index::idsByType(const std::string& type) const {
  if (typesDirty_) rebuildTypeCache();
  const auto it = byType_.find(type);
  return it == byType_.end() ? kNoIds : it->second;
}

std::vector<std::string> Index::allTags() const {
  std::set<std::string> tags;
  for (const auto& [id, e] : entities_) tags.insert(e.tags.begin(), e.tags.end());
  return {tags.begin(), tags.end()};
}

Resolution Index::resolve(std::string_view textIn) const {
  Resolution r;
  const std::string key = text::foldAscii(text::trim(textIn));
  if (key.empty()) return r;
  if (entities_.contains(key)) {
    r.kind = Resolution::Kind::Unique;
    r.id = key;
    return r;
  }
  const auto it = names_.find(key);
  if (it == names_.end()) return r;
  if (it->second.size() == 1) {
    r.kind = Resolution::Kind::Unique;
    r.id = it->second.front();
  } else {
    r.kind = Resolution::Kind::Ambiguous;
    r.candidates = it->second;
  }
  return r;
}

std::vector<OutLink> Index::outLinks(const std::string& id) const {
  std::vector<OutLink> out;
  const Entity* e = find(id);
  if (!e) return out;
  for (const auto& l : e->links) out.push_back({l.kind, l.target, resolve(l.target)});
  std::set<std::string> seen;
  for (const auto& m : parseMentions(e->body)) {
    if (!seen.insert(text::foldAscii(m.target)).second) continue;
    out.push_back({"mention", m.target, resolve(m.target)});
  }
  return out;
}

void Index::addContrib(const std::string& from, bool sorted) const {
  std::set<std::pair<std::string, std::string>> seen;  // (destino, tipo)
  auto& mine = contrib_[from];
  for (const auto& l : outLinks(from)) {
    if (l.resolution.kind != Resolution::Kind::Unique) continue;
    if (!seen.insert({l.resolution.id, l.kind}).second) continue;
    mine.emplace_back(l.resolution.id, l.kind);
    auto& list = backlinks_[l.resolution.id];
    const BackLink bl{from, l.kind};
    if (!sorted) {
      list.push_back(bl);
    } else {
      const auto less = [&](const BackLink& a, const BackLink& b) {
        const auto& ka = sortKey_.at(a.from);
        const auto& kb = sortKey_.at(b.from);
        if (ka != kb) return ka < kb;
        return a.from != b.from ? a.from < b.from : a.kind < b.kind;  // orden total: estable entre recálculos
      };
      list.insert(std::upper_bound(list.begin(), list.end(), bl, less), bl);
    }
  }
}

void Index::removeContrib(const std::string& from) const {
  const auto it = contrib_.find(from);
  if (it == contrib_.end()) return;
  for (const auto& [to, kind] : it->second) {
    auto bl = backlinks_.find(to);
    if (bl == backlinks_.end()) continue;
    auto& list = bl->second;
    list.erase(std::remove_if(list.begin(), list.end(), [&](const BackLink& b) { return b.from == from && b.kind == kind; }),
               list.end());
    if (list.empty()) backlinks_.erase(bl);
  }
  contrib_.erase(it);
}

void Index::refreshLinks() const {
  if (linksFull_) {
    backlinks_.clear();
    contrib_.clear();
    linkDirtySources_.clear();
    for (const auto& [id, e] : entities_) addContrib(id, false);
    for (auto& [to, list] : backlinks_)
      std::sort(list.begin(), list.end(), [&](const BackLink& a, const BackLink& b) {
        const auto& ka = sortKey_.at(a.from);
        const auto& kb = sortKey_.at(b.from);
        if (ka != kb) return ka < kb;
        return a.from != b.from ? a.from < b.from : a.kind < b.kind;
      });
    linksFull_ = false;
  } else if (!linkDirtySources_.empty()) {
    for (const auto& id : linkDirtySources_) {
      removeContrib(id);
      if (entities_.contains(id)) addContrib(id, true);
    }
    linkDirtySources_.clear();
  }
}

const std::vector<BackLink>& Index::backlinks(const std::string& id) const {
  refreshLinks();
  const auto it = backlinks_.find(id);
  return it == backlinks_.end() ? kNoBacklinks : it->second;
}

std::vector<SearchHit> Index::search(std::string_view query, std::size_t limit) const {
  const std::string folded = text::foldAscii(query);
  const auto words = text::tokenize(folded);
  std::vector<SearchHit> out;
  if (words.empty()) return out;

  std::set<std::string> candidates;
  bool first = true;
  for (const auto& w : words) {
    std::set<std::string> matches;
    std::size_t terms = 0;
    for (auto it = postings_.lower_bound(w); it != postings_.end() && text::startsWith(it->first, w); ++it) {
      matches.insert(it->second.begin(), it->second.end());
      if (++terms >= 300) break;
    }
    if (first) {
      candidates = std::move(matches);
      first = false;
    } else {
      std::set<std::string> inter;
      std::set_intersection(candidates.begin(), candidates.end(), matches.begin(), matches.end(),
                            std::inserter(inter, inter.begin()));
      candidates = std::move(inter);
    }
    if (candidates.empty()) return out;
  }

  const std::string needle = std::string(text::trim(folded));
  for (const auto& id : candidates) {
    const std::string name = text::foldAscii(entities_.at(id).name);  // (la clave de orden puede llevar prefijo)
    int score = 0;
    if (name == needle) score = 100;
    else if (text::startsWith(name, needle)) score = 80;
    else if (name.find(needle) != std::string::npos) score = 60;
    else {
      score = 20;
      for (const auto& w : words)
        if (name.find(w) != std::string::npos) score += 10;
    }
    out.push_back({id, score});
  }
  std::sort(out.begin(), out.end(), [&](const SearchHit& a, const SearchHit& b) {
    return a.score != b.score ? a.score > b.score : sortKey_.at(a.id) < sortKey_.at(b.id);
  });
  if (out.size() > limit) out.resize(limit);
  return out;
}

std::vector<std::string> Index::suggestIds(std::string_view prefix, std::size_t limit) const {
  const std::string p = text::foldAscii(text::trim(prefix));
  std::vector<std::pair<int, std::string>> scored;
  for (const auto& [key, ids] : names_) {
    int score = -1;
    if (p.empty()) score = 0;
    else if (text::startsWith(key, p)) score = 2;
    else if (key.find(p) != std::string::npos) score = 1;
    if (score < 0) continue;
    for (const auto& id : ids) scored.push_back({score, id});
  }
  std::sort(scored.begin(), scored.end(), [&](const auto& a, const auto& b) {
    return a.first != b.first ? a.first > b.first : sortKey_.at(a.second) < sortKey_.at(b.second);
  });
  std::vector<std::string> out;
  for (const auto& [s, id] : scored) {
    if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    if (out.size() >= limit) break;
  }
  return out;
}

}  // namespace dw
