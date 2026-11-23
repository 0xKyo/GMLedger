#include "core/Command.h"

namespace dw {

void CommandStack::push(std::unique_ptr<Command> cmd) {
  redo_.clear();
  if (!sealed_ && !undo_.empty() && undo_.back()->mergeWith(*cmd)) return;
  undo_.push_back(std::move(cmd));  // historial ilimitado, como un editor de imágenes
  sealed_ = false;
}

void CommandStack::undo(Project& project) {
  if (undo_.empty()) return;
  auto cmd = std::move(undo_.back());
  undo_.pop_back();
  cmd->undo(project);
  redo_.push_back(std::move(cmd));
  sealed_ = true;
}

void CommandStack::redo(Project& project) {
  if (redo_.empty()) return;
  auto cmd = std::move(redo_.back());
  redo_.pop_back();
  cmd->doIt(project);
  undo_.push_back(std::move(cmd));
  sealed_ = true;
}

void CommandStack::clear() {
  undo_.clear();
  redo_.clear();
  sealed_ = true;
}

void CommandStack::clearExternal() {
  auto drop = [](std::vector<std::unique_ptr<Command>>& v) {
    std::erase_if(v, [](const std::unique_ptr<Command>& c) { return !c->survivesExternalReload(); });
  };
  drop(undo_);
  drop(redo_);
  sealed_ = true;
}

}  // namespace dw
