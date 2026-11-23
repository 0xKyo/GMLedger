#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "core/Entity.h"

namespace dw {

struct LoadedEntity {
  Entity entity;
  bool needsRewrite = false;  // se le asignó un id: conviene guardarlo
};

struct ScanResult {
  std::vector<LoadedEntity> entities;
  std::vector<std::string> warnings;
};

struct FsEvent {
  enum class Kind { Added, Changed, Removed } kind;
  std::string path;  // relativa, con '/'
};

struct StoreOptions {
  bool watch = true;
  std::chrono::milliseconds pollInterval{1500};
  bool autoBackup = true;
  std::chrono::minutes backupEvery{15};
  int backupKeep = 10;
};

// Único punto de acceso al disco. Las escrituras/borrados/backups se ejecutan en un hilo de I/O;
// el watcher (por sondeo de mtimes, portable) también.
class Store {
 public:
  Store(std::filesystem::path root, StoreOptions options = {});
  ~Store();
  Store(const Store&) = delete;
  Store& operator=(const Store&) = delete;

  const std::filesystem::path& root() const { return root_; }

  // Lectura síncrona del proyecto completo.
  ScanResult scan();
  std::optional<LoadedEntity> loadFile(const std::string& relPath, std::string& error);

  // Asíncronas (cola de I/O). Las rutas son relativas al proyecto.
  void writeFile(std::string relPath, std::string content);
  void removeFile(std::string relPath, bool toTrash);
  void requestBackup();

  // Espera a que la cola termine (para cerrar o en tests).
  void flush();

  // Cambios hechos fuera de la app desde la última llamada.
  std::vector<FsEvent> drainEvents();

  static bool writeAtomic(const std::filesystem::path& abs, std::string_view content, std::string& error);
  static std::optional<std::string> readText(const std::filesystem::path& abs);

 private:
  struct Stamp {
    std::int64_t mtime = 0;
    std::uintmax_t size = 0;
    bool operator==(const Stamp&) const = default;
  };

  void workerLoop();
  void post(std::function<void()> job);
  void poll();
  void runBackup();
  Stamp stampOf(const std::filesystem::path& abs, std::error_code& ec) const;
  template <class Fn>
  void forEachMarkdown(Fn&& fn) const;

  std::filesystem::path root_;
  StoreOptions options_;

  std::mutex mutex_;  // cola, known_, events_
  std::condition_variable cv_;
  std::condition_variable idleCv_;
  std::deque<std::function<void()>> jobs_;
  bool busy_ = false;
  bool stop_ = false;
  bool watching_ = false;

  std::unordered_map<std::string, Stamp> known_;
  std::vector<FsEvent> events_;
  std::atomic<bool> dirtySinceBackup_{false};

  std::thread worker_;
};

}  // namespace dw
