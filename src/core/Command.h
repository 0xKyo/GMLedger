#pragma once
#include <memory>
#include <string>
#include <vector>

namespace dw {

class Project;

// Toda mutación del modelo es un Command: se puede deshacer y rehacer.
class Command {
 public:
  virtual ~Command() = default;
  virtual void doIt(Project& project) = 0;
  virtual void undo(Project& project) = 0;
  virtual std::string label() const = 0;
  // Fusiona un comando posterior (p. ej. teclas sucesivas en el mismo campo). `newer` ya fue aplicado.
  virtual bool mergeWith(const Command& newer) {
    (void)newer;
    return false;
  }
  // true si el comando no depende de archivos de entidades: sobrevive a recargas externas desde disco.
  virtual bool survivesExternalReload() const { return false; }
};

class CommandStack {
 public:
  // `cmd` ya fue ejecutado. Si se puede fusionar con el último, se descarta.
  void push(std::unique_ptr<Command> cmd);
  bool canUndo() const { return !undo_.empty(); }
  bool canRedo() const { return !redo_.empty(); }
  std::string undoLabel() const { return undo_.empty() ? std::string{} : undo_.back()->label(); }
  std::string redoLabel() const { return redo_.empty() ? std::string{} : redo_.back()->label(); }
  void undo(Project& project);
  void redo(Project& project);
  void seal() { sealed_ = true; }  // el próximo comando no se fusiona con el anterior
  void clear();
  void clearExternal();  // tras un cambio externo en disco: descarta solo lo que ya no es confiable (los mapas se conservan)

 private:
  std::vector<std::unique_ptr<Command>> undo_;
  std::vector<std::unique_ptr<Command>> redo_;
  bool sealed_ = true;
};

}  // namespace dw
