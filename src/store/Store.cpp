#include "store/Store.h"

#include <algorithm>
#include <fstream>
#include <set>

#include "store/EntityFile.h"
#include "util/Log.h"
#include "util/Paths.h"
#include "util/Text.h"

namespace dw {

namespace fs = std::filesystem;

namespace {

bool skipDirectory(const fs::path& p) {
  const std::string name = paths::toUtf8(p.filename());
  return name.empty() || name[0] == '.' || name == "assets";
}

}  // namespace

Store::Store(fs::path root, StoreOptions options) : root_(std::move(root)), options_(options) {
  worker_ = std::thread([this] { workerLoop(); });
}

Store::~Store() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) worker_.join();
}

// ------------------------------------------------------------------------------------------ I/O básico

std::optional<std::string> Store::readText(const fs::path& abs) {
  std::ifstream in(abs, std::ios::binary);
  if (!in) return std::nullopt;
  std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return normalizeNewlines(data);
}

bool Store::writeAtomic(const fs::path& abs, std::string_view content, std::string& error) {
  std::error_code ec;
  fs::create_directories(abs.parent_path(), ec);
  if (ec) {
    error = "no se pudo crear la carpeta: " + ec.message();
    return false;
  }
  fs::path tmp = abs;
  tmp += ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
      error = "no se pudo abrir " + paths::toUtf8(tmp);
      return false;
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.flush();
    if (!out) {
      error = "error de escritura en " + paths::toUtf8(tmp);
      return false;
    }
  }
  fs::rename(tmp, abs, ec);
  if (ec) {
    fs::remove(tmp, ec);
    error = "no se pudo renombrar a " + paths::toUtf8(abs);
    return false;
  }
  return true;
}

Store::Stamp Store::stampOf(const fs::path& abs, std::error_code& ec) const {
  Stamp s;
  const auto t = fs::last_write_time(abs, ec);
  if (ec) return s;
  s.mtime = static_cast<std::int64_t>(t.time_since_epoch().count());
  s.size = fs::file_size(abs, ec);
  return s;
}

template <class Fn>
void Store::forEachMarkdown(Fn&& fn) const {
  std::error_code ec;
  fs::recursive_directory_iterator it(root_, fs::directory_options::skip_permission_denied, ec);
  const fs::recursive_directory_iterator end;
  while (!ec && it != end) {
    const fs::directory_entry& entry = *it;
    std::error_code e2;
    if (entry.is_directory(e2)) {
      if (skipDirectory(entry.path())) it.disable_recursion_pending();
    } else if (entry.is_regular_file(e2) && entry.path().extension() == ".md") {
      fn(paths::toGenericUtf8(fs::relative(entry.path(), root_, e2)), entry.path());
    }
    it.increment(ec);
  }
}

// ------------------------------------------------------------------------------------------ lectura

ScanResult Store::scan() {
  ScanResult result;
  std::unordered_map<std::string, Stamp> stamps;
  forEachMarkdown([&](const std::string& rel, const fs::path& abs) {
    std::error_code ec;
    stamps[rel] = stampOf(abs, ec);
    const auto text = readText(abs);
    if (!text) {
      result.warnings.push_back("No se pudo leer " + rel);
      return;
    }
    ParseOutcome parsed = parseEntityFile(*text, rel);
    if (!parsed.error.empty()) {
      result.warnings.push_back(rel + ": " + parsed.error);
      return;
    }
    if (!parsed.entity) return;  // .md sin frontmatter: no es una entidad
    result.entities.push_back({std::move(*parsed.entity), parsed.assignedId});
  });
  {
    std::lock_guard lock(mutex_);
    known_ = std::move(stamps);
    watching_ = options_.watch;
  }
  return result;
}

std::optional<LoadedEntity> Store::loadFile(const std::string& relPath, std::string& error) {
  const auto text = readText(root_ / paths::fromUtf8(relPath));
  if (!text) {
    error = "no se pudo leer " + relPath;
    return std::nullopt;
  }
  ParseOutcome parsed = parseEntityFile(*text, relPath);
  if (!parsed.error.empty()) {
    error = parsed.error;
    return std::nullopt;
  }
  if (!parsed.entity) return std::nullopt;
  return LoadedEntity{std::move(*parsed.entity), parsed.assignedId};
}

// ------------------------------------------------------------------------------------------ escritura

void Store::post(std::function<void()> job) {
  {
    std::lock_guard lock(mutex_);
    jobs_.push_back(std::move(job));
  }
  cv_.notify_all();
}

void Store::writeFile(std::string relPath, std::string content) {
  post([this, relPath = std::move(relPath), content = std::move(content)] {
    const fs::path abs = root_ / paths::fromUtf8(relPath);
    std::string err;
    if (!writeAtomic(abs, content, err)) {
      logger::error("Escritura fallida ({}): {}", relPath, err);
      return;
    }
    std::error_code ec;
    const Stamp s = stampOf(abs, ec);
    {
      std::lock_guard lock(mutex_);
      known_[relPath] = s;  // evita que el watcher tome nuestra propia escritura como externa
    }
    dirtySinceBackup_ = true;
  });
}

