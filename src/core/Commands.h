#pragma once
#include <utility>
#include <vector>

#include "core/Command.h"
#include "i18n/I18n.h"
#include "core/Entity.h"
#include "map/MapDoc.h"

namespace dw {

// Cambia una o varias entidades a la vez (snapshots antes/después).
class EditEntitiesCmd : public Command {
 public:
  struct Change {
    Entity before;
    Entity after;
  };
  EditEntitiesCmd(std::vector<Change> changes, std::string label, std::string mergeKey = {})
      : changes_(std::move(changes)), label_(std::move(label)), mergeKey_(std::move(mergeKey)) {}

  void doIt(Project& p) override;
  void undo(Project& p) override;
  std::string label() const override { return label_; }
  bool mergeWith(const Command& newer) override;

 private:
  std::vector<Change> changes_;
  std::string label_;
  std::string mergeKey_;
};

class MapEditCmd : public Command {
 public:
  MapEditCmd(std::string mapId, MapDoc before, MapDoc after, std::string label, std::string mergeKey)
      : mapId_(std::move(mapId)),
        before_(std::move(before)),
        after_(std::move(after)),
        label_(std::move(label)),
        mergeKey_(std::move(mergeKey)) {}
  void doIt(Project& p) override;
  void undo(Project& p) override;
  std::string label() const override { return label_; }
  bool mergeWith(const Command& newer) override;
  bool survivesExternalReload() const override { return true; }

 private:
  std::string mapId_;
  MapDoc before_, after_;
  std::string label_;
  std::string mergeKey_;
};

class CreateEntityCmd : public Command {
 public:
  explicit CreateEntityCmd(Entity e) : entity_(std::move(e)) {}
  void doIt(Project& p) override;
  void undo(Project& p) override;
  std::string label() const override { return std::string(i18n::tr("Crear ")) + entity_.name; }

 private:
  Entity entity_;
};

class DeleteEntityCmd : public Command {
 public:
  explicit DeleteEntityCmd(Entity e) : entity_(std::move(e)) {}
  void doIt(Project& p) override;
  void undo(Project& p) override;
  std::string label() const override { return std::string(i18n::tr("Eliminar ")) + entity_.name; }

 private:
  Entity entity_;
};

}  // namespace dw
