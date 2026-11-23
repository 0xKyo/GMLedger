#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/Entity.h"

namespace dw {

struct Mention {
  std::string target;  // lo que va antes de '|' (y de '#')
  std::string alias;   // texto visible, si lo hay
};

// Extrae [[menciones]] del markdown (ignora bloques de código y `código en línea`).
std::vector<Mention> parseMentions(std::string_view body);

// Reescribe los destinos de las [[menciones]]: `fn` recibe el destino actual y devuelve el nuevo
// (o nullopt para dejarlo igual). Se conserva el alias (|texto) y el ancla (#sección).
std::string rewriteMentions(std::string_view body,
                            const std::function<std::optional<std::string>(const std::string& target)>& fn);

struct Resolution {
  enum class Kind { None, Unique, Ambiguous } kind = Kind::None;
  std::string id;                       // si Unique
  std::vector<std::string> candidates;  // si Ambiguous
};

struct OutLink {
  std::string kind;  // "mention" o el tipo explícito (member_of, ally, ...)
  std::string target;
  Resolution resolution;
};

struct BackLink {
  std::string from;
  std::string kind;
};

struct SearchHit {
  std::string id;
  int score = 0;
};

// Modelo en memoria de toda la campaña + índices derivados (nombres, links, backlinks, búsqueda).
// Nada de esto se persiste: se reconstruye al abrir el proyecto.
class Index {
 public:
  void clear();
  void upsert(Entity entity);
  bool remove(const std::string& id);

  std::size_t size() const { return entities_.size(); }
  // Se incrementa con cada alta/modificación/baja: permite cachear cálculos derivados (p. ej. el grafo).
  std::uint64_t revision() const { return revision_; }
  const Entity* find(const std::string& id) const;
  const Entity* findByPath(const std::string& path) const;
  std::vector<const Entity*> all() const;
  // ids ordenados por nombre (sin acentos); la lista se cachea.
  const std::vector<std::string>& idsByType(const std::string& type) const;
  std::vector<std::string> allTags() const;

  Resolution resolve(std::string_view text) const;
  std::vector<OutLink> outLinks(const std::string& id) const;
  const std::vector<BackLink>& backlinks(const std::string& id) const;

  // Búsqueda AND por palabras con prefijo, sin acentos ni mayúsculas.
  std::vector<SearchHit> search(std::string_view query, std::size_t limit = 100) const;

  // Nombres de entidades que empiezan con el prefijo (autocompletado de [[ ).
  std::vector<std::string> suggestIds(std::string_view prefix, std::size_t limit = 12) const;

 private:
  void unindex(const std::string& id);
  void refreshLinks() const;
  void addContrib(const std::string& from, bool sorted) const;
  void removeContrib(const std::string& from) const;
  void rebuildTypeCache() const;

  std::unordered_map<std::string, Entity> entities_;
  std::unordered_map<std::string, std::string> pathToId_;
  std::unordered_map<std::string, std::vector<std::string>> names_;  // nombre/alias normalizado -> ids
  std::unordered_map<std::string, std::vector<std::string>> nameKeysOf_;
  std::unordered_map<std::string, std::string> sortKey_;
  std::unordered_map<std::string, std::vector<std::string>> tokensOf_;
  std::map<std::string, std::set<std::string>> postings_;  // palabra -> ids

  mutable bool linksFull_ = true;
  mutable std::set<std::string> linkDirtySources_;
  mutable std::unordered_map<std::string, std::vector<BackLink>> backlinks_;
  mutable std::unordered_map<std::string, std::vector<std::pair<std::string, std::string>>> contrib_;  // origen -> (destino, tipo)
  std::uint64_t revision_ = 0;
  mutable bool typesDirty_ = true;
  mutable std::unordered_map<std::string, std::vector<std::string>> byType_;
  static const std::vector<BackLink> kNoBacklinks;
  static const std::vector<std::string> kNoIds;
};

}  // namespace dw