void Store::removeFile(std::string relPath, bool toTrash) {
  post([this, relPath = std::move(relPath), toTrash] {
    const fs::path abs = root_ / paths::fromUtf8(relPath);
    std::error_code ec;
    if (fs::exists(abs, ec)) {
      if (toTrash) {
        const fs::path trash = root_ / ".trash";
        fs::create_directories(trash, ec);
        const fs::path dst = trash / paths::fromUtf8(text::timestampCompact() + "-" +
                                                      paths::toUtf8(abs.filename()));
        fs::rename(abs, dst, ec);
        if (ec) logger::error("No se pudo mover a la papelera: {} ({})", relPath, ec.message());
      } else {
        fs::remove(abs, ec);
        if (ec) logger::error("No se pudo borrar: {} ({})", relPath, ec.message());
      }
      dirtySinceBackup_ = true;
    }
    std::lock_guard lock(mutex_);
    known_.erase(relPath);
  });
}

void Store::requestBackup() {
  post([this] { runBackup(); });
}

void Store::flush() {
  std::unique_lock lock(mutex_);
  idleCv_.wait(lock, [&] { return jobs_.empty() && !busy_; });
}

std::vector<FsEvent> Store::drainEvents() {
  std::lock_guard lock(mutex_);
  std::vector<FsEvent> out;
  out.swap(events_);
  return out;
}

// ------------------------------------------------------------------------------------------ hilo de I/O

void Store::workerLoop() {
  auto lastPoll = std::chrono::steady_clock::now();
  auto lastBackup = lastPoll;
  std::unique_lock lock(mutex_);
  while (true) {
    cv_.wait_for(lock, std::chrono::milliseconds(100), [&] { return stop_ || !jobs_.empty(); });
    while (!jobs_.empty()) {
      auto job = std::move(jobs_.front());
      jobs_.pop_front();
      busy_ = true;
      lock.unlock();
      job();
      lock.lock();
      busy_ = false;
    }
    idleCv_.notify_all();
    if (stop_) break;

    const auto now = std::chrono::steady_clock::now();
    if (watching_ && now - lastPoll >= options_.pollInterval) {
      lock.unlock();
      poll();
      lock.lock();
      lastPoll = std::chrono::steady_clock::now();
    }
    if (options_.autoBackup && dirtySinceBackup_ && now - lastBackup >= options_.backupEvery) {
      lock.unlock();
      runBackup();
      lock.lock();
      lastBackup = std::chrono::steady_clock::now();
    }
  }
}

void Store::poll() {
  std::unordered_map<std::string, Stamp> current;
  forEachMarkdown([&](const std::string& rel, const fs::path& abs) {
    std::error_code ec;
    const Stamp s = stampOf(abs, ec);
    if (!ec) current[rel] = s;
  });

  std::lock_guard lock(mutex_);
  for (const auto& [rel, stamp] : current) {
    const auto it = known_.find(rel);
    if (it == known_.end()) {
      events_.push_back({FsEvent::Kind::Added, rel});
      known_[rel] = stamp;
    } else if (!(it->second == stamp)) {
      events_.push_back({FsEvent::Kind::Changed, rel});
      it->second = stamp;
    }
  }
  for (auto it = known_.begin(); it != known_.end();) {
    if (!current.contains(it->first)) {
      events_.push_back({FsEvent::Kind::Removed, it->first});
      it = known_.erase(it);
    } else {
      ++it;
    }
  }
}

void Store::runBackup() {
  std::error_code ec;
  const fs::path backups = root_ / ".backups";
  const fs::path dst = backups / paths::fromUtf8(text::timestampCompact());
  if (fs::exists(dst, ec)) return;
  fs::create_directories(dst, ec);

  int copied = 0;
  fs::recursive_directory_iterator it(root_, fs::directory_options::skip_permission_denied, ec);
  const fs::recursive_directory_iterator end;
  while (!ec && it != end) {
    const fs::directory_entry& entry = *it;
    std::error_code e2;
    if (entry.is_directory(e2)) {
      if (skipDirectory(entry.path())) it.disable_recursion_pending();
    } else if (entry.is_regular_file(e2)) {
      const std::string ext = paths::toUtf8(entry.path().extension());
      if (ext == ".md" || ext == ".yaml" || ext == ".json") {
        const fs::path target = dst / fs::relative(entry.path(), root_, e2);
        fs::create_directories(target.parent_path(), e2);
        fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing, e2);
        if (!e2) ++copied;
      }
    }
    it.increment(ec);
  }

  // Rotación
  std::vector<fs::path> dirs;
  for (const auto& d : fs::directory_iterator(backups, ec))
    if (d.is_directory(ec)) dirs.push_back(d.path());
  std::sort(dirs.begin(), dirs.end());
  while (static_cast<int>(dirs.size()) > options_.backupKeep) {
    fs::remove_all(dirs.front(), ec);
    dirs.erase(dirs.begin());
  }
  dirtySinceBackup_ = false;
  logger::info("Backup: {} archivos en {}", copied, paths::toUtf8(dst.filename()));
}

}  // namespace dw
