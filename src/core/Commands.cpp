#include "core/Commands.h"

#include "core/Project.h"

namespace dw {

void EditEntitiesCmd::doIt(Project& p) {
  for (auto& c : changes_) p.applyUpsert(c.after);
}

void EditEntitiesCmd::undo(Project& p) {
  for (auto it = changes_.rbegin(); it != changes_.rend(); ++it) p.applyUpsert(it->before);
}

bool EditEntitiesCmd::mergeWith(const Command& newer) {
  const auto* o = dynamic_cast<const EditEntitiesCmd*>(&newer);
  if (!o || mergeKey_.empty() || o->mergeKey_ != mergeKey_) return false;
  if (changes_.size() != 1 || o->changes_.size() != 1) return false;
  changes_[0].after = o->changes_[0].after;
  return true;
}

void MapEditCmd::doIt(Project& p) { p.applyMapDoc(mapId_, after_); }
void MapEditCmd::undo(Project& p) { p.applyMapDoc(mapId_, before_); }

bool MapEditCmd::mergeWith(const Command& newer) {
  const auto* o = dynamic_cast<const MapEditCmd*>(&newer);
  if (!o || mergeKey_.empty() || o->mergeKey_ != mergeKey_ || o->mapId_ != mapId_) return false;
  after_ = o->after_;
  return true;
}

void CreateEntityCmd::doIt(Project& p) { p.applyUpsert(entity_); }
void CreateEntityCmd::undo(Project& p) { p.applyRemove(entity_.id); }
void DeleteEntityCmd::doIt(Project& p) { p.applyRemove(entity_.id); }
void DeleteEntityCmd::undo(Project& p) { p.applyUpsert(entity_); }

}  // namespace dw
