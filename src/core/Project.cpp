#include "core/Project.h"
#include "i18n/I18n.h"

#include <algorithm>

#include "core/Commands.h"
#include "store/EntityFile.h"
#include "store/Yaml.h"
#include "util/Log.h"
#include "util/Paths.h"
#include "util/Text.h"

namespace dw {

namespace fs = std::filesystem;

namespace {
constexpr int kFormatVersion = 1;
constexpr auto kSaveDelay = std::chrono::milliseconds(500);
}  // namespace

// ------------------------------------------------------------------------------------------ crear / abrir

std::unique_ptr<Project> Project::create(const fs::path& root, std::string_view name, std::string& error) {
  std::error_code ec;
  fs::create_directories(root, ec);
  if (ec) {
    error = std::string(i18n::tr("No se pudo crear la carpeta: ")) + ec.message();
    return nullptr;
  }
  const fs::path cfg = root / "campaign.yaml";
  if (!fs::exists(cfg, ec)) {
    Json j = Json::object();
    j["format"] = kFormatVersion;
    j["name"] = std::string(name);
    if (!Store::writeAtomic(cfg, yaml::dump(j), error)) return nullptr;
  }
  return open(root, error);
}

std::unique_ptr<Project> Project::open(const fs::path& root, std::string& error, StoreOptions options) {
  std::unique_ptr<Project> p(new Project(root));
  if (!p->load(error, options)) return nullptr;
  return p;
}

bool Project::load(std::string& error, StoreOptions options) {
  const auto cfgText = Store::readText(root_ / "campaign.yaml");
  if (!cfgText) {
    error = i18n::tr("La carpeta no es un proyecto (falta campaign.yaml)");
    return false;
  }
  auto cfg = yaml::parse(*cfgText);
  if (!cfg.ok()) {
    error = std::string(i18n::tr("campaign.yaml inválido: ")) + cfg.error;
    return false;
  }
  config_ = cfg.value;
  if (config_.contains("format") && config_["format"].is_number_integer() &&
      config_["format"].get<int>() > kFormatVersion) {
    error = i18n::tr("El proyecto usa un formato más nuevo que esta versión de la app");
    return false;
  }
  name_ = config_.contains("name") && config_["name"].is_string() ? config_["name"].get<std::string>()
                                                                  : paths::toUtf8(root_.filename());

  store_ = std::make_unique<Store>(root_, options);
  const auto t0 = std::chrono::steady_clock::now();
  ScanResult scan = store_->scan();
  warnings_ = std::move(scan.warnings);
  for (auto& loaded : scan.entities) {
    if (index_.find(loaded.entity.id)) {
      warnings_.push_back("id duplicado '" + loaded.entity.id + "' en " + loaded.entity.path + " (se ignora)");
      continue;
    }
    const std::string id = loaded.entity.id;
    index_.upsert(std::move(loaded.entity));
    if (loaded.needsRewrite) markDirty(id);
  }
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  logger::info("Proyecto '{}': {} entidades en {} ms", name_, index_.size(), ms);
  for (const auto& w : warnings_) logger::warn("{}", w);
  if (options.autoBackup) store_->requestBackup();
  return true;
}

Project::~Project() {
  if (store_) {
    flush(true);
    store_.reset();
  }
}

// ------------------------------------------------------------------------------------------ rutas e ids

std::string Project::uniquePath(const std::string& type, const std::string& name, const std::string& selfId) const {
  const std::string folder = folderForType(type);
  const std::string slug = text::slugify(name);
  for (int n = 1;; ++n) {
    const std::string cand = folder + "/" + slug + (n > 1 ? "-" + std::to_string(n) : "") + ".md";
    const Entity* e = index_.findByPath(cand);
    if (e) {
      if (e->id == selfId) return cand;
      continue;
    }
    std::error_code ec;
    if (!fs::exists(root_ / paths::fromUtf8(cand), ec)) return cand;
  }
}

// ------------------------------------------------------------------------------------------ mutaciones

void Project::execute(std::unique_ptr<Command> cmd) {
  cmd->doIt(*this);
  stack_.push(std::move(cmd));
}

void Project::undo() { stack_.undo(*this); }
void Project::redo() { stack_.redo(*this); }

std::string Project::createEntity(std::string_view type, std::string_view name) {
  Entity e;
  e.type = std::string(type);
  e.name = std::string(text::trim(name));
  if (e.name.empty()) e.name = i18n::tr("Sin nombre");
  do {
    e.id = text::slugify(e.name) + "-" + text::randomHex(4);
  } while (index_.find(e.id));
  e.body = "# " + e.name + "\n\n";
  e.path = uniquePath(e.type, e.name, e.id);
  const std::string id = e.id;
  execute(std::make_unique<CreateEntityCmd>(std::move(e)));
  stack_.seal();
  return id;
}

bool Project::editEntity(Entity after, const std::string& mergeKey) {
  const Entity* cur = index_.find(after.id);
  if (!cur) return false;
  after.path = after.name != cur->name ? uniquePath(after.type, after.name, after.id) : cur->path;
  if (after == *cur) return false;
  std::vector<EditEntitiesCmd::Change> changes;
  changes.push_back({*cur, std::move(after)});
  const std::string label = std::string(i18n::tr("Editar ")) + cur->name;
  execute(std::make_unique<EditEntitiesCmd>(std::move(changes), label, mergeKey));
  return true;
}

bool Project::renameEntity(const std::string& id, const std::string& newNameIn) {
  const Entity* cur = index_.find(id);
  const std::string newName(text::trim(newNameIn));
  if (!cur || newName.empty() || newName == cur->name) return false;

  const std::string oldKey = text::foldAscii(cur->name);
  const std::string oldName = cur->name;
  const bool sameKey = text::foldAscii(newName) == oldKey;

  std::vector<EditEntitiesCmd::Change> changes;
  Entity renamed = *cur;
  renamed.name = newName;
  renamed.path = uniquePath(renamed.type, newName, id);
  changes.push_back({*cur, std::move(renamed)});

  // Reescritura en cascada: solo lo que resolvía de forma única a esta entidad por su nombre
  if (!sameKey) {
    auto pointsHere = [&](const std::string& target) {
      if (text::foldAscii(text::trim(target)) != oldKey) return false;
      const Resolution r = index_.resolve(target);
      return r.kind == Resolution::Kind::Unique && r.id == id;
    };
    for (const Entity* other : index_.all()) {
      Entity copy = *other;
      bool changed = false;
      std::string newBody = rewriteMentions(copy.body, [&](const std::string& t) -> std::optional<std::string> {
        if (pointsHere(t)) {
          changed = true;
          return newName;
        }
        return std::nullopt;
      });
      for (auto& l : copy.links) {
        if (pointsHere(l.target)) {
          l.target = newName;
          changed = true;
        }
      }
      if (!changed) continue;
      copy.body = std::move(newBody);
      if (other->id == id) {  // las auto-referencias van dentro del mismo cambio
        changes[0].after.body = copy.body;
        changes[0].after.links = copy.links;
        continue;
      }
      changes.push_back({*other, std::move(copy)});
    }
  }
  const std::size_t touched = changes.size() - 1;
  std::string label = std::string(i18n::tr("Renombrar ")) + oldName + " → " + newName;
  if (touched > 0) label += " (" + std::to_string(touched) + " " + i18n::tr("enlaces reescritos en otras entidades") + ")";
  execute(std::make_unique<EditEntitiesCmd>(std::move(changes), label));
  stack_.seal();
  return true;
}

std::pair<int, int> Project::bulkAdd(std::vector<Entity> entities, bool overwrite) {
  int created = 0, skipped = 0;
  for (auto& e : entities) {
    if (const Entity* old = index_.find(e.id)) {
      if (!overwrite) {
        ++skipped;
        continue;
      }
      e.path = old->path;
    } else {
      e.path = uniquePath(e.type, e.name, e.id);
    }
    applyUpsert(std::move(e));
    ++created;
  }
  stack_.clear();
  return {created, skipped};
}

void Project::deleteEntity(const std::string& id) {
  const Entity* cur = index_.find(id);
  if (!cur) return;
  execute(std::make_unique<DeleteEntityCmd>(*cur));
  stack_.seal();
}

// ------------------------------------------------------------------------------------------ aplicar al modelo

void Project::markDirty(const std::string& id) {
  dirty_.insert(id);
  lastChange_ = std::chrono::steady_clock::now();
}

void Project::applyUpsert(Entity entity) {
  const std::string id = entity.id;
  if (const Entity* old = index_.find(id); old && old->path != entity.path)
    pendingRemoval_.push_back({old->path, false});
  index_.upsert(std::move(entity));
  markDirty(id);
}

void Project::applyRemove(const std::string& id) {
  const Entity* old = index_.find(id);
  if (!old) return;
  pendingRemoval_.push_back({old->path, true});
  dirty_.erase(id);
  index_.remove(id);
  lastChange_ = std::chrono::steady_clock::now();
}

// ------------------------------------------------------------------------------------------ archivos auxiliares

std::optional<std::string> Project::readText(const std::string& relPath) const {
  return Store::readText(root_ / paths::fromUtf8(relPath));
}

void Project::writeText(const std::string& relPath, const std::string& content) {
  store_->writeFile(relPath, content);
}

std::string Project::importAsset(const fs::path& source, std::string& error) {
  std::error_code ec;
  if (!fs::is_regular_file(source, ec)) {
    error = std::string(i18n::tr("No es un archivo: ")) + paths::toUtf8(source);
    return {};
  }
  const fs::path assets = root_ / "assets";
  // Si ya está dentro de assets/, se usa tal cual
  const fs::path rel = fs::relative(source, assets, ec);
  if (!ec && !rel.empty() && *rel.begin() != "..") return "assets/" + paths::toGenericUtf8(rel);

  fs::create_directories(assets, ec);
  const std::string stem = text::slugify(paths::toUtf8(source.stem()));
  const std::string ext = paths::toUtf8(source.extension());
  for (int n = 1;; ++n) {
    const std::string name = stem + (n > 1 ? "-" + std::to_string(n) : "") + ext;
    const fs::path dst = assets / paths::fromUtf8(name);
    if (fs::exists(dst, ec)) continue;
    fs::copy_file(source, dst, ec);
    if (ec) {
      error = std::string(i18n::tr("No se pudo copiar: ")) + ec.message();
      return {};
    }
    return "assets/" + name;
  }
}

// ------------------------------------------------------------------------------------------ mapas

std::string Project::mapDataPath(const std::string& entityId) const {
  const Entity* e = index_.find(entityId);
  if (!e || e->type != "map") return {};
  if (e->fields.is_object() && e->fields.contains("map_data") && e->fields["map_data"].is_string())
    return e->fields["map_data"].get<std::string>();
  return {};
}

std::string Project::createMapEntity(std::string_view name, MapDoc doc) {
  Entity e;
  e.type = "map";
  e.name = std::string(text::trim(name));
  if (e.name.empty()) e.name = i18n::tr("Mapa");
  do {
    e.id = text::slugify(e.name) + "-" + text::randomHex(4);
  } while (index_.find(e.id));
  e.path = uniquePath("map", e.name, e.id);
  e.body = "# " + e.name + "\n\n";
  e.portrait = doc.image;
  const std::string dataPath = e.path.substr(0, e.path.size() - 3) + ".map.json";
  e.fields["map_data"] = dataPath;

  const std::string id = e.id;
  maps_[id] = std::move(doc);
  dirtyMaps_.insert(id);
  execute(std::make_unique<CreateEntityCmd>(std::move(e)));
  stack_.seal();
  return id;
}

std::string Project::createMap(std::string_view name, const std::string& imageRel, int imageW, int imageH) {
  MapDoc doc;
  doc.image = imageRel;
  doc.imageW = imageW;
  doc.imageH = imageH;
  return createMapEntity(name, std::move(doc));
}

std::string Project::createHexMap(std::string_view name, int cols, int rows, float hexSize, const std::string& style) {
  MapDoc doc;
  doc.hex.init(cols, rows, hexSize, style);
  doc.scale.unit = "km";
  doc.syncHexExtent();
  return createMapEntity(name, std::move(doc));
}

const MapDoc* Project::mapDoc(const std::string& entityId) {
  if (const auto it = maps_.find(entityId); it != maps_.end()) return &it->second;
  const std::string path = mapDataPath(entityId);
  if (path.empty()) return nullptr;
  MapDoc doc;
  if (const auto txt = readText(path)) {
    try {
      doc = MapDoc::fromJson(Json::parse(*txt));
    } catch (const std::exception& ex) {
      logger::error("{}: JSON inválido ({})", path, ex.what());
    }
  }
  if (doc.image.empty()) {
    const Entity* e = index_.find(entityId);
    if (e) doc.image = e->portrait;
  }
  return &(maps_[entityId] = std::move(doc));
}

void Project::editMap(const std::string& entityId, MapDoc after, const std::string& label,
                      const std::string& mergeKey) {
  const MapDoc* cur = mapDoc(entityId);
  if (!cur || *cur == after) return;
  execute(std::make_unique<MapEditCmd>(entityId, *cur, std::move(after), i18n::tr(label), mergeKey));
}

void Project::applyMapDoc(const std::string& entityId, MapDoc doc) {
  maps_[entityId] = std::move(doc);
  dirtyMaps_.insert(entityId);
  lastChange_ = std::chrono::steady_clock::now();
}

// ------------------------------------------------------------------------------------------ encuentros

std::vector<std::string> Project::encounterNames() const {
  std::vector<std::string> out;
  std::error_code ec;
  const fs::path dir = root_ / "party" / "encounters";
  for (const auto& d : fs::directory_iterator(dir, ec)) {
    if (d.path().extension() != ".json") continue;
    out.push_back(paths::toUtf8(d.path().stem()));
  }
  std::sort(out.begin(), out.end());
  return out;
}

std::optional<Encounter> Project::loadEncounter(const std::string& name) const {
  const auto txt = readText("party/encounters/" + name + ".json");
  if (!txt) return std::nullopt;
  try {
    return Encounter::fromJson(Json::parse(*txt));
  } catch (...) {
    return std::nullopt;
  }
}

void Project::saveEncounter(const Encounter& encounter) {
  writeText("party/encounters/" + text::slugify(encounter.name) + ".json", encounter.toJson().dump(2) + "\n");
}

void Project::deleteEncounter(const std::string& name) {
  store_->removeFile("party/encounters/" + name + ".json", true);
}

// ------------------------------------------------------------------------------------------ guardado

void Project::flush(bool wait) {
  for (const auto& id : dirtyMaps_) {
    const std::string path = mapDataPath(id);
    const auto it = maps_.find(id);
    if (!path.empty() && it != maps_.end()) store_->writeFile(path, it->second.toJson().dump(2) + "\n");
  }
  dirtyMaps_.clear();
  for (const auto& r : pendingRemoval_)
    if (!index_.findByPath(r.path)) store_->removeFile(r.path, r.toTrash);
  pendingRemoval_.clear();
  for (const auto& id : dirty_)
    if (const Entity* e = index_.find(id)) store_->writeFile(e->path, serializeEntity(*e));
  dirty_.clear();
  if (wait) store_->flush();
}

void Project::update() {
  for (const auto& ev : store_->drainEvents()) handleExternal(ev);
  if (hasUnsavedChanges() && std::chrono::steady_clock::now() - lastChange_ >= kSaveDelay) flush(false);
}

// ------------------------------------------------------------------------------------------ cambios externos

void Project::handleExternal(const FsEvent& ev) {
  auto addConflict = [&](const std::string& id, const std::string& path, bool deleted) {
    for (auto& c : conflicts_)
      if (c.id == id) {
        c.deletedExternally = deleted;
        return;
      }
    conflicts_.push_back({id, path, deleted});
    logger::warn("Conflicto: '{}' cambió en disco con cambios locales sin guardar", path);
  };

  if (ev.kind == FsEvent::Kind::Removed) {
    const Entity* e = index_.findByPath(ev.path);
    if (!e) return;
    const std::string id = e->id;
    if (dirty_.contains(id)) {
      addConflict(id, ev.path, true);
    } else {
      index_.remove(id);
      stack_.clearExternal();
      logger::info("Eliminada externamente: {}", ev.path);
    }
    return;
  }

  std::string err;
  auto loaded = store_->loadFile(ev.path, err);
  if (!loaded) {
    if (!err.empty()) logger::warn("{}: {}", ev.path, err);
    return;
  }
  Entity& ext = loaded->entity;
  if (loaded->needsRewrite) {
    // archivo nuevo sin id: lo adoptamos y lo reescribimos con id
    index_.upsert(ext);
    markDirty(ext.id);
    return;
  }
  const Entity* existing = index_.find(ext.id);
  if (existing && *existing == ext) return;  // sin diferencias reales
  if (existing && dirty_.contains(ext.id)) {
    addConflict(ext.id, ev.path, false);
    return;
  }
  index_.upsert(std::move(ext));
  stack_.clearExternal();  // los snapshots del historial ya no son confiables
  logger::info("Recargado desde disco: {}", ev.path);
}

void Project::resolveConflictReload(const std::string& id) {
  const auto it = std::find_if(conflicts_.begin(), conflicts_.end(), [&](const Conflict& c) { return c.id == id; });
  if (it == conflicts_.end()) return;
  const Conflict c = *it;
  conflicts_.erase(it);
  dirty_.erase(id);
  std::string err;
  auto loaded = c.deletedExternally ? std::nullopt : store_->loadFile(c.path, err);
  if (loaded) index_.upsert(std::move(loaded->entity));
  else index_.remove(id);
  stack_.clearExternal();
}

void Project::resolveConflictKeepMine(const std::string& id) {
  conflicts_.erase(std::remove_if(conflicts_.begin(), conflicts_.end(), [&](const Conflict& c) { return c.id == id; }),
                   conflicts_.end());
  markDirty(id);
}

}  // namespace dw
