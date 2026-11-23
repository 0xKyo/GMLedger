#pragma once
#include <chrono>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/Command.h"
#include <optional>
#include <unordered_map>

#include "core/Entity.h"
#include "core/FieldDefs.h"
#include "index/Index.h"
#include "map/MapDoc.h"
#include "party/Encounter.h"
#include "store/Store.h"

namespace dw {

// Entidad con cambios locales sin guardar que además cambió (o desapareció) en disco.
struct Conflict {
  std::string id;
  std::string path;
  bool deletedExternally = false;
};

// Una campaña abierta: carpeta de texto plano + modelo en memoria + índice + undo/redo.
class Project {
 public:
  static std::unique_ptr<Project> create(const std::filesystem::path& root, std::string_view name,
                                         std::string& error);
  static std::unique_ptr<Project> open(const std::filesystem::path& root, std::string& error,
                                       StoreOptions options = {});
  ~Project();
  Project(const Project&) = delete;
  Project& operator=(const Project&) = delete;

  const std::filesystem::path& root() const { return root_; }
  const std::string& name() const { return name_; }
  const Index& index() const { return index_; }
  Store& store() { return *store_; }
  const std::vector<std::string>& warnings() const { return warnings_; }

  // ---- mutaciones (todas deshacibles)
  std::string createEntity(std::string_view type, std::string_view name);
  // `mergeKey` no vacío: ediciones seguidas con la misma clave se agrupan en un solo paso de undo.
  bool editEntity(Entity after, const std::string& mergeKey = {});
  // Renombra y reescribe [[menciones]] y links tipados que apuntaban al nombre anterior.
  bool renameEntity(const std::string& id, const std::string& newName);
  void deleteEntity(const std::string& id);

  void execute(std::unique_ptr<Command> cmd);
  void undo();
  void redo();
  void sealMerge() { stack_.seal(); }
  const CommandStack& history() const { return stack_; }

  // Alta masiva sin historial de undo (importadores). Devuelve {creadas, omitidas}.
  std::pair<int, int> bulkAdd(std::vector<Entity> entities, bool overwrite);

  // ---- configuración de la campaña (campaign.yaml)
  const Json& config() const { return config_; }
  std::vector<FieldDef> fieldDefs(const std::string& type) const { return fieldDefsFor(config_, type); }
  std::vector<LinkKindDef> linkKinds() const { return linkKindsFor(config_); }

  // ---- archivos auxiliares (texto plano)
  std::optional<std::string> readText(const std::string& relPath) const;
  void writeText(const std::string& relPath, const std::string& content);
  // Copia un archivo externo (imagen) a assets/ con nombre único. Devuelve la ruta relativa o "" si falla.
  std::string importAsset(const std::filesystem::path& source, std::string& error);

  // ---- mapas (entidad `map` + <mapa>.map.json)
  std::string createMap(std::string_view name, const std::string& imageRel, int imageW, int imageH);
  // Mapa esquemático de hexágonos (sin imagen de fondo): cols × rows celdas de radio `hexSize` px, todo mar.
  std::string createHexMap(std::string_view name, int cols, int rows, float hexSize, const std::string& style = "classic");
  // Lazy: carga el sidecar la primera vez. nullptr si la entidad no es un mapa.
  const MapDoc* mapDoc(const std::string& entityId);
  // Reemplaza el documento (deshacible). `mergeKey` agrupa ediciones continuas (arrastres, pinceladas).
  void editMap(const std::string& entityId, MapDoc after, const std::string& label, const std::string& mergeKey = {});
  void applyMapDoc(const std::string& entityId, MapDoc doc);  // uso interno de los comandos

  // ---- encuentros (party/encounters/*.json)
  std::vector<std::string> encounterNames() const;
  std::optional<Encounter> loadEncounter(const std::string& name) const;
  void saveEncounter(const Encounter& encounter);
  void deleteEncounter(const std::string& name);

  // ---- ciclo de vida
  void update();                   // llamar una vez por frame: guardado diferido + cambios externos
  void flush(bool wait = false);   // guarda ya lo pendiente
  bool hasUnsavedChanges() const { return !dirty_.empty() || !pendingRemoval_.empty() || !dirtyMaps_.empty(); }

  // ---- conflictos con ediciones externas
  const std::vector<Conflict>& conflicts() const { return conflicts_; }
  void resolveConflictReload(const std::string& id);   // descarta lo local, toma lo de disco
  void resolveConflictKeepMine(const std::string& id); // sobrescribe el disco con lo local

  // ---- uso interno de los comandos
  void applyUpsert(Entity entity);
  void applyRemove(const std::string& id);
  std::string uniquePath(const std::string& type, const std::string& name, const std::string& selfId) const;

 private:
  explicit Project(std::filesystem::path root) : root_(std::move(root)) {}
  bool load(std::string& error, StoreOptions options);
  void markDirty(const std::string& id);
  void handleExternal(const FsEvent& ev);

  struct Removal {
    std::string path;
    bool toTrash;
  };

  std::filesystem::path root_;
  std::string name_;
  Json config_ = Json::object();
  std::unique_ptr<Store> store_;
  Index index_;
  CommandStack stack_;
  std::vector<std::string> warnings_;

  std::unordered_map<std::string, MapDoc> maps_;  // por id de entidad
  std::set<std::string> dirtyMaps_;
  std::string mapDataPath(const std::string& entityId) const;
  std::string createMapEntity(std::string_view name, MapDoc doc);

  std::set<std::string> dirty_;
  std::vector<Removal> pendingRemoval_;
  std::chrono::steady_clock::time_point lastChange_{};
  std::vector<Conflict> conflicts_;
};

}  // namespace dw
